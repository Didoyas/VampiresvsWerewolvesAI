// test_rules.cpp - Unit tests for rules.cpp (apply_turn, fights, random
// battles) + long random simulations checking that the state stays sane.
//
// Build & run: build.bat (Windows) or build.sh (Linux), then test_rules

#include <cmath>
#include <iostream>
#include <random>
#include <string>

#include "check.h"
#include "../tools/match.h"
#include "../src/bots.h"
#include "../src/game.h"
#include "../src/rules.h"


// An empty 10x10 board.
static State board() {
    State s;
    s.width = 10;
    s.height = 10;
    return s;
}

static int us_at(const State& s, int x, int y) { const Cell* c = s.find(x, y); return c ? c->us : 0; }
static int them_at(const State& s, int x, int y) { const Cell* c = s.find(x, y); return c ? c->them : 0; }
static int humans_at(const State& s, int x, int y) { const Cell* c = s.find(x, y); return c ? c->humans : 0; }

static TurnReport play(State& s, const Turn& t, Side side = Side::Us,
                       RandomMode mode = RandomMode::ForceWin) {
    return apply_turn(s, t, side, mode, nullptr);
}

// win_probability(): the three formulas of the PDF.
static void test_probability() {
    CHECK(win_probability(5, 5) == 0.5);
    CHECK(std::fabs(win_probability(2, 8) - 0.125) < 1e-12);     // A/(2D)
    CHECK(std::fabs(win_probability(5, 6) - 5.0 / 12) < 1e-12);
    CHECK(std::fabs(win_probability(4, 3) - (4.0 / 3 - 0.5)) < 1e-12);  // A/D - 0.5
    // Continuity at the 1.5 threshold: A/D - 0.5 -> 1 when A = 1.5 D
    CHECK(std::fabs(win_probability(3, 2) - 1.0) < 1e-12);
}

// Moves to empty cells and merges with our own groups (no fight).
static void test_moves_and_merges() {
    State s = board();
    s.set_cell(2, 2, 0, 6, 0);
    s.set_cell(4, 4, 0, 3, 0);
    // Move to an empty cell, leaving part of the group
    play(s, {{2, 2, 2, 3, 3}});
    CHECK(us_at(s, 2, 2) == 4 && us_at(s, 3, 3) == 2);
    // Merge with our own group
    play(s, {{3, 3, 2, 4, 4}});
    CHECK(us_at(s, 4, 4) == 5 && s.find(3, 3) == nullptr);
    // Moving the whole group empties the cell
    play(s, {{2, 2, 4, 1, 1}});
    CHECK(s.find(2, 2) == nullptr && us_at(s, 1, 1) == 4);
    CHECK(s.total_us() == 9);
}

// Fights against humans: conversion, random battle won / lost.
static void test_humans() {
    // A >= H: conversion, no loss
    State s = board();
    s.set_cell(2, 2, 0, 5, 0);
    s.set_cell(3, 3, 5, 0, 0);
    TurnReport r = play(s, {{2, 2, 5, 3, 3}});
    CHECK(us_at(s, 3, 3) == 10 && humans_at(s, 3, 3) == 0);
    CHECK(r.fights.size() == 1 && r.fights[0].kind == FightKind::Convert);
    CHECK(!r.has_random_battle());

    // A < H: random battle. 4 vs 5 -> P = 0.4
    State base = board();
    base.set_cell(2, 2, 0, 4, 0);
    base.set_cell(3, 3, 5, 0, 0);

    s = base;  // win (PDF, Test B): round(4 * 0.4) = 2 survivors + round(5 * 0.4) = 2
               // converted humans
    r = play(s, {{2, 2, 4, 3, 3}}, Side::Us, RandomMode::ForceWin);
    CHECK(r.has_random_battle() && r.fights[0].attackers_won);
    CHECK(us_at(s, 3, 3) == 4 && humans_at(s, 3, 3) == 0);

    s = base;  // loss: attackers die, round(5 * 0.6) = 3 humans survive
    r = play(s, {{2, 2, 4, 3, 3}}, Side::Us, RandomMode::ForceLose);
    CHECK(!r.fights[0].attackers_won);
    CHECK(us_at(s, 3, 3) == 0 && humans_at(s, 3, 3) == 3);
    CHECK(s.total_us() == 0);
}

