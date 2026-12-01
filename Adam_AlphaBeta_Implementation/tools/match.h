// match.h - Local tournaments between bots, without the server.
// Uses the rules engine with real dice (RandomMode::Sample).
// A "player" is a function that receives the board FROM ITS OWN POINT OF
// VIEW (its creatures are always `us`) and returns its turn.

#pragma once

#include <algorithm>
#include <chrono>
#include <functional>
#include <iostream>
#include <ostream>
#include <random>
#include <string>
#include <utility>

#include "../src/game.h"
#include "../src/rules.h"

using Player = std::function<Turn(const State& view, int plies_left, std::mt19937& rng)>;

// The same board seen by the other player: `us` and `them` swapped. Bots
// always play `us`, so the player B of a match receives this view.
inline State swapped_view(const State& s) {
    State r = s;
    for (Cell& c : r.cells) std::swap(c.us, c.them);
    return r;
}

// Random map: two starts of 10 in opposite corners, `humans` random human
// groups of 1..9.
inline State random_map(std::mt19937& rng, int humans = 8) {
    State s;
    s.width = 8 + static_cast<int>(rng() % 12);
    s.height = 8 + static_cast<int>(rng() % 8);
    s.set_cell(0, 0, 0, 10, 0);
    s.set_cell(s.width - 1, s.height - 1, 0, 0, 10);
    for (int i = 0; i < humans; ++i) {
        int x = static_cast<int>(rng() % static_cast<unsigned>(s.width));
        int y = static_cast<int>(rng() % static_cast<unsigned>(s.height));
        if (!s.find(x, y)) s.set_cell(x, y, 1 + static_cast<int>(rng() % 9), 0, 0);
    }
    return s;
}

// Optional callback called after every legal turn (tools/audit.cpp):
// ply number (0-based), the mover (A = Side::Us), the board before and after.
using TurnObserver = std::function<void(int ply, Side mover, const State& before,
                                        const Turn& turn, const State& after)>;

// Everything about one finished game, from A's point of view.
struct GameRecord {
    int result = 0;           // +1 A wins, 0 tie, -1 B wins
    int margin = 0;           // A's creatures - B's creatures at the end
    int plies = 0;            // MOVs played (both players)
    bool illegal = false;     // a player sent an illegal turn (it loses)
    bool extinction = false;  // the game ended because a species disappeared
    double a_seconds = 0, b_seconds = 0;  // total thinking time
    int a_moves = 0, b_moves = 0;
    double a_slowest = 0, b_slowest = 0;  // slowest single move
    // What happened, measured on each player's own turns:
    int humans_start = 0, humans_left = 0;
    int a_humans = 0, b_humans = 0;  // humans removed from the board (converted,
                                     // or killed in a lost random battle)
    int a_kills = 0, b_kills = 0;    // enemy creatures killed
    int a_random = 0, b_random = 0;  // random battles started
};

