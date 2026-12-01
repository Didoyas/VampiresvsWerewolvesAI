// main.cpp - Entry point: command line, game loop, logging
//
// Usage:  vvw [options] <server_ip> <server_port>
// The IP and port must be the last two arguments!!!!
//
// Options:
//   --name NAME      name sent to the server (default "Nighthunters")
//   --bot NAME       alphabeta (default)
//                    search; greedy: best candidate after evaluating the board
//                    it leads to (depth 1)
//                    movegen: best candidate by the move generators quick score; 
//                    random: random legal moves
//   --think-time MS  alphabeta: time budget per turn (default 1000)
//   --max-depth N    alphabeta: maximum search depth in plies (default 30)
//   --inner-width N  alphabeta: candidate turns per node below the root (default 4)
//   --width N        move generator: max candidate turns (default 12)
//   --per-group N    move generator: max actions per group (default 4)
//   --max-groups N   move generator: no split beyond N groups (default 4)
//   --seed N         random seed (default: based on the clock)
//   --log FILE       log file (default: logs/vvw_<date>_<time>_<seed>.log)
//   --max-plies N    total plies of both players before the game ends (default 200)
//   --game-time S    shared game clock in seconds (default 300)
//   --turn-time S    time allowed per turn in seconds (default 2.0)
//   --delay MS       wait until MS milliseconds after UPD before sending our
//                    move (default 0). Only for debugging, if you use only bots
//   --help or -h     prints this help and exits
//
// Game loop:
//   send NME, then react to every message:
//     SET -> new game: reset everything, store the board size
//     HUM -> ignored (MAP gives the same information with the counts)
//     HME -> store our starting cell
//     MAP -> find out our species, build the board
//     UPD -> apply the changes, check our prediction of the previous turn,
//            compute a turn, VALIDATE it, send MOV, predict its result
//     END -> game over, wait for the next SET
//     BYE -> bye bye!

#include <chrono>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "bots.h"
#include "game.h"
#include "movegen.h"
#include "network.h"
#include "rules.h"
#include "search.h"

using Clock = std::chrono::steady_clock;

// Logging: every line goes to the console (stderr) and to the log file

static std::ofstream g_log_file;

// Writes one line to the console (stderr) and, if open, to the log file
static void log_line(const std::string& text) {
    std::cerr << text << std::endl;
    if (g_log_file.is_open()) g_log_file << text << std::endl;
}

// Seconds elapsed since 't'
static double seconds_since(Clock::time_point t) {
    return std::chrono::duration<double>(Clock::now() - t).count();
}

// Command line

struct Options {
    std::string ip;
    int port = 0;
    std::string name = "Nighthunters";
    std::string bot = "alphabeta";
    unsigned seed = 0;
    bool seed_given = false;
    std::string log_path;
    GameLimits limits;
    SearchParams search;  // move generator, evaluation, search settings
    int delay_ms = 0;
};

// Prints the command-line syntax (on a parsing error or --help)
static void print_usage() {
    std::cerr << "Usage: vvw [--name NAME] [--bot alphabeta|greedy|movegen|random] [--seed N]\n"
                 "           [--think-time MS] [--max-depth N] [--inner-width N]\n"
                 "           [--width N] [--per-group N] [--max-groups N] [--delay MS]\n"
                 "           [--log FILE] [--max-plies N] [--game-time S] [--turn-time S]\n"
                 "           <server_ip> <server_port>\n";
}

