// audit.cpp - Behaviour audit: plays games like selfplay and counts, for each
// player, behaviours that look like mistakes (docs/ASSESSMENT.md):
//   missed conversion   a group next to humans it can take does not take them
//   waiting             the same opportunity left >= 5 turns (longest shown)
//   missed kill         next to an enemy group it can kill (>= 1.5x), no kill
//   blunder             moves a group next to an enemy >= 1.5x its size
//   oscillation         a move that exactly undoes one of its previous turn,
//                       counted when humans it could take exist somewhere
//   split + re-merge    groups count goes up then down within 2 turns, no gain
// Examples are printed as "map gK ply N": with --trace DIR, open the game
// DIR/<map>_gK.txt, or rebuild the position with tools/inspect.
//
// Usage: audit --a "SETTINGS" --b "SETTINGS" [--maps PATH ...]
//              [--games-per-map K] [--threads T] [--seed S] [--trace DIR]

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "maps.h"
#include "match.h"
#include "players.h"

namespace {

struct Stats {
    long turns = 0, missed_conv = 0, missed_kill = 0, blunder = 0, waiting_5 = 0, longest_wait = 0;
    long turns_with_targets = 0, oscillation = 0, split_remerge = 0;
    std::vector<std::string> examples;
    void merge(const Stats& o) {
        turns += o.turns; missed_conv += o.missed_conv; missed_kill += o.missed_kill;
        blunder += o.blunder; waiting_5 += o.waiting_5; longest_wait = std::max(longest_wait, o.longest_wait);
        turns_with_targets += o.turns_with_targets; oscillation += o.oscillation;
        split_remerge += o.split_remerge;
        for (const auto& e : o.examples) if (examples.size() < 8) examples.push_back(e);
    }
};

// Number of groups (non-empty cells) of side `x`.
int groups_of(const State& s, Side x) {
    int n = 0;
    for (const Cell& c : s.cells) n += count_of(c, x) > 0;
    return n;
}

// Watches one game; one instance per game.
struct GameAudit {
    std::string where;                 // "map gK"
    Stats st[2];                       // 0 = A (us), 1 = B (them)
    std::map<std::pair<int, int>, int> waiting[2];  // human cell -> turns left untaken
    Turn prev_turn[2];
    int groups_hist[2][2] = {{0, 0}, {0, 0}};
    int gain_hist[2] = {0, 0};

    void note(Stats& S, const std::string& what, int ply) {
        if (S.examples.size() < 3) S.examples.push_back(where + " ply " + std::to_string(ply + 1) + ": " + what);
    }

    void operator()(int ply, Side x, const State& before, const Turn& t, const State& after) {
        int who = (x == Side::Us) ? 0 : 1;
        Stats& S = st[who];
        ++S.turns;
        const Side y = opponent(x);
        std::set<std::pair<int, int>> conv, kill;
        int biggest = 0;
        for (const Cell& g : before.cells) {
            int n = count_of(g, x);
            if (!n) continue;
            biggest = std::max(biggest, n);
            for (const Cell& c : before.cells) {
                if (chebyshev(g.x, g.y, c.x, c.y) != 1) continue;
                if (c.humans > 0 && n >= c.humans) conv.insert({c.x, c.y});
                int e = count_of(c, y);
                if (e > 0 && 2 * n >= 3 * e) kill.insert({c.x, c.y});
            }
        }
        bool targets = false;
        for (const Cell& c : before.cells) targets = targets || (c.humans > 0 && c.humans <= biggest);
        if (targets) ++S.turns_with_targets;
        int gain = (before.total_humans() - after.total_humans()) + (before.total(y) - after.total(y));

        for (const auto& xy : conv) {
            const Cell* c = after.find(xy.first, xy.second);
            if (c && c->humans > 0) {
                ++S.missed_conv;
                int k = ++waiting[who][xy];
                S.longest_wait = std::max<long>(S.longest_wait, k);
                if (k == 5) {
                    ++S.waiting_5;
                    note(S, "humans at (" + std::to_string(xy.first) + "," + std::to_string(xy.second) +
                                ") left untaken for 5 turns", ply);
                }
            } else {
                waiting[who].erase(xy);
            }
        }
        for (const auto& xy : kill) {
            const Cell* c = after.find(xy.first, xy.second);
            if (c && count_of(*c, y) > 0) ++S.missed_kill;
        }
        for (const Move& m : t) {
            const Cell* c = after.find(m.tx, m.ty);
            int n = c ? count_of(*c, x) : 0;
            if (!n) continue;
            for (const Cell& e : after.cells) {
                int en = count_of(e, y);
                if (en && chebyshev(e.x, e.y, m.tx, m.ty) <= 1 && 2 * en >= 3 * n) {
                    ++S.blunder;
                    note(S, "blunder: moved to (" + std::to_string(m.tx) + "," + std::to_string(m.ty) +
                                ") next to " + std::to_string(en), ply);
                    break;
                }
            }
        }
        for (const Move& m : t) {
            bool undone = false;
            for (const Move& p : prev_turn[who])
                undone = undone || (p.sx == m.tx && p.sy == m.ty && p.tx == m.sx && p.ty == m.sy);
            if (undone && targets) { ++S.oscillation; break; }
        }
        int g_now = groups_of(after, x);
        if (groups_hist[who][1] > groups_hist[who][0] && g_now < groups_hist[who][1] &&
            gain_hist[who] == 0 && gain == 0)
            ++S.split_remerge;
        groups_hist[who][0] = groups_hist[who][1];
        groups_hist[who][1] = g_now;
        gain_hist[who] = gain;
        prev_turn[who] = t;
    }
};

}  // namespace

