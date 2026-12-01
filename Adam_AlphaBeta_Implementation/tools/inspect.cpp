// inspect.cpp - Looks inside the AI's decision on one position:
//   * the board and its static evaluation (with the details of each feature);
//   * the move generator's candidates and their quick scores;
//   * the alpha-beta result at each depth 1..D (value, move, nodes);
//   * optionally the alpha-beta tree itself, down to N plies (--tree N):
//     every node with its move, window, value, cutoffs, and the evaluation
//     details of the leaves.
//
// The position is a map file, optionally followed by a game trace (written by
// selfplay or audit with --trace) replayed up to ply K: the position is the
// one in which ply K was chosen, and the move actually played is shown.
//
// Usage: inspect MAP [--replay TRACE --ply K] [--bot "SETTINGS"] [--depth D]
//                [--tree N] [--plies-left P]
//   SETTINGS as in selfplay (bot=alphabeta human_weight=0.5 ...); only the
//   search / generator / evaluation settings are used.

#include <fstream>
#include <iostream>
#include <regex>
#include <string>

#include "maps.h"
#include "players.h"

namespace {

// Reads "ply N A: (x,y) -c-> (x,y) ; ..." lines of a trace.
bool parse_ply(const std::string& line, int& ply, char& who, Turn& turn) {
    static const std::regex ply_re("^ply (\\d+) ([AB]): (.*)$");
    static const std::regex move_re("\\((\\d+),(\\d+)\\) -(\\d+)-> \\((\\d+),(\\d+)\\)");
    std::smatch m;
    if (!std::regex_match(line, m, ply_re)) return false;
    ply = std::stoi(m[1]);
    who = m[2].str()[0];
    turn.clear();
    const std::string rest = m[3];
    for (std::sregex_iterator it(rest.begin(), rest.end(), move_re), end; it != end; ++it)
        turn.push_back(Move{std::stoi((*it)[1]), std::stoi((*it)[2]), std::stoi((*it)[3]),
                            std::stoi((*it)[4]), std::stoi((*it)[5])});
    return true;
}

}  // namespace

// Rebuilds the position (map + optional replay), then prints the evaluation,
// the candidates and the search tree of one decision (see the file header).
int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: inspect MAP [--replay TRACE --ply K] [--bot \"SETTINGS\"] [--depth D]\n"
                     "               [--tree N] [--plies-left P]\n";
        return 1;
    }
    std::string map_path = argv[1], trace_path, settings = "bot=alphabeta";
    int ply = 1, max_depth = 6, tree = 0, plies_left = -1;
    BotConfig bot;
    State s;
    try {
        for (int i = 2; i < argc; ++i) {
            std::string arg = argv[i];
            auto value = [&]() {
                if (i + 1 >= argc) throw std::runtime_error(arg + " expects a value");
                return std::string(argv[++i]);
            };
            if (arg == "--replay") trace_path = value();
            else if (arg == "--ply") ply = std::stoi(value());
            else if (arg == "--bot") settings = value();
            else if (arg == "--depth") max_depth = std::stoi(value());
            else if (arg == "--tree") tree = std::stoi(value());
            else if (arg == "--plies-left") plies_left = std::stoi(value());
            else throw std::runtime_error("unknown option " + arg);
        }
        bot = parse_bot(settings);
        s = load_map(map_path);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    // Replay the trace up to (not including) ply K.
    char mover = 'A';
    Turn played;
    if (!trace_path.empty()) {
        std::ifstream in(trace_path);
        if (!in) { std::cerr << "cannot open " << trace_path << "\n"; return 1; }
        std::string line;
        int n = 0;
        char who = 'A';
        Turn t;
        bool found = false;
        while (std::getline(in, line)) {
            if (!parse_ply(line, n, who, t)) continue;
            if (n == ply) { mover = who; played = t; found = true; break; }
            // The dice of random battles are not in the trace: they are replayed
            // as "won with the expected survivors". Positions after a random
            // battle can therefore differ slightly from the real game.
            apply_turn(s, t, who == 'A' ? Side::Us : Side::Them, RandomMode::ForceWin, nullptr);
        }
        if (!found) std::cerr << "warning: ply " << ply << " not in the trace (game shorter?)\n";
    }
    if (plies_left < 0) plies_left = 200 - (ply - 1);
    // The AI always reasons as "us": analyse from the mover's point of view.
    State view = (mover == 'A') ? s : swapped_view(s);
    SearchParams p = bot.p;

    std::cout << "position before ply " << ply << ", " << mover << " to move (shown as us), "
              << plies_left << " plies left\n" << view.to_string();
    EvalBreakdown b;
    evaluate(view, Side::Us, plies_left, p.eval, &b);
    std::cout << "static evaluation (us to move): " << b.to_string() << "\n";
    if (!played.empty()) std::cout << "move actually played: " << turn_to_string(played) << "\n";

    MoveGenParams mg = p.movegen;
    mg.allow_random_battles = random_battles_allowed(view, Side::Us, own_moves_left(plies_left));
    std::cout << "\nmove generator candidates (quick score; value = evaluation after the move):\n";
    for (const Candidate& c : generate_turns(view, Side::Us, mg))
        std::cout << "  " << std::setw(9) << c.score << "  value " << std::setw(9)
                  << value_after_turn(view, c.turn, Side::Us, plies_left, p) << "  "
                  << turn_to_string(c.turn) << "\n";

    std::cout << "\nalpha-beta at each depth (no time limit):\n";
    for (int d = 1; d <= max_depth; ++d) {
        SearchParams q = p;
        q.max_depth = d;
        q.think_time_s = 1e9;
        SearchResult r = choose_alphabeta(view, plies_left, q);
        std::cout << "  depth " << d << ": value " << std::setw(10) << r.value << "  nodes "
                  << std::setw(8) << r.nodes << "  -> " << turn_to_string(r.turn) << "\n";
    }
    if (tree > 0) {
        // A plain fixed-depth search (candidates in the generator's order, not
        // re-ordered by iterative deepening): same values, easier to follow.
        std::cout << "\nalpha-beta tree, depth " << max_depth << ", first " << tree << " plies:\n";
        SearchParams q = p;
        q.trace = &std::cout;
        q.trace_depth = tree;
        alphabeta_value(view, max_depth, plies_left, q);
    }
    return 0;
}