// Reads the options into 'opt' and check the parameters
static bool parse_options(int argc, char** argv, Options& opt) {
    std::vector<std::string> args(argv + 1, argv + argc);
    for (const std::string& a : args)
        if (a == "--help" || a == "-h") return false;
    if (args.size() < 2) return false;

    // The last two arguments are always the IP and the port
    opt.ip = args[args.size() - 2];
    const std::string port = args[args.size() - 1];

    std::string option = "port";
    try {
        opt.port = std::stoi(port);
        for (std::size_t i = 0; i + 2 < args.size(); ++i) {
            option = args[i];
            if (i + 1 >= args.size() - 2) {
                std::cerr << "Option " << option << " expects a value\n";
                return false;
            }
            const std::string& v = args[++i];
            if (option == "--name") opt.name = v;
            else if (option == "--bot") opt.bot = v;
            else if (option == "--log") opt.log_path = v;
            else if (option == "--seed") { opt.seed = static_cast<unsigned>(std::stoul(v)); opt.seed_given = true; }
            else if (option == "--width") opt.search.movegen.width = std::stoi(v);
            else if (option == "--per-group") opt.search.movegen.per_group = std::stoi(v);
            else if (option == "--max-groups") opt.search.movegen.max_groups = std::stoi(v);
            else if (option == "--think-time") opt.search.think_time_s = std::stod(v) / 1000.0;
            else if (option == "--max-depth") opt.search.max_depth = std::stoi(v);
            else if (option == "--inner-width") opt.search.inner_width = std::stoi(v);
            else if (option == "--delay") opt.delay_ms = std::stoi(v);
            else if (option == "--max-plies") opt.limits.max_plies = std::stoi(v);
            else if (option == "--game-time") opt.limits.game_time_s = std::stod(v);
            else if (option == "--turn-time") opt.limits.turn_time_s = std::stod(v);
            else {
                std::cerr << "Unknown option " << option << "\n";
                return false;
            }
        }
    } catch (const std::exception&) {
        std::cerr << "Invalid number for " << option << "\n";
        return false;
    }

    // Range checks
    std::string error;
    if (opt.port < 1 || opt.port > 65535) error = "port must be 1-65535";
    else if (opt.bot != "alphabeta" && opt.bot != "greedy" && opt.bot != "movegen" && opt.bot != "random")
        error = "unknown bot '" + opt.bot + "' (available: alphabeta, greedy, movegen, random)";
    else if (opt.search.movegen.width < 1 || opt.search.movegen.per_group < 1 ||
             opt.search.movegen.max_groups < 1 || opt.search.inner_width < 1 || opt.search.max_depth < 1)
        error = "--width, --per-group, --max-groups, --inner-width and --max-depth must be >= 1";
    else if (opt.limits.max_plies < 1 || opt.limits.game_time_s <= 0 || opt.limits.turn_time_s <= 0)
        error = "--max-plies, --game-time and --turn-time must be > 0";
    else if (opt.delay_ms < 0 || opt.delay_ms >= opt.limits.turn_time_s * 1000.0 * 0.75)
        error = "--delay must be >= 0 and below 75% of the turn time";
    else if (opt.search.think_time_s <= 0 ||
             opt.search.think_time_s * 1000.0 + opt.delay_ms >= opt.limits.turn_time_s * 1000.0 * 0.75)
        error = "--think-time (+ --delay, by default 0) must be > 0 and below 75% of the turn time";
    if (!error.empty()) {
        std::cerr << "Invalid option: " << error << "\n";
        return false;
    }
    return true;
}

// Default log file: logs/vvw_<date>_<time>_<seed % 100000>.log, to
// avoid conflicts for one file
static std::string default_log_path(unsigned seed) {
    std::time_t now = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y%m%d_%H%M%S", std::localtime(&now));
    return "logs/vvw_" + std::string(buf) + "_" + std::to_string(seed % 100000) + ".log";
}

// Game context: everything we know about the current game

struct GameContext {
    bool have_set = false, have_hme = false, have_map = false;
    int hme_x = 0, hme_y = 0;
    bool we_are_vampires = true;
    State state;
    int our_ply = 0;                  // number of MOV we sent in this game
    bool clock_started = false;
    Clock::time_point game_start;     // approximatively
    bool we_started = false;          // true if our 1st UPD had no change

    // Prediction check (see check_prediction)
    bool prediction_pending = false;
    State before_turn;                // board when we chose our last turn
    State predicted;
    Turn last_turn;
    TurnReport last_report;
};

// Applies one server 5-tuple to our state, translating species to us/them
static void apply_raw_cell(GameContext& g, const RawCell& c) {
    int us = g.we_are_vampires ? c.vampires : c.werewolves;
    int them = g.we_are_vampires ? c.werewolves : c.vampires;
    int kinds = (c.humans > 0) + (us > 0) + (them > 0);
    if (kinds > 1) {
        std::ostringstream o;
        o << "WARNING: cell (" << c.x << "," << c.y << ") holds several kinds: humans="
          << c.humans << " vampires=" << c.vampires << " werewolves=" << c.werewolves;
        log_line(o.str());
    }
    g.state.set_cell(c.x, c.y, c.humans, us, them);
}

