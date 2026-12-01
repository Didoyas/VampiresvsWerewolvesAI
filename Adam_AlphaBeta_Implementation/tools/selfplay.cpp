// selfplay.cpp - Local tournaments between two bot configurations, on map
// files made by the professor's MapGenerator, using all CPU cores.
// This is how every change of the AI is measured (docs/TESTING.md).
//
// Usage:
//   selfplay --a "SETTINGS" --b "SETTINGS" [--maps PATH ...]
//            [--games-per-map K] [--threads T] [--seed S] [--max-plies P]
//            [--per-map] [--csv FILE] [--trace DIR] [--list-settings]
//
//   --csv FILE   one line per game (map, who started, result, margin, humans
//                taken by each side, kills, random battles...) for analysis
//   --trace DIR  writes every game ply by ply to DIR/<map>_g<k>.txt
//
//   SETTINGS = "key=value key=value ...", e.g. "bot=alphabeta think=20 inner=4".
//   Run `selfplay --list-settings` to see every key and its default.
//
// Each map is played K times (default 2): A moves first in even games, B in
// odd games. The maps are point-symmetric, so the two players' starting
// positions are equivalent: only the first move differs, and it is balanced.
// The rules engine plays real dice; games end after P MOVs (default 200,
// both players) or when a species disappears. The 5-minute clock is not
// simulated.

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "../src/bots.h"
#include "../src/search.h"
#include "maps.h"
#include "match.h"
#include "players.h"

namespace {

// Prints the command-line syntax.
void usage() {
    std::cerr << "Usage: selfplay --a \"SETTINGS\" --b \"SETTINGS\" [--maps PATH ...]\n"
                 "                [--games-per-map K] [--threads T] [--seed S] [--max-plies P]\n"
                 "                [--per-map] [--csv FILE] [--trace DIR] [--list-settings]\n"
                 "  SETTINGS = \"bot=alphabeta think=20 inner=4 ...\" (see --list-settings)\n"
                 "  default maps: the folder 'maps';\n"
                 "  more maps: tools/make_maps.sh N, then --maps maps/generated\n";
}

struct Totals {
    int wins = 0, ties = 0, losses = 0, illegal = 0, extinctions = 0;
    long margin = 0, humans_start = 0, humans_left = 0, a_humans = 0, b_humans = 0;
    long a_kills = 0, b_kills = 0, a_random = 0, b_random = 0;
    void add(const GameRecord& g) {
        if (g.result > 0) ++wins; else if (g.result == 0) ++ties; else ++losses;
        margin += g.margin;
        if (g.illegal) ++illegal;
        if (g.extinction) ++extinctions;
        humans_start += g.humans_start; humans_left += g.humans_left;
        a_humans += g.a_humans; b_humans += g.b_humans;
        a_kills += g.a_kills; b_kills += g.b_kills;
        a_random += g.a_random; b_random += g.b_random;
    }
    int games() const { return wins + ties + losses; }
    // Score: win = 1, tie = 0.5, loss = 0, and its 95% confidence margin.
    double score() const { return (wins + 0.5 * ties) / games(); }
    double margin95() const {
        double mean_sq = (wins + 0.25 * ties) / games();
        return 1.96 * std::sqrt(std::max(0.0, mean_sq - score() * score()) / games());
    }
    std::string summary() const {
        std::ostringstream o;
        o << std::fixed << std::setprecision(1) << wins << "-" << ties << "-" << losses
          << "  score " << 100 * score() << "% +/- " << 100 * margin95() << "%";
        return o.str();
    }
};

// Turns a map name into a safe file name part.
std::string file_part(const std::string& name) {
    std::string r = name;
    for (char& c : r)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') c = '_';
    return r;
}

}  // namespace