// Fights against enemies: the 1.5x thresholds (exact) and random battles.
static void test_enemies() {
    // 3 vs 2: 3 >= 1.5 x 2 -> kill, no loss
    State s = board();
    s.set_cell(2, 2, 0, 3, 0);
    s.set_cell(3, 3, 0, 0, 2);
    TurnReport r = play(s, {{2, 2, 3, 3, 3}});
    CHECK(r.fights[0].kind == FightKind::Kill);
    CHECK(us_at(s, 3, 3) == 3 && them_at(s, 3, 3) == 0);

    // 2 vs 3: defenders 3 >= 1.5 x 2 -> attackers killed, defenders intact
    s = board();
    s.set_cell(2, 2, 0, 2, 0);
    s.set_cell(3, 3, 0, 0, 3);
    r = play(s, {{2, 2, 2, 3, 3}});
    CHECK(r.fights[0].kind == FightKind::AttackersKilled);
    CHECK(s.total_us() == 0 && them_at(s, 3, 3) == 3);

    // 4 vs 3: neither >= 1.5x -> random battle, P = 4/3 - 0.5
    State base = board();
    base.set_cell(2, 2, 0, 4, 0);
    base.set_cell(3, 3, 0, 0, 3);
    s = base;
    r = play(s, {{2, 2, 4, 3, 3}}, Side::Us, RandomMode::ForceWin);
    CHECK(r.fights[0].kind == FightKind::RandomBattle);
    CHECK(us_at(s, 3, 3) == 3 && them_at(s, 3, 3) == 0);  // round(4 x 0.8333) = 3
    s = base;
    play(s, {{2, 2, 4, 3, 3}}, Side::Us, RandomMode::ForceLose);
    CHECK(us_at(s, 3, 3) == 0 && them_at(s, 3, 3) == 1);  // round(3 x 0.1667) = 1

    // Thresholds with bigger numbers: 15 vs 10 kill, 14 vs 10 random
    s = board();
    s.set_cell(2, 2, 0, 15, 0);
    s.set_cell(3, 3, 0, 0, 10);
    CHECK(play(s, {{2, 2, 15, 3, 3}}).fights[0].kind == FightKind::Kill);
    s = board();
    s.set_cell(2, 2, 0, 14, 0);
    s.set_cell(3, 3, 0, 0, 10);
    CHECK(play(s, {{2, 2, 14, 3, 3}}).fights[0].kind == FightKind::RandomBattle);

    // The opponent attacks us: same rules with sides swapped
    s = board();
    s.set_cell(2, 2, 0, 0, 6);
    s.set_cell(3, 3, 0, 4, 0);
    r = play(s, {{2, 2, 6, 3, 3}}, Side::Them);
    CHECK(r.fights[0].kind == FightKind::Kill && r.fights[0].attacker == Side::Them);
    CHECK(them_at(s, 3, 3) == 6 && s.total_us() == 0);
}

// Several of our moves into one cell are added up before the fight (Test A).
static void test_summed_arrivals() {
    // Two groups of 3 enter a cell with 5 humans in the same turn (Test A):
    // they are added up first: 6 >= 5 -> one conversion -> 11
    State s = board();
    s.set_cell(2, 1, 0, 3, 0);
    s.set_cell(3, 2, 0, 3, 0);
    s.set_cell(3, 1, 5, 0, 0);
    TurnReport r = play(s, {{2, 1, 3, 3, 1}, {3, 2, 3, 3, 1}});
    CHECK(us_at(s, 3, 1) == 11 && r.fights.size() == 1 && !r.has_random_battle());

    // Two groups entering an empty cell just merge
    State e = board();
    e.set_cell(2, 1, 0, 3, 0);
    e.set_cell(3, 2, 0, 3, 0);
    play(e, {{2, 1, 3, 2, 2}, {3, 2, 3, 2, 2}});
    CHECK(us_at(e, 2, 2) == 6);
}