// Cells for logging (x,y h=humans v=vampires w=werewolves)
static std::string raw_cells_to_string(const std::vector<RawCell>& cells) {
    std::ostringstream o;
    for (const RawCell& c : cells)
        o << " (" << c.x << "," << c.y << " h=" << c.humans << " v=" << c.vampires
          << " w=" << c.werewolves << ")";
    return o.str();
}

// Prediction check
// After each of our turns we compute, with our own rules (rules.cpp), the
// board the server should obtain.
// Any difference means our rules differ from the servers, logged as
// "DESYNC". 
// Random battles cannot be predicted: their observed results are
// logged as "RANDOM BATTLE RESULT"

static void check_prediction(const GameContext& g, const std::vector<RawCell>& upd) {
    const State& pred = g.predicted;
    const State& real = g.state;

    // True if an enemy group (before or after our turn) is next to (x,y): the
    // opponent may have changed that cell, so it is not compared
    auto opponent_can_reach = [&](int x, int y) {
        for (const State* st : {&g.before_turn, &pred})
            for (const Cell& c : st->cells)
                if (c.them > 0 && chebyshev(c.x, c.y, x, y) <= 1) return true;
        return false;
    };

    std::set<std::pair<int, int>> random_cells;
    for (const Fight& f : g.last_report.fights) {
        if (f.kind != FightKind::RandomBattle) continue;
        random_cells.insert({f.x, f.y});
        const Cell* c = real.find(f.x, f.y);
        int h = c ? c->humans : 0, u = c ? c->us : 0, t = c ? c->them : 0;
        bool won = f.vs_humans ? (h == 0) : (t == 0);
        bool ambiguous = (u == 0 && h == 0 && t == 0);  // won with 0 survivors, or lost and no defender survived
        std::ostringstream o;
        o << "RANDOM BATTLE RESULT (" << f.x << "," << f.y << "): us " << f.attackers
          << " vs " << f.defenders << (f.vs_humans ? " humans" : " them") << ", P=" << f.p
          << " -> server: humans=" << h << " us=" << u << " them=" << t << " => "
          << (ambiguous ? "AMBIGUOUS (cell empty)" : (won ? "WON" : "LOST"));
        if (won && f.vs_humans && u > f.attackers)
            o << "  [more survivors than attackers: humans WERE converted]";
        if (opponent_can_reach(f.x, f.y)) o << "  (opponent may have interfered)";
        log_line(o.str());
    }

    std::set<std::pair<int, int>> candidates;
    for (const Move& m : g.last_turn) {
        candidates.insert({m.sx, m.sy});
        candidates.insert({m.tx, m.ty});
    }
    for (const RawCell& c : upd) candidates.insert({c.x, c.y});

    int checked = 0, mismatches = 0;
    for (const auto& xy : candidates) {
        if (random_cells.count(xy) || opponent_can_reach(xy.first, xy.second)) continue;
        ++checked;
        const Cell* p = pred.find(xy.first, xy.second);
        const Cell* r = real.find(xy.first, xy.second);
        int ph = p ? p->humans : 0, pu = p ? p->us : 0, pt = p ? p->them : 0;
        int rh = r ? r->humans : 0, ru = r ? r->us : 0, rt = r ? r->them : 0;
        if (ph != rh || pu != ru || pt != rt) {
            ++mismatches;
            int arrivals = 0;
            for (const Move& m : g.last_turn)
                if (m.tx == xy.first && m.ty == xy.second) ++arrivals;
            std::ostringstream o;
            o << "DESYNC (" << xy.first << "," << xy.second << "): predicted humans=" << ph
              << " us=" << pu << " them=" << pt << ", server humans=" << rh << " us=" << ru
              << " them=" << rt;
            if (arrivals > 1) o << "  [" << arrivals << " of our moves entered this cell]";
            log_line(o.str());
        }
    }
    std::ostringstream o;
    o << "prediction check: " << checked << " cells compared, " << mismatches << " mismatch(es)";
    log_line(o.str());
}

// Choosing and sending a turn

