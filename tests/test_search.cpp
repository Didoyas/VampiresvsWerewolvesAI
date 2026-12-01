// test_search.cpp - Tests for the alpha-beta search (search.cpp):
//   * alpha-beta gives exactly the value of plain minimax (no pruning),
//     including chance nodes (random battles), on hundreds of positions;
//   * depth 1 = the greedy bot;
//   * it looks ahead (avoids a trap a blind greedy falls into);
//   * the time budget is respected and the move is always legal;
//   * local tournaments against greedy.

#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <string>

#include "check.h"
#include "../tools/match.h"
#include "../src/eval.h"
#include "../src/movegen.h"
#include "../src/search.h"

// ---------------------------------------------------------------------------
// Reference: plain minimax, written independently of search.cpp, with the
// same rules (widths, endgame policy, chance nodes, win-sooner bonus).
// ---------------------------------------------------------------------------

static double mm_node(const State& s, Side to_move, int depth, int plies_left,
                      const SearchParams& p, bool root);

static double mm_after(const State& s, const Turn& t, Side side, int depth, int plies_left,
                       const SearchParams& p) {
    auto bonus = [&](const State& after) {  // gain_bonus, written independently
        int before_m = s.total_us() - s.total_them(), after_m = after.total_us() - after.total_them();
        return p.gain_bonus * depth * (after_m - before_m);
    };
    State win = s;
    TurnReport r = apply_turn(win, t, side, RandomMode::ForceWin, nullptr);
    double v_win = bonus(win) + mm_node(win, opponent(side), depth - 1, plies_left - 1, p, false);
    if (!r.has_random_battle()) return v_win;
    double sum = 0;
    int n = 0;
    for (const Fight& f : r.fights)
        if (f.kind == FightKind::RandomBattle) { sum += f.p; ++n; }
    State lose = s;
    apply_turn(lose, t, side, RandomMode::ForceLose, nullptr);
    double v_lose = bonus(lose) + mm_node(lose, opponent(side), depth - 1, plies_left - 1, p, false);
    return (sum / n) * v_win + (1 - sum / n) * v_lose;
}

static double mm_node(const State& s, Side to_move, int depth, int plies_left,
                      const SearchParams& p, bool root) {
    bool over = s.total_us() == 0 || s.total_them() == 0 || plies_left <= 0;
    if (depth == 0 || over) {
        double v = evaluate(s, to_move, plies_left, p.eval);
        if (v >= WIN_SCORE / 2) v += depth;
        if (v <= -WIN_SCORE / 2) v -= depth;
        return v;
    }
    MoveGenParams mg = p.movegen;
    if (!root) mg.width = p.inner_width;
    mg.allow_random_battles = random_battles_allowed(s, to_move, own_moves_left(plies_left));
    double best = (to_move == Side::Us) ? -1e18 : 1e18;
    for (const Candidate& c : generate_turns(s, to_move, mg)) {
        double v = mm_after(s, c.turn, to_move, depth, plies_left, p);
        best = (to_move == Side::Us) ? std::max(best, v) : std::min(best, v);
    }
    return best;
}

// Random small position. `endgame` = no humans and few plies left, so that
// the endgame policy allows random battles (chance nodes get tested).
static State random_position(std::mt19937& rng, bool endgame) {
    State s;
    s.width = 4 + static_cast<int>(rng() % 6);
    s.height = 4 + static_cast<int>(rng() % 6);
    int n = 3 + static_cast<int>(rng() % 5);
    for (int i = 0; i < n; ++i) {
        int x = static_cast<int>(rng() % static_cast<unsigned>(s.width));
        int y = static_cast<int>(rng() % static_cast<unsigned>(s.height));
        if (s.find(x, y)) continue;
        int kind = static_cast<int>(rng() % 3), c = 1 + static_cast<int>(rng() % 15);
        if (endgame && kind == 0) kind = 1 + static_cast<int>(rng() % 2);
        s.set_cell(x, y, kind == 0 ? c : 0, kind == 1 ? c : 0, kind == 2 ? c : 0);
    }
    if (s.total_us() == 0) s.set_cell(0, 0, 0, 3, 0);
    if (s.total_them() == 0) s.set_cell(s.width - 1, s.height - 1, 0, 0, 3);
    return s;
}

// Alpha-beta returns exactly the value of a plain minimax (400 positions).
static void test_alphabeta_equals_minimax(double gain_bonus) {
    std::mt19937 rng(17);
    SearchParams p;
    p.gain_bonus = gain_bonus;
    p.movegen.width = 6;
    p.inner_width = 5;
    int compared = 0, different = 0, with_chance = 0;
    for (int i = 0; i < 400; ++i) {
        bool endgame = (i % 2 == 1);
        State s = random_position(rng, endgame);
        int plies_left = endgame ? 6 : 100;   // 6 plies: random battles allowed for the one behind
        int depth = 1 + i % 3;                // depths 1, 2 and 3
        if (endgame && (random_battles_allowed(s, Side::Us, 3) || random_battles_allowed(s, Side::Them, 3)))
            ++with_chance;
        double ab = alphabeta_value(s, depth, plies_left, p);
        double mm = mm_node(s, Side::Us, depth, plies_left, p, true);
        ++compared;
        if (std::fabs(ab - mm) > 1e-6 * std::max(1.0, std::fabs(mm))) {
            ++different;
            std::cerr << "position " << i << " depth " << depth << ": alpha-beta " << ab
                      << " minimax " << mm << "\n";
        }
    }
    std::cout << "alpha-beta vs minimax (gain_bonus " << gain_bonus << "): " << compared << " positions, " << different
              << " different (" << with_chance << " with random battles allowed)\n";
    CHECK(different == 0);
    CHECK(with_chance > 20);  // the chance nodes were really exercised
}