// Real dice (RandomMode::Sample): win rate and survivors match the formulas.
static void test_sampling_statistics() {
    // 5 vs 6 humans: P = 5/12. Over many battles the win rate and the mean
    // numbers of survivors must match the formulas. After a win, each attacker
    // AND each human survives with probability P (PDF, Test B):
    // mean 11 x 5/12 = 4.58 (Test B observed 4.8).
    std::mt19937 rng(2024);
    const int N = 20000;
    int wins = 0, more_than_attackers = 0;
    long survivors_total = 0;
    long humans_left_total = 0;
    for (int i = 0; i < N; ++i) {
        State s = board();
        s.set_cell(2, 2, 0, 5, 0);
        s.set_cell(1, 3, 6, 0, 0);
        TurnReport r = apply_turn(s, {{2, 2, 5, 1, 3}}, Side::Us, RandomMode::Sample, &rng);
        if (r.fights[0].attackers_won) {
            ++wins;
            survivors_total += us_at(s, 1, 3);
            if (us_at(s, 1, 3) > 5) ++more_than_attackers;
        } else {
            humans_left_total += humans_at(s, 1, 3);
        }
    }
    double p = 5.0 / 12;
    double win_rate = static_cast<double>(wins) / N;
    CHECK(std::fabs(win_rate - p) < 0.015);
    CHECK(std::fabs(static_cast<double>(survivors_total) / wins - 11 * p) < 0.1);
    CHECK(std::fabs(static_cast<double>(humans_left_total) / (N - wins) - 6 * (1 - p)) < 0.1);
    double share = static_cast<double>(more_than_attackers) / wins;
    CHECK(share > 0.25 && share < 0.32);  // theory: 28%
}

// Board invariants: no negative count, one kind per cell, inside the board.
static bool sane(const State& s) {
    for (const Cell& c : s.cells) {
        if (c.humans < 0 || c.us < 0 || c.them < 0) return false;
        if ((c.humans > 0) + (c.us > 0) + (c.them > 0) != 1) return false;  // one kind per cell
        if (!in_bounds(s, c.x, c.y)) return false;
    }
    return true;
}

// 300 complete random games: legal turns, sane boards, nothing from nowhere.
static void test_random_games() {
    // 300 complete random games (both sides random, real random battles):
    // every turn must be legal and the board must stay sane. Also checks that
    // a group can only grow through conversions (no creature from nowhere).
    std::mt19937 rng(7);
    int bad_turns = 0, insane = 0, growth_errors = 0;
    for (int game = 0; game < 300; ++game) {
        State s = board();
        s.width = 6 + static_cast<int>(rng() % 10);
        s.height = 6 + static_cast<int>(rng() % 10);
        s.set_cell(0, 0, 0, 10, 0);
        s.set_cell(s.width - 1, s.height - 1, 0, 0, 10);
        for (int h = 0; h < 6; ++h) {
            int x = static_cast<int>(rng() % static_cast<unsigned>(s.width));
            int y = static_cast<int>(rng() % static_cast<unsigned>(s.height));
            if (!s.find(x, y)) s.set_cell(x, y, 1 + static_cast<int>(rng() % 8), 0, 0);
        }
        for (int ply = 0; ply < 200 && s.total_us() > 0 && s.total_them() > 0; ++ply) {
            Side side = (ply % 2 == 0) ? Side::Us : Side::Them;
            State view = (side == Side::Us) ? s : swapped_view(s);
            Turn t = normalize_turn(random_turn(view, rng));
            std::string reason;
            if (!validate_turn(s, t, reason, side)) { ++bad_turns; break; }
            int before = s.total_us() + s.total_them() + s.total_humans();
            apply_turn(s, t, side, RandomMode::Sample, &rng);
            int after = s.total_us() + s.total_them() + s.total_humans();
            if (after > before) ++growth_errors;  // creatures appearing from nowhere
            if (!sane(s)) { ++insane; break; }
        }
    }
    CHECK(bad_turns == 0);
    CHECK(insane == 0);
    CHECK(growth_errors == 0);
}

// Runs every test of this file and prints the summary.
int main() {
    test_probability();
    test_moves_and_merges();
    test_humans();
    test_enemies();
    test_summed_arrivals();
    test_sampling_statistics();
    test_random_games();
    return check_summary();
}