// Asks the bot for a turn, validates it, falls back if needed
static Turn choose_turn(GameContext& g, const Options& opt, std::mt19937& rng, int plies_left) {
    Turn turn;
    std::string reason;
    const bool random_allowed =
        random_battles_allowed(g.state, Side::Us, own_moves_left(plies_left));

    // Bot and validation
    if (random_allowed && opt.bot != "random") log_line("endgame policy: random battles ALLOWED");
    if (opt.bot == "alphabeta") {
        auto t0 = Clock::now();
        SearchResult r = choose_alphabeta(g.state, plies_left, opt.search);
        turn = r.turn;
        std::ostringstream o;
        o << "bot: alphabeta (depth " << r.depth << ", " << r.nodes << " nodes, "
          << seconds_since(t0) * 1000.0 << " ms, " << r.candidates << " candidates, value "
          << r.value << ") -> " << turn_to_string(turn);
        log_line(o.str());
    } else if (opt.bot == "greedy") {
        SearchResult r = choose_greedy(g.state, plies_left, opt.search);
        turn = r.turn;
        std::ostringstream o;
        o << "bot: greedy (" << r.candidates << " candidates, value " << r.value << ") -> "
          << turn_to_string(turn);
        log_line(o.str());
    } else if (opt.bot == "movegen") {
        MoveGenParams prm = opt.search.movegen;
        prm.allow_random_battles = random_allowed;
        std::vector<Candidate> cands = generate_turns(g.state, Side::Us, prm);
        if (!cands.empty()) turn = cands[0].turn;
        std::ostringstream o;
        o << "bot: movegen (" << cands.size() << " candidates, best score "
          << (cands.empty() ? 0.0 : cands[0].score) << ") -> " << turn_to_string(turn);
        log_line(o.str());
    } else {
        turn = normalize_turn(random_turn(g.state, rng));
        log_line("bot: random -> " + turn_to_string(turn));
    }
    if (validate_turn(g.state, turn, reason)) return turn;
    log_line("ERROR: bot produced an illegal turn (" + reason + "): " + turn_to_string(turn));

    // Emergency fallback
    turn = fallback_turn(g.state);
    if (validate_turn(g.state, turn, reason)) {
        log_line("bot: fallback -> " + turn_to_string(turn));
        return turn;
    }
    log_line("ERROR: NO LEGAL TURN AVAILABLE (" + reason + "): nothing will be sent");
    return Turn();
}

// Main loop

