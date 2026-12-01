// test_game.cpp - Unit tests for game.cpp (state + legality checks) and the
// random bot. No test framework: a tiny CHECK macro and a counter.
//
// Build & run: build.bat (Windows) or build.sh (Linux), then test_game

#include <iostream>
#include <random>
#include <string>

#include "check.h"
#include "../src/bots.h"
#include "../src/game.h"


// Shortcut: is `t` legal for us in `s`?
static bool legal(const State& s, const Turn& t) {
    std::string reason;
    return validate_turn(s, t, reason);
}

// 10 columns x 8 rows; us: 6 at (2,2), 4 at (5,5); them: 7 at (8,7);
// humans: 3 at (3,3)
static State sample_state() {
    State s;
    s.width = 10;
    s.height = 8;
    s.set_cell(2, 2, 0, 6, 0);
    s.set_cell(5, 5, 0, 4, 0);
    s.set_cell(8, 7, 0, 0, 7);
    s.set_cell(3, 3, 3, 0, 0);
    return s;
}

// Board storage: find, set_cell (including removal), totals.
static void test_state() {
    State s = sample_state();
    CHECK(s.total_us() == 10);
    CHECK(s.total_them() == 7);
    CHECK(s.total_humans() == 3);
    CHECK(s.find(2, 2) != nullptr && s.find(2, 2)->us == 6);
    CHECK(s.find(0, 0) == nullptr);
    s.set_cell(2, 2, 0, 0, 0);  // emptied -> removed
    CHECK(s.find(2, 2) == nullptr);
    CHECK(s.cells.size() == 3);
    s.set_cell(5, 5, 0, 9, 0);  // overwritten
    CHECK(s.find(5, 5)->us == 9);
}

// validate_turn(): every rule, one failing case each, and legal cases.
static void test_validate() {
    State s = sample_state();

    // Legal cases
    CHECK(legal(s, {{2, 2, 6, 3, 3}}));                       // attack humans with all
    CHECK(legal(s, {{2, 2, 3, 1, 1}, {2, 2, 3, 3, 2}}));      // split 3+3
    CHECK(legal(s, {{2, 2, 1, 2, 1}}));                       // move 1 only
    CHECK(legal(s, {{2, 2, 6, 3, 2}, {5, 5, 4, 4, 4}}));      // two groups
    CHECK(legal(s, {{2, 2, 6, 1, 1}, {5, 5, 4, 6, 6}}));      // diagonals

    // Rule 1: empty turn
    CHECK(!legal(s, {}));
    // Rule 6: count < 1
    CHECK(!legal(s, {{2, 2, 0, 3, 2}}));
    CHECK(!legal(s, {{2, 2, -1, 3, 2}}));
    // Rule 2: not our cell / empty cell
    CHECK(!legal(s, {{8, 7, 7, 7, 7}}));
    CHECK(!legal(s, {{3, 3, 1, 4, 4}}));
    CHECK(!legal(s, {{0, 0, 1, 1, 1}}));
    // Rule 3: too many creatures (also when split across moves)
    CHECK(!legal(s, {{2, 2, 7, 3, 2}}));
    CHECK(!legal(s, {{2, 2, 4, 1, 1}, {2, 2, 3, 3, 2}}));
    // Rule 4: not adjacent / same cell
    CHECK(!legal(s, {{2, 2, 6, 4, 2}}));
    CHECK(!legal(s, {{2, 2, 6, 2, 2}}));
    // Out of bounds
    State edge;
    edge.width = 5; edge.height = 5;
    edge.set_cell(0, 0, 0, 3, 0);
    CHECK(!legal(edge, {{0, 0, 3, -1, 0}}));
    CHECK(!legal(edge, {{0, 0, 3, 0, -1}}));
    CHECK(legal(edge, {{0, 0, 3, 1, 1}}));
    edge.set_cell(4, 4, 0, 2, 0);
    CHECK(!legal(edge, {{4, 4, 2, 5, 4}}));   // x == width
    CHECK(!legal(edge, {{4, 4, 2, 4, 5}}));   // y == height
    // Rule 5: a cell both source and target
    State chain;
    chain.width = 10; chain.height = 10;
    chain.set_cell(2, 2, 0, 5, 0);
    chain.set_cell(3, 2, 0, 5, 0);
    CHECK(!legal(chain, {{2, 2, 5, 3, 2}, {3, 2, 5, 4, 2}}));  // chain
    CHECK(!legal(chain, {{2, 2, 5, 3, 2}, {3, 2, 5, 2, 2}}));  // swap
    CHECK(legal(chain, {{2, 2, 5, 3, 2}}));                    // simple merge
    CHECK(legal(chain, {{2, 2, 5, 3, 3}, {3, 2, 5, 3, 3}}));   // both into one cell

    // The reason must be filled
    std::string reason;
    CHECK(!validate_turn(s, {{2, 2, 7, 3, 2}}, reason) && !reason.empty());
}

// normalize_turn(): moves with the same source and target are merged.
static void test_normalize() {
    Turn t = {{2, 2, 2, 3, 2}, {2, 2, 1, 1, 1}, {2, 2, 3, 3, 2}};
    Turn n = normalize_turn(t);
    CHECK(n.size() == 2);
    CHECK(n[0].count == 5 && n[0].tx == 3 && n[0].ty == 2);
    CHECK(n[1].count == 1);
}

// fallback_turn(): always legal, moves our biggest group, empty when we
// have no creature.
static void test_fallback() {
    State s = sample_state();
    Turn t = fallback_turn(s);
    CHECK(t.size() == 1 && t[0].sx == 2 && t[0].sy == 2 && t[0].count == 6);
    CHECK(legal(s, t));
    // Must not move onto the humans at (3,3) when an empty cell is available
    CHECK(!(t[0].tx == 3 && t[0].ty == 3));
    // Corner of a 2x2 board
    State tiny;
    tiny.width = 2; tiny.height = 2;
    tiny.set_cell(0, 0, 0, 1, 0);
    CHECK(legal(tiny, fallback_turn(tiny)));
    // No creature -> empty turn
    State none;
    none.width = 3; none.height = 3;
    CHECK(fallback_turn(none).empty());
}

// The random bot on 20 000 random boards: every turn must be legal.
static void test_random_bot_always_legal() {
    std::mt19937 rng(12345);
    int illegal = 0;
    for (int trial = 0; trial < 20000; ++trial) {
        // Random board with several of our groups packed together, so that
        // rule 5 conflicts happen often.
        State s;
        s.width = 1 + static_cast<int>(rng() % 6);
        s.height = 1 + static_cast<int>(rng() % 6);
        if (s.width * s.height < 2) s.width = 2;
        int groups = 1 + static_cast<int>(rng() % 6);
        for (int g = 0; g < groups; ++g) {
            int x = static_cast<int>(rng() % static_cast<unsigned>(s.width));
            int y = static_cast<int>(rng() % static_cast<unsigned>(s.height));
            s.set_cell(x, y, 0, 1 + static_cast<int>(rng() % 20), 0);
        }
        Turn t = normalize_turn(random_turn(s, rng));
        if (!legal(s, t)) ++illegal;
    }
    CHECK(illegal == 0);
}

// Runs every test of this file and prints the summary (exit code 1 if a
// check failed).
int main() {
    test_state();
    test_validate();
    test_normalize();
    test_fallback();
    test_random_bot_always_legal();
    return check_summary();
}