// Plays one game on `map`: player A owns `us`, B owns `them`, A moves first
// if `a_starts`. The game ends like on the server: a species disappears or
// `max_plies` MOVs (both players) were played. Illegal turn = immediate loss.
// If `trace` is given, the game is written to it ply by ply (A = us, B = them).
inline GameRecord play_game_record(State s, const Player& a, const Player& b, bool a_starts,
                                   std::mt19937& rng, int max_plies = 200,
                                   std::ostream* trace = nullptr,
                                   const TurnObserver* observer = nullptr) {
    using Clock = std::chrono::steady_clock;
    GameRecord g;
    g.humans_start = s.total_humans();
    if (trace) *trace << "start (A = us, B = them; A moves " << (a_starts ? "first" : "second")
                      << ")\n" << s.to_string();
    for (int ply = 0; ply < max_plies && s.total_us() > 0 && s.total_them() > 0; ++ply) {
        bool a_turn = (ply % 2 == 0) == a_starts;
        Side side = a_turn ? Side::Us : Side::Them;
        State view = a_turn ? s : swapped_view(s);
        auto t0 = Clock::now();
        Turn t = normalize_turn(a_turn ? a(view, max_plies - ply, rng) : b(view, max_plies - ply, rng));
        double secs = std::chrono::duration<double>(Clock::now() - t0).count();
        if (a_turn) { g.a_seconds += secs; ++g.a_moves; g.a_slowest = std::max(g.a_slowest, secs); }
        else        { g.b_seconds += secs; ++g.b_moves; g.b_slowest = std::max(g.b_slowest, secs); }
        std::string reason;
        if (!validate_turn(s, t, reason, side)) {
            std::cerr << "ILLEGAL TURN by " << (a_turn ? "A" : "B") << ": " << reason << "\n";
            if (trace) *trace << "ply " << ply + 1 << ": ILLEGAL TURN by " << (a_turn ? "A" : "B")
                              << ": " << reason << "\n";
            g.illegal = true;
            g.result = a_turn ? -1 : 1;
            g.margin = s.total_us() - s.total_them();
            g.humans_left = s.total_humans();
            return g;
        }
        const int humans_before = s.total_humans(), enemy_before = s.total(opponent(side));
        const State before = observer ? s : State();
        TurnReport report = apply_turn(s, t, side, RandomMode::Sample, &rng);
        if (observer) (*observer)(ply, side, before, t, s);
        int removed = humans_before - s.total_humans(), killed = enemy_before - s.total(opponent(side));
        int randoms = 0;
        for (const Fight& f : report.fights) randoms += (f.kind == FightKind::RandomBattle);
        if (a_turn) { g.a_humans += removed; g.a_kills += killed; g.a_random += randoms; }
        else        { g.b_humans += removed; g.b_kills += killed; g.b_random += randoms; }
        g.plies = ply + 1;
        if (trace) {
            *trace << "ply " << ply + 1 << " " << (a_turn ? "A" : "B") << ": "
                   << turn_to_string(t) << "\n    -> A " << s.total_us() << ", B "
                   << s.total_them() << ", humans " << s.total_humans() << "\n";
            for (const Fight& f : report.fights) *trace << "    fight " << fight_to_string(f) << "\n";
        }
    }
    g.margin = s.total_us() - s.total_them();
    g.result = (g.margin > 0) - (g.margin < 0);
    g.extinction = s.total_us() == 0 || s.total_them() == 0;
    g.humans_left = s.total_humans();
    if (trace) *trace << "end: A " << s.total_us() << ", B " << s.total_them() << ", humans left "
                      << g.humans_left << (g.extinction ? " (extinction)" : " (ply limit)") << "\n"
                      << s.to_string();
    return g;
}

// Same, result only: +1 if A wins, 0 tie, -1 if B wins.
inline int play_game(State s, const Player& a, const Player& b, bool a_starts,
                     std::mt19937& rng, int max_plies = 200) {
    return play_game_record(std::move(s), a, b, a_starts, rng, max_plies).result;
}

struct MatchResult { int wins = 0, ties = 0, losses = 0; };

// `games` games on random maps; each map is played twice (A starts, then B
// starts), like in the tournament. Prints and returns A's results.
inline MatchResult run_match(const std::string& name, const Player& a, const Player& b,
                             int games, unsigned seed) {
    std::mt19937 rng(seed);
    MatchResult r;
    for (int g = 0; g < games; g += 2) {
        State map = random_map(rng);
        for (int k = 0; k < 2 && g + k < games; ++k) {
            int res = play_game(map, a, b, k == 0, rng);
            if (res > 0) ++r.wins; else if (res == 0) ++r.ties; else ++r.losses;
        }
    }
    std::cout << name << ": " << r.wins << " wins, " << r.ties << " ties, " << r.losses
              << " losses (" << games << " games)\n";
    return r;
}