// Connects, sends our name, then answers the server's messages until BYE
static void run(const Options& opt) {
    std::mt19937 rng(opt.seed);
    Connection conn;
    log_line("Connecting to " + opt.ip + ":" + std::to_string(opt.port) + " ...");
    conn.connect_to(opt.ip, opt.port);
    conn.send_name(opt.name);
    log_line("Connected, name '" + opt.name + "' sent.");

    GameContext g;
    int game_number = 0;

    while (true) {
        Message msg = conn.read_message();
        Clock::time_point received = Clock::now();

        switch (msg.type) {
        case MsgType::SET:
            g = GameContext();
            g.have_set = true;
            g.state.height = msg.rows;
            g.state.width = msg.cols;
            ++game_number;
            log_line("=== GAME " + std::to_string(game_number) + " === SET rows(n)=" +
                     std::to_string(msg.rows) + " cols(m)=" + std::to_string(msg.cols));
            break;

        case MsgType::HUM: {
            std::ostringstream o;
            o << "HUM " << msg.houses.size() << " houses:";
            for (auto& h : msg.houses) o << " (" << h.first << "," << h.second << ")";
            log_line(o.str());
            break;
        }

        case MsgType::HME:
            g.have_hme = true;
            g.hme_x = msg.x;
            g.hme_y = msg.y;
            log_line("HME our start = (" + std::to_string(msg.x) + "," + std::to_string(msg.y) + ")");
            break;

        case MsgType::MAP: {
            log_line("MAP" + raw_cells_to_string(msg.cells));
            if (!g.have_set || !g.have_hme)
                log_line("WARNING: MAP received before SET/HME");
            // Our species is the one standing on our starting cell
            bool found = false;
            for (const RawCell& c : msg.cells) {
                if (c.x == g.hme_x && c.y == g.hme_y) {
                    if (c.vampires > 0) { g.we_are_vampires = true; found = true; }
                    else if (c.werewolves > 0) { g.we_are_vampires = false; found = true; }
                }
            }
            if (!found) log_line("WARNING: no creature on HME cell, assuming vampires");
            log_line(std::string("We are the ") + (g.we_are_vampires ? "VAMPIRES" : "WEREWOLVES"));
            g.state.cells.clear();
            for (const RawCell& c : msg.cells) apply_raw_cell(g, c);
            g.have_map = true;
            log_line(g.state.to_string());
            break;
        }

        case MsgType::UPD: {
            log_line("UPD" + raw_cells_to_string(msg.cells));
            if (!g.have_map) {
                log_line("WARNING: UPD received before MAP, ignored");
                break;
            }
            for (const RawCell& c : msg.cells) apply_raw_cell(g, c);
            log_line(g.state.to_string());
            if (g.prediction_pending) {
                check_prediction(g, msg.cells);
                g.prediction_pending = false;
            }

            // The game clock starts with the first UPD, not with MAP
            if (!g.clock_started) {
                g.clock_started = true;
                g.game_start = received;
                g.we_started = msg.cells.empty();
                log_line(g.we_started ? "We play FIRST" : "We play SECOND");
            }
            // Plies (MOVs of both players) already played before this turn,
            // and plies left including this one. The server is still asking
            // us to play, so at least this ply is left, even if --max-plies
            // is lower than the serves real limit
            int plies_done = 2 * g.our_ply + (g.we_started ? 0 : 1);
            int plies_left = opt.limits.max_plies - plies_done;
            if (plies_left < 1) {
                log_line("WARNING: more plies than --max-plies, assuming this is the last one");
                plies_left = 1;
            }

            std::ostringstream info;
            info << "--- our ply " << (g.our_ply + 1) << " | plies done " << plies_done
                 << "/" << opt.limits.max_plies << " | our moves left (incl. this one) "
                 << own_moves_left(plies_left) << " | game clock ~" << seconds_since(g.game_start)
                 << "s/" << opt.limits.game_time_s << "s";
            log_line(info.str());

            Turn turn = choose_turn(g, opt, rng, plies_left);
            if (opt.delay_ms > 0) {
                // Answer after delay_ms
                auto target = received + std::chrono::milliseconds(opt.delay_ms);
                if (Clock::now() < target) std::this_thread::sleep_until(target);
            }
            if (!turn.empty()) {
                conn.send_turn(turn);
                ++g.our_ply;
            }
            double answer_s = seconds_since(received);

            // After sending, predict the result
            if (!turn.empty()) {
                g.before_turn = g.state;
                g.predicted = g.state;
                g.last_turn = turn;
                g.last_report = apply_turn(g.predicted, turn, Side::Us, RandomMode::ForceWin, nullptr);
                for (const Fight& f : g.last_report.fights)
                    log_line("fight: " + fight_to_string(f, f.kind != FightKind::RandomBattle));
                g.prediction_pending = true;
            }
            std::ostringstream t;
            t << "turn answered in " << answer_s * 1000.0 << " ms";
            if (answer_s > opt.limits.turn_time_s) t << "  !!! LATE (limit " << opt.limits.turn_time_s << " s)";
            log_line(t.str());
            break;
        }

        case MsgType::END:
            log_line("END of game " + std::to_string(game_number) + ". Final board:\n" +
                     g.state.to_string());
            g = GameContext();
            break;

        case MsgType::BYE:
            log_line("BYE: closing.");
            return;
        }
    }
}

// Entry point: parses the options, opens the log, then plays games until BYE
// Exit codes: 0 = normal end, 1 = invalid command line, 2 = fatal error (lost connection, protocol error)
int main(int argc, char** argv) {
    Options opt;
    if (!parse_options(argc, argv, opt)) {
        print_usage();
        return 1;
    }
    if (!opt.seed_given)
        opt.seed = static_cast<unsigned>(Clock::now().time_since_epoch().count());
    if (opt.log_path.empty()) {
        std::error_code ignored;  // if it fails, open() below reports it
        std::filesystem::create_directories("logs", ignored);
        opt.log_path = default_log_path(opt.seed);
    }
    g_log_file.open(opt.log_path);
    if (!g_log_file.is_open())  // not fatal
        std::cerr << "WARNING: cannot write the log file " << opt.log_path << "\n";
    {
        std::ostringstream o;
        o << "vvw starting, seed=" << opt.seed << ", log=" << opt.log_path
          << ", limits: " << opt.limits.max_plies << " plies (both players), "
          << opt.limits.game_time_s << " s game, " << opt.limits.turn_time_s << " s/turn"
          << ", bot: " << opt.bot << " (think " << opt.search.think_time_s * 1000.0 << " ms)";
        log_line(o.str());
    }

    try {
        run(opt);
    } catch (const std::exception& e) {
        log_line(std::string("FATAL: ") + e.what());
        return 2;
    }
    return 0;
}