// At depth 1 (no earlier-gain bonus), alpha-beta plays like the greedy bot.
static void test_depth1_is_greedy() {
    // Without the earlier-gain bonus (a search-only term), alpha-beta at
    // depth 1 is exactly the greedy bot.
    std::mt19937 rng(23);
    SearchParams p;
    p.gain_bonus = 0.0;
    int different = 0;
    for (int i = 0; i < 300; ++i) {
        State s = random_position(rng, i % 2 == 1);
        int plies_left = (i % 2 == 1) ? 6 : 100;
        double ab = alphabeta_value(s, 1, plies_left, p);
        double gr = choose_greedy(s, plies_left, p).value;
        if (std::fabs(ab - gr) > 1e-9) ++different;
    }
    CHECK(different == 0);
}

// A trap only lookahead can see is avoided at depth 2.
static void test_lookahead() {
    // We (8) can convert 8 humans next to an enemy of 25. After the
    // conversion we are 16 and the enemy (25 >= 1.5 x 16) kills us all.
    // With the danger/threat terms switched off (in the move generator AND
    // the evaluation), the greedy bot cannot see it and converts; alpha-beta
    // at depth 2 sees the enemy's reply and does not.
    State s;
    s.width = 10;
    s.height = 10;
    s.set_cell(2, 2, 0, 8, 0);
    s.set_cell(3, 2, 8, 0, 0);
    s.set_cell(4, 3, 0, 0, 25);
    SearchParams blind;
    blind.eval.threat_adjacent = 0;
    blind.eval.threat_weight = 0;
    blind.movegen.danger_weight = 0;
    auto converts = [](const Turn& t) {
        for (const Move& m : t) if (m.tx == 3 && m.ty == 2) return true;
        return false;
    };
    CHECK(converts(choose_greedy(s, 100, blind).turn));   // the trap is real
    blind.max_depth = 2;
    blind.think_time_s = 100;
    SearchResult r = choose_alphabeta(s, 100, blind);
    CHECK(r.depth == 2);
    CHECK(!converts(r.turn));
}

// A crowded random 50x50 board (worst case for the time budget).
static State crowded_board(std::mt19937& rng) {
    State s;
    s.width = 50;
    s.height = 50;
    for (int i = 0; i < 40; ++i) {
        int x = static_cast<int>(rng() % 50), y = static_cast<int>(rng() % 50);
        if (s.find(x, y)) continue;
        int n = 1 + static_cast<int>(rng() % 20);
        if (i < 6) s.set_cell(x, y, 0, n + 10, 0);
        else if (i < 12) s.set_cell(x, y, 0, 0, n + 5);
        else s.set_cell(x, y, n, 0, 0);
    }
    return s;
}

// The time budget is respected and the answer is always legal.
static void test_time_and_legality() {
    // Crowded 50x50 boards with a 100 ms budget: the answer must come in
    // time (we allow 30 ms of margin), be legal, and reach depth >= 2.
    std::mt19937 rng(41);
    SearchParams p;
    p.think_time_s = 0.1;
    double worst = 0;
    int illegal = 0, shallow = 0;
    for (int i = 0; i < 20; ++i) {
        State s = crowded_board(rng);
        auto t0 = std::chrono::steady_clock::now();
        SearchResult r = choose_alphabeta(s, 150, p);
        double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        worst = std::max(worst, secs);
        std::string reason;
        if (!validate_turn(s, r.turn, reason)) ++illegal;
        if (r.depth < 2) ++shallow;
    }
    std::cout << "100 ms budget on crowded 50x50 boards: slowest answer " << worst * 1000
              << " ms\n";
    CHECK(worst < 0.13);
    CHECK(illegal == 0);
    CHECK(shallow == 0);

    // A tiny budget (1 ms) still gives a legal move (depth 1 always completes).
    p.think_time_s = 0.001;
    for (int i = 0; i < 50; ++i) {
        State s = random_position(rng, i % 2 == 1);
        SearchResult r = choose_alphabeta(s, (i % 2 == 1) ? 6 : 100, p);
        std::string reason;
        CHECK(r.depth >= 1 && validate_turn(s, r.turn, reason));
    }
}

// Alpha-beta at depth 4 against the greedy bot, 200 games.
static void test_tournament() {
    SearchParams greedy_p;
    Player greedy = [greedy_p](const State& v, int plies_left, std::mt19937&) {
        return choose_greedy(v, plies_left, greedy_p).turn;
    };
    SearchParams ab_p;
    ab_p.max_depth = 4;          // fixed depth: deterministic (~20 s)
    ab_p.think_time_s = 100;
    Player alphabeta = [ab_p](const State& v, int plies_left, std::mt19937&) {
        return choose_alphabeta(v, plies_left, ab_p).turn;
    };
    // Depths 2-3 are about as good as greedy; depth >= 4 is clearly better,
    // and a real time budget goes deeper still
    MatchResult r = run_match("alpha-beta depth 4 vs greedy", alphabeta, greedy, 200, 51);
    CHECK(r.wins > r.losses);  // greedy shares the evaluation, so it improves with it
}

// Runs every test of this file and prints the summary.
int main() {
    test_alphabeta_equals_minimax(0.0);
    test_alphabeta_equals_minimax(0.05);
    test_depth1_is_greedy();
    test_lookahead();
    test_time_and_legality();
    test_tournament();
    return check_summary();
}