// Parses the options, plays every map twice per games-per-map (each side
// starts once), on several threads, then prints the summary and the score.
int main(int argc, char** argv) {
    std::string a_text = "bot=alphabeta", b_text = "bot=greedy";
    std::vector<std::string> map_paths;
    int games_per_map = 2, max_plies = 200;
    unsigned seed = 1;
    unsigned threads = std::max(1u, std::thread::hardware_concurrency());
    bool per_map = false;
    std::string csv_path, trace_dir;

    BotConfig a, b;
    try {
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            auto value = [&]() {
                if (i + 1 >= argc) throw std::runtime_error(arg + " expects a value");
                return std::string(argv[++i]);
            };
            if (arg == "--a") a_text = value();
            else if (arg == "--b") b_text = value();
            else if (arg == "--maps") map_paths.push_back(value());
            else if (arg == "--games-per-map") games_per_map = std::stoi(value());
            else if (arg == "--threads") threads = static_cast<unsigned>(std::stoi(value()));
            else if (arg == "--seed") seed = static_cast<unsigned>(std::stoul(value()));
            else if (arg == "--max-plies") max_plies = std::stoi(value());
            else if (arg == "--per-map") per_map = true;
            else if (arg == "--csv") csv_path = value();
            else if (arg == "--trace") trace_dir = value();
            else if (arg == "--list-settings") { list_settings(); return 0; }
            else { usage(); return 1; }
        }
        if (games_per_map < 1 || threads < 1 || max_plies < 1)
            throw std::runtime_error("--games-per-map, --threads and --max-plies must be >= 1");
        a = parse_bot(a_text);
        b = parse_bot(b_text);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        usage();
        return 1;
    }

    // ---- Maps ----
    std::vector<std::pair<std::string, State>> maps;
    try {
        if (map_paths.empty()) map_paths.push_back("maps");
        maps = load_maps(map_paths);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
    if (maps.empty()) {
        std::cerr << "Error: no map\n";
        return 1;
    }

    // ---- Games, in parallel ----
    const int total = static_cast<int>(maps.size()) * games_per_map;
    std::vector<GameRecord> records(static_cast<std::size_t>(total));
    std::atomic<int> next{0}, done{0};
    std::mutex print_mutex;
    const Player pa = make_player(a), pb = make_player(b);
    std::cout << "A: " << a.text << "\nB: " << b.text << "\n" << maps.size() << " maps x "
              << games_per_map << " games = " << total << " games, " << threads << " threads\n";
    if (!trace_dir.empty()) std::filesystem::create_directories(trace_dir);
    auto t0 = std::chrono::steady_clock::now();
    auto worker = [&]() {
        for (int g; (g = next++) < total;) {
            const State& map = maps[static_cast<std::size_t>(g / games_per_map)].second;
            std::mt19937 rng(seed * 1000003u + static_cast<unsigned>(g));  // same game = same dice
            if (trace_dir.empty()) {
                records[static_cast<std::size_t>(g)] =
                    play_game_record(map, pa, pb, g % 2 == 0, rng, max_plies);
            } else {
                std::string name = file_part(maps[static_cast<std::size_t>(g / games_per_map)].first);
                std::ofstream trace(trace_dir + "/" + name + "_g" +
                                    std::to_string(g % games_per_map + 1) + ".txt");
                trace << "A: " << a.text << "\nB: " << b.text << "\nmap " << name << "\n";
                records[static_cast<std::size_t>(g)] =
                    play_game_record(map, pa, pb, g % 2 == 0, rng, max_plies, &trace);
            }
            int d = ++done;
            std::lock_guard<std::mutex> lock(print_mutex);
            std::cerr << "\r  " << d << "/" << total << " games played" << std::flush;
        }
    };
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; ++t) pool.emplace_back(worker);
    for (std::thread& t : pool) t.join();
    double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::cerr << "\r" << std::string(40, ' ') << "\r";

    // ---- Report ----
    Totals all, a_first, b_first, ties_only;
    std::vector<Totals> by_map(maps.size());  // same order as the maps
    double a_secs = 0, b_secs = 0, a_slow = 0, b_slow = 0;
    long a_moves = 0, b_moves = 0;
    for (int g = 0; g < total; ++g) {
        const GameRecord& r = records[static_cast<std::size_t>(g)];
        all.add(r);
        (g % 2 == 0 ? a_first : b_first).add(r);
        if (r.result == 0) ties_only.add(r);
        by_map[static_cast<std::size_t>(g / games_per_map)].add(r);
        a_secs += r.a_seconds; b_secs += r.b_seconds;
        a_moves += r.a_moves; b_moves += r.b_moves;
        a_slow = std::max(a_slow, r.a_slowest); b_slow = std::max(b_slow, r.b_slowest);
    }
    std::cout << std::fixed << std::setprecision(1);
    if (per_map) {
        std::cout << "per map (A's wins-ties-losses, mean final margin):\n";
        for (std::size_t m = 0; m < maps.size(); ++m) {
            const Totals& t = by_map[m];
            std::cout << "  " << std::left << std::setw(22) << maps[m].first << std::right << std::setw(4)
                      << t.wins << "-" << t.ties << "-" << t.losses << "   margin "
                      << std::setw(6) << static_cast<double>(t.margin) / t.games() << "\n";
        }
    }
    const int n = all.games();
    const double score = all.score(), margin95 = all.margin95();
    std::cout << "A: " << all.wins << " wins, " << all.ties << " ties, " << all.losses
              << " losses   score " << 100 * score << "% +/- " << 100 * margin95 << "%  -> ";
    if (score - margin95 > 0.5) std::cout << "A is stronger";
    else if (score + margin95 < 0.5) std::cout << "B is stronger";
    else std::cout << "no significant difference";
    auto per_game = [n](long v) { return static_cast<double>(v) / n; };
    std::cout << "\nmean final margin (A - B): " << per_game(all.margin) << " creatures\n";
    std::cout << "  A moving first: " << a_first.summary() << "   |   B moving first: "
              << (b_first.games() ? b_first.summary() : std::string("-")) << "\n";
    std::cout << "  per game: humans at start " << per_game(all.humans_start) << ", taken by A "
              << per_game(all.a_humans) << ", by B " << per_game(all.b_humans) << ", left "
              << per_game(all.humans_left) << "; kills A " << per_game(all.a_kills) << ", B "
              << per_game(all.b_kills) << "; random battles A " << per_game(all.a_random)
              << ", B " << per_game(all.b_random) << "\n";
    std::cout << "  ended by extinction: " << all.extinctions << "/" << n << " games";
    if (ties_only.games())
        std::cout << "; in the " << ties_only.games() << " ties, humans left "
                  << static_cast<double>(ties_only.humans_left) / ties_only.games() << " of "
                  << static_cast<double>(ties_only.humans_start) / ties_only.games()
                  << " per game";
    std::cout << "\n";
    std::cout << std::setprecision(2) << "time per move: A " << 1000 * a_secs / static_cast<double>(std::max(1L, a_moves))
              << " ms (slowest " << 1000 * a_slow << " ms), B " << 1000 * b_secs / static_cast<double>(std::max(1L, b_moves))
              << " ms (slowest " << 1000 * b_slow << " ms)\n";
    if (!csv_path.empty()) {
        std::ofstream csv(csv_path);
        csv << "map,game,a_first,result,margin,plies,extinction,humans_start,humans_left,"
               "a_humans,b_humans,a_kills,b_kills,a_random,b_random,a_ms_per_move,b_ms_per_move\n";
        for (int g = 0; g < total; ++g) {
            const GameRecord& r = records[static_cast<std::size_t>(g)];
            csv << maps[static_cast<std::size_t>(g / games_per_map)].first << ","
                << g % games_per_map + 1 << "," << (g % 2 == 0) << "," << r.result << ","
                << r.margin << "," << r.plies << "," << r.extinction << "," << r.humans_start
                << "," << r.humans_left << "," << r.a_humans << "," << r.b_humans << ","
                << r.a_kills << "," << r.b_kills << "," << r.a_random << "," << r.b_random << ","
                << 1000 * r.a_seconds / std::max(1, r.a_moves) << ","
                << 1000 * r.b_seconds / std::max(1, r.b_moves) << "\n";
        }
        std::cout << "per-game details written to " << csv_path << "\n";
    }
    if (all.illegal) std::cout << "!!! " << all.illegal << " game(s) ended by an ILLEGAL turn\n";
    std::cout << std::setprecision(1) << "total " << elapsed << " s\n";
    return all.illegal ? 2 : 0;
}