// Plays the games described on the command line and prints the counters
// of suspicious behaviours per player, with examples (see the file header).
int main(int argc, char** argv) {
    std::string a_text = "bot=alphabeta think=50", b_text = "bot=greedy", trace_dir;
    std::vector<std::string> map_paths;
    int games_per_map = 2;
    unsigned seed = 1, threads = std::max(1u, std::thread::hardware_concurrency());
    BotConfig a, b;
    std::vector<std::pair<std::string, State>> maps;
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
            else if (arg == "--trace") trace_dir = value();
            else throw std::runtime_error("unknown option " + arg);
        }
        if (games_per_map < 1 || threads < 1) throw std::runtime_error("--games-per-map and --threads must be >= 1");
        a = parse_bot(a_text);
        b = parse_bot(b_text);
        if (map_paths.empty()) map_paths.push_back("maps");
        maps = load_maps(map_paths);
        if (maps.empty()) throw std::runtime_error("no map");
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n"
                  << "Usage: audit --a \"SETTINGS\" --b \"SETTINGS\" [--maps PATH ...] [--games-per-map K]\n"
                     "             [--threads T] [--seed S] [--trace DIR]\n";
        return 1;
    }
    if (!trace_dir.empty()) std::filesystem::create_directories(trace_dir);

    const Player pa = make_player(a), pb = make_player(b);
    const int total = static_cast<int>(maps.size()) * games_per_map;
    std::atomic<int> next{0};
    std::mutex mutex;
    Stats totals[2];
    auto worker = [&]() {
        for (int g; (g = next++) < total;) {
            const auto& map = maps[static_cast<std::size_t>(g / games_per_map)];
            GameAudit audit;
            audit.where = map.first + " g" + std::to_string(g % games_per_map + 1);
            TurnObserver observer = [&audit](int ply, Side x, const State& before, const Turn& t,
                                             const State& after) { audit(ply, x, before, t, after); };
            std::mt19937 rng(seed * 1000003u + static_cast<unsigned>(g));  // same seeds as selfplay
            std::ofstream trace;
            if (!trace_dir.empty()) {
                trace.open(trace_dir + "/" + map.first + "_g" + std::to_string(g % games_per_map + 1) + ".txt");
                trace << "A: " << a.text << "\nB: " << b.text << "\nmap " << map.first << "\n";
            }
            play_game_record(map.second, pa, pb, g % 2 == 0, rng, 200,
                             trace_dir.empty() ? nullptr : &trace, &observer);
            std::lock_guard<std::mutex> lock(mutex);
            totals[0].merge(audit.st[0]);
            totals[1].merge(audit.st[1]);
        }
    };
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; ++t) pool.emplace_back(worker);
    for (std::thread& t : pool) t.join();

    std::cout << "A: " << a.text << "\nB: " << b.text << "\n" << maps.size() << " maps x "
              << games_per_map << " games\n"
              << "per 100 turns     missed-conv  missed-kill  blunder  split+remerge | oscillation*  waiting>=5  longest\n";
    for (int w = 0; w < 2; ++w) {
        const Stats& T = totals[w];
        double k = 100.0 / static_cast<double>(std::max(1L, T.turns));
        double ko = 100.0 / static_cast<double>(std::max(1L, T.turns_with_targets));
        std::printf("  %s %12.2f %12.2f %8.2f %14.2f | %11.1f%% %10ld %8ld\n", w == 0 ? "A" : "B",
                    static_cast<double>(T.missed_conv) * k, static_cast<double>(T.missed_kill) * k,
                    static_cast<double>(T.blunder) * k, static_cast<double>(T.split_remerge) * k,
                    static_cast<double>(T.oscillation) * ko, T.waiting_5, T.longest_wait);
        for (const auto& e : T.examples) std::cout << "      e.g. " << e << "\n";
    }
    std::cout << "* oscillation: % of the turns where takeable humans exist somewhere\n";
    return 0;
}
