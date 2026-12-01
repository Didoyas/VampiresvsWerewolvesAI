// test_movegen.cpp - Unit tests for movegen.cpp + a small local tournament
// (movegen bot vs random bot) using the rules engine with real dice.
//
// Build & run: build.bat (Windows) or build.sh (Linux), then test_movegen

#include <algorithm>
#include <chrono>
#include <iostream>
#include <random>
#include <string>

#include "check.h"
#include "../tools/match.h"
#include "../src/bots.h"
#include "../src/game.h"
#include "../src/movegen.h"
#include "../src/rules.h"


// An empty board of the given size.
static State board(int w = 10, int h = 10) {
    State s;
    s.width = w;
    s.height = h;
    return s;
}

// True if the turn contains exactly this move.
static bool contains_move(const Turn& t, int sx, int sy, int count, int tx, int ty) {
    for (const Move& m : t)
        if (m.sx == sx && m.sy == sy && m.count == count && m.tx == tx && m.ty == ty) return true;
    return false;
}

// Simple positions where the best candidate is obvious (convert, kill, flee,
// approach, split), plus width / max_groups limits and the empty board.
static void test_basic_choices() {
    MoveGenParams prm;

    // Adjacent humans we can convert -> the best turn converts them.
    State s = board();
    s.set_cell(4, 4, 0, 6, 0);
    s.set_cell(5, 4, 5, 0, 0);
    s.set_cell(9, 9, 0, 0, 6);
    auto c = generate_turns(s, Side::Us, prm);
    CHECK(!c.empty() && contains_move(c[0].turn, 4, 4, 6, 5, 4));

    // Adjacent enemy we can kill (6 >= 1.5 x 4) -> the best turn kills it.
    s = board();
    s.set_cell(4, 4, 0, 6, 0);
    s.set_cell(5, 5, 0, 0, 4);
    c = generate_turns(s, Side::Us, prm);
    CHECK(!c.empty() && contains_move(c[0].turn, 4, 4, 6, 5, 5));

    // Threatened: enemy 9 >= 1.5 x 6 at distance 2 -> the best turn must not
    // end within distance 1 of it.
    s = board();
    s.set_cell(4, 4, 0, 6, 0);
    s.set_cell(6, 4, 0, 0, 9);
    c = generate_turns(s, Side::Us, prm);
    CHECK(!c.empty());
    {
        State after = s;
        apply_turn(after, c[0].turn, Side::Us, RandomMode::ForceWin, nullptr);
        bool safe = true;
        for (const Cell& cell : after.cells)
            if (cell.us > 0 && chebyshev(cell.x, cell.y, 6, 4) <= 1) safe = false;
        CHECK(safe);
    }

    // Humans at distance 3 -> the best turn gets closer.
    s = board();
    s.set_cell(1, 1, 0, 5, 0);
    s.set_cell(4, 4, 3, 0, 0);
    c = generate_turns(s, Side::Us, prm);
    CHECK(!c.empty() && c[0].turn.size() >= 1);
    {
        State after = s;
        apply_turn(after, c[0].turn, Side::Us, RandomMode::ForceWin, nullptr);
        bool closer = false;
        for (const Cell& cell : after.cells)
            if (cell.us > 0 && chebyshev(cell.x, cell.y, 4, 4) < 3) closer = true;
        CHECK(closer);
    }

    // Two human groups (4 and 3) in opposite directions, 10 creatures:
    // some candidate splits exactly 4 (or 3) towards one of them.
    s = board();
    s.set_cell(5, 5, 0, 10, 0);
    s.set_cell(2, 5, 4, 0, 0);
    s.set_cell(8, 5, 3, 0, 0);
    c = generate_turns(s, Side::Us, prm);
    bool split_found = false;
    for (const Candidate& cand : c)
        if (contains_move(cand.turn, 5, 5, 4, 4, 5) || contains_move(cand.turn, 5, 5, 3, 6, 5))
            split_found = true;
    CHECK(split_found);

    // No split when we already have max_groups groups.
    MoveGenParams few = prm;
    few.max_groups = 1;
    c = generate_turns(s, Side::Us, few);
    for (const Candidate& cand : c) CHECK(cand.turn.size() == 1 && cand.turn[0].count == 10);

    // Width is respected
    MoveGenParams narrow = prm;
    narrow.width = 3;
    CHECK(generate_turns(s, Side::Us, narrow).size() <= 3);

    // It works for the opponent's side too.
    s = board();
    s.set_cell(4, 4, 0, 0, 6);
    s.set_cell(5, 4, 5, 0, 0);
    c = generate_turns(s, Side::Them, prm);
    CHECK(!c.empty() && contains_move(c[0].turn, 4, 4, 6, 5, 4));

    // No creature -> no candidate.
    s = board();
    s.set_cell(5, 4, 5, 0, 0);
    CHECK(generate_turns(s, Side::Us, prm).empty());
}

// Random battles are never proposed unless allowed, and the endgame policy.
static void test_random_battle_policy() {
    // Only a bigger human group next to us: no random battle unless allowed.
    State s = board();
    s.set_cell(4, 4, 0, 4, 0);
    s.set_cell(5, 4, 6, 0, 0);
    MoveGenParams prm;
    for (const Candidate& c : generate_turns(s, Side::Us, prm)) {
        State after = s;
        TurnReport r = apply_turn(after, c.turn, Side::Us, RandomMode::ForceWin, nullptr);
        CHECK(!r.has_random_battle());
    }
    // Never a suicide (enemy >= 1.5x), even when random battles are allowed.
    s = board();
    s.set_cell(4, 4, 0, 4, 0);
    s.set_cell(5, 4, 0, 0, 6);
    prm.allow_random_battles = true;
    for (const Candidate& c : generate_turns(s, Side::Us, prm))
        CHECK(!contains_move(c.turn, 4, 4, 4, 5, 4));
    // Allowed: 5 vs 4 enemies (random battle, P = 0.75) appears.
    s = board();
    s.set_cell(4, 4, 0, 5, 0);
    s.set_cell(5, 4, 0, 0, 4);
    bool found = false;
    for (const Candidate& c : generate_turns(s, Side::Us, prm))
        if (contains_move(c.turn, 4, 4, 5, 5, 4)) found = true;
    CHECK(found);

    // Policy: allowed only without humans, when behind, near the end.
    s = board();
    s.set_cell(1, 1, 0, 5, 0);
    s.set_cell(8, 8, 0, 0, 7);
    CHECK(random_battles_allowed(s, Side::Us, 10));
    CHECK(!random_battles_allowed(s, Side::Us, 50));      // too early
    CHECK(!random_battles_allowed(s, Side::Them, 10));    // they are ahead
    s.set_cell(4, 4, 2, 0, 0);
    CHECK(!random_battles_allowed(s, Side::Us, 10));      // humans left
}

// 3 000 random boards, random parameters: candidates legal and non-empty.
static void test_always_legal() {
    // Thousands of random boards, both sides, random parameters: every
    // candidate must be legal and non-empty, at most `width` of them.
    std::mt19937 rng(99);
    int illegal = 0, too_many = 0, empty_list = 0;
    for (int trial = 0; trial < 3000; ++trial) {
        State s = board(3 + static_cast<int>(rng() % 12), 3 + static_cast<int>(rng() % 12));
        int n = 2 + static_cast<int>(rng() % 12);
        for (int i = 0; i < n; ++i) {
            int x = static_cast<int>(rng() % static_cast<unsigned>(s.width));
            int y = static_cast<int>(rng() % static_cast<unsigned>(s.height));
            int kind = static_cast<int>(rng() % 3), count = 1 + static_cast<int>(rng() % 30);
            if (s.find(x, y)) continue;
            s.set_cell(x, y, kind == 0 ? count : 0, kind == 1 ? count : 0, kind == 2 ? count : 0);
        }
        MoveGenParams prm;
        prm.width = 1 + static_cast<int>(rng() % 20);
        prm.per_group = 1 + static_cast<int>(rng() % 6);
        prm.max_groups = 1 + static_cast<int>(rng() % 6);
        prm.allow_random_battles = rng() % 2;
        for (Side side : {Side::Us, Side::Them}) {
            auto cands = generate_turns(s, side, prm);
            if (s.total(side) > 0 && cands.empty()) ++empty_list;
            if (static_cast<int>(cands.size()) > prm.width) ++too_many;
            for (const Candidate& c : cands) {
                std::string reason;
                if (!validate_turn(s, c.turn, reason, side)) ++illegal;
            }
        }
    }
    CHECK(illegal == 0);
    CHECK(too_many == 0);
    CHECK(empty_list == 0);
}

// Long-range planning settings: keep_stay, target_decay, contest_radius
static State stalled_position() {
    // Real position from a lost game vs another AI (map10, 50x50, our turn 45):
    // our 74 creatures in the north-west corner, every remaining human group
    // closer to one of the opponent's groups than to ours.
    State s = board(50, 50);
    const int cells[][5] = {{5, 1, 0, 20, 0},   {5, 2, 0, 38, 0},   {8, 4, 0, 16, 0},
                            {15, 22, 3, 0, 0},  {17, 32, 0, 0, 29}, {18, 31, 6, 0, 0},
                            {23, 19, 16, 0, 0}, {29, 26, 0, 0, 35}, {31, 18, 6, 0, 0},
                            {34, 3, 16, 0, 0},  {34, 27, 3, 0, 0},  {40, 2, 14, 0, 0},
                            {44, 49, 18, 0, 0}, {45, 49, 13, 0, 0}, {49, 37, 8, 0, 0},
                            {49, 49, 17, 0, 0}};
    for (const auto& c : cells) s.set_cell(c[0], c[1], c[2], c[3], c[4]);
    return s;
}

// Long-range mode and the board-size switch
static void test_long_range() {
    const State s = stalled_position();
    std::string reason;

    // (1) Rule 5 used to empty the beam: the kept actions of two groups all
    // conflicted (one group leaves (5,2), the other's best moves all enter
    // it), and the generator fell back to ONE forced move.
    MoveGenParams old_prm;  // every long-range setting explicit: the test must not depend on the defaults
    old_prm.keep_stay = false;
    old_prm.contest_radius = 0;
    old_prm.target_decay = 0.95;
    CHECK(generate_turns(s, Side::Us, old_prm).size() == 1);  // the bug, kept as a witness
    MoveGenParams prm = old_prm;
    prm.keep_stay = true;
    auto c = generate_turns(s, Side::Us, prm);
    CHECK(static_cast<int>(c.size()) == prm.width);
    bool all_legal = true;
    for (const Candidate& cand : c) all_legal = all_legal && validate_turn(s, cand.turn, reason, Side::Us);
    CHECK(all_legal);

    // (2) Default settings: no candidate leaves the corner (every turn only
    // shuffles our groups: no move goes beyond x = 9, y = 5). With the
    // long-range settings, the best candidate walks east, towards the humans.
    auto far_east = [](const Turn& t) {
        for (const Move& m : t) if (m.tx > m.sx && m.tx >= 9) return true;
        return false;
    };
    MoveGenParams def;  // the behaviour without the long-range settings, whatever the defaults
    def.keep_stay = false;
    def.target_decay = 0.0;
    def.contest_radius = 0;
    bool any_east = false;
    for (const Candidate& cand : generate_turns(s, Side::Us, def)) any_east = any_east || far_east(cand.turn);
    CHECK(!any_east);
    MoveGenParams lr;
    lr.keep_stay = true;
    lr.target_decay = 0.95;
    lr.contest_radius = 4;
    auto c2 = generate_turns(s, Side::Us, lr);
    CHECK(!c2.empty() && far_east(c2[0].turn));

    // (3) contest_radius: an enemy closer to the target than we are, but far
    // from it, no longer discounts it; an enemy near the target still does.
    for (int enemy_y : {12, 3}) {
        State t = board(30, 30);
        t.set_cell(0, 0, 0, 10, 0);          // us
        t.set_cell(20, 0, 5, 0, 0);          // 5 humans, 19 cells after our step
        t.set_cell(20, enemy_y, 0, 0, 10);   // enemy: 12 or 3 cells from them
        MoveGenParams a, b;
        a.long_range_board = b.long_range_board = 0;  // 30x30: force the settings on
        a.keep_stay = b.keep_stay = false;
        a.target_decay = b.target_decay = 0.0;
        a.contest_radius = 0;
        b.contest_radius = 4;
        double sa = generate_turns(t, Side::Us, a)[0].score;
        double sb = generate_turns(t, Side::Us, b)[0].score;
        if (enemy_y == 12) CHECK(sb > sa);   // far enemy: not contested any more
        else CHECK(sb == sa);                // near enemy: still contested
    }

    // (4) Legality with the new settings on, random boards and parameters.
    std::mt19937 rng(2039);
    int illegal = 0, empty_list = 0;
    for (int trial = 0; trial < 3000; ++trial) {
        State r = board(3 + static_cast<int>(rng() % 12), 3 + static_cast<int>(rng() % 12));
        int n = 2 + static_cast<int>(rng() % 12);
        for (int i = 0; i < n; ++i) {
            int x = static_cast<int>(rng() % static_cast<unsigned>(r.width));
            int y = static_cast<int>(rng() % static_cast<unsigned>(r.height));
            int kind = static_cast<int>(rng() % 3), count = 1 + static_cast<int>(rng() % 30);
            if (r.find(x, y)) continue;
            r.set_cell(x, y, kind == 0 ? count : 0, kind == 1 ? count : 0, kind == 2 ? count : 0);
        }
        MoveGenParams q;
        q.long_range_board = 0;  // small boards: force the long-range settings to apply
        q.per_group = 1 + static_cast<int>(rng() % 6);
        q.max_groups = 1 + static_cast<int>(rng() % 6);
        q.keep_stay = rng() % 2;
        q.target_decay = (rng() % 2) ? 0.95 : 0.0;
        q.contest_radius = static_cast<int>(rng() % 6);
        for (Side side : {Side::Us, Side::Them}) {
            auto cands = generate_turns(r, side, q);
            if (r.total(side) > 0 && cands.empty()) ++empty_list;
            for (const Candidate& cand : cands)
                if (!validate_turn(r, cand.turn, reason, side)) ++illegal;
        }
    }
    CHECK(illegal == 0);
    CHECK(empty_list == 0);

    // (5) Board-size switch. On the 50x50 position the defaults use
    // the long-range settings; with the threshold above 50, or on a board
    // smaller than 40, the candidates are exactly the ones without the long-range settings
    MoveGenParams off;
    off.keep_stay = false;
    off.target_decay = 0.0;
    off.contest_radius = 0;
    auto same = [](const std::vector<Candidate>& x, const std::vector<Candidate>& y) {
        if (x.size() != y.size()) return false;
        for (std::size_t i = 0; i < x.size(); ++i)
            if (x[i].score != y[i].score || turn_to_string(x[i].turn) != turn_to_string(y[i].turn))
                return false;
        return true;
    };
    MoveGenParams defaults;
    auto big_default = generate_turns(s, Side::Us, defaults);
    CHECK(!big_default.empty() && far_east(big_default[0].turn));
    MoveGenParams never = defaults;
    never.long_range_board = 60;
    CHECK(same(generate_turns(s, Side::Us, never), generate_turns(s, Side::Us, off)));
    int differ = 0;
    std::mt19937 rng2(41);
    for (int trial = 0; trial < 500; ++trial) {
        State r = board(10 + static_cast<int>(rng2() % 29), 10 + static_cast<int>(rng2() % 29));
        for (int i = 0; i < 12; ++i) {
            int x = static_cast<int>(rng2() % static_cast<unsigned>(r.width));
            int y = static_cast<int>(rng2() % static_cast<unsigned>(r.height));
            int kind = static_cast<int>(rng2() % 3), count = 1 + static_cast<int>(rng2() % 30);
            if (r.find(x, y)) continue;
            r.set_cell(x, y, kind == 0 ? count : 0, kind == 1 ? count : 0, kind == 2 ? count : 0);
        }
        for (Side side : {Side::Us, Side::Them})
            if (!same(generate_turns(r, side, defaults), generate_turns(r, side, off))) ++differ;
    }
    CHECK(differ == 0);  // boards up to 38x38: defaults = behaviour without the long-range settings
}

// 200 local games (100 maps x both starts), real dice: movegen bot vs random bot.
static void test_tournament_vs_random() {
    Player movegen = [](const State& v, int plies_left, std::mt19937&) {
        MoveGenParams prm;
        prm.allow_random_battles = random_battles_allowed(v, Side::Us, (plies_left + 1) / 2);
        return generate_turns(v, Side::Us, prm)[0].turn;
    };
    Player random_player = [](const State& v, int, std::mt19937& rng) { return random_turn(v, rng); };
    MatchResult r = run_match("movegen vs random", movegen, random_player, 200, 31);
    CHECK(r.wins >= 180);
}

// Speed of generate_turns() on a crowded 50x50 board.
static void test_speed() {
    // Worst-case-ish: 50x50, 8 of our groups, 8 enemy groups, 40 human groups.
    std::mt19937 rng(5);
    State s = board(50, 50);
    for (int i = 0; i < 56; ++i) {
        int x = static_cast<int>(rng() % 50), y = static_cast<int>(rng() % 50);
        if (s.find(x, y)) continue;
        int n = 1 + static_cast<int>(rng() % 20);
        if (i < 8) s.set_cell(x, y, 0, n + 10, 0);
        else if (i < 16) s.set_cell(x, y, 0, 0, n);
        else s.set_cell(x, y, n, 0, 0);
    }
    MoveGenParams prm;
    const int N = 200;
    auto t0 = std::chrono::steady_clock::now();
    std::size_t total = 0;
    for (int i = 0; i < N; ++i) total += generate_turns(s, Side::Us, prm).size();
    double us_per_call =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / N;
    std::cout << "generate_turns on a crowded 50x50 board: " << us_per_call
              << " microseconds per call (" << total / N << " candidates)\n";
    CHECK(us_per_call < 20000);  // generous: 20 ms
}

// Idle positioning: when no real target exists, groups wait near human
// groups bigger than all their creatures, without ever attacking them.
static State stalemate_map() {
    // The testmap2 situation after the small humans are gone: 16 vs 16,
    // 20 humans in the centre, groups far from them.
    State s = board(29, 15);
    s.set_cell(0, 0, 0, 16, 0);
    s.set_cell(28, 14, 0, 0, 16);
    s.set_cell(14, 7, 20, 0, 0);
    return s;
}

// Idle positioning: wait near humans we cannot take yet
static void test_idle() {
    MoveGenParams prm;

    // (1) The best turn gets closer to the 20 humans (for both sides).
    State s = stalemate_map();
    for (Side side : {Side::Us, Side::Them}) {
        auto c = generate_turns(s, side, prm);
        CHECK(!c.empty());
        State after = s;
        apply_turn(after, c[0].turn, side, RandomMode::ForceWin, nullptr);
        int before_d = 1000, after_d = 1000;
        for (const Cell& cell : s.cells)
            if (count_of(cell, side) > 0) before_d = std::min(before_d, chebyshev(cell.x, cell.y, 14, 7));
        for (const Cell& cell : after.cells)
            if (count_of(cell, side) > 0) after_d = std::min(after_d, chebyshev(cell.x, cell.y, 14, 7));
        CHECK(after_d < before_d);
    }

    // (2) idle_weight = 0 restores the old behaviour (drift to the top-left).
    MoveGenParams old = prm;
    old.idle_weight = 0.0;
    s = stalemate_map();
    s.set_cell(0, 0, 0, 0, 0);
    s.set_cell(5, 5, 0, 16, 0);
    auto c_old = generate_turns(s, Side::Us, old);
    CHECK(!c_old.empty() && c_old[0].turn[0].tx == 4 && c_old[0].turn[0].ty == 4);

    // (3) A real target always wins over idling: 2 takeable humans far away
    // (distance 9) beat 20 untakeable humans nearby.
    s = board(29, 15);
    s.set_cell(0, 0, 0, 16, 0);
    s.set_cell(28, 14, 0, 0, 16);
    s.set_cell(3, 3, 20, 0, 0);
    s.set_cell(0, 9, 2, 0, 0);
    auto c = generate_turns(s, Side::Us, prm);
    CHECK(!c.empty());
    {
        State after = s;
        apply_turn(after, c[0].turn, Side::Us, RandomMode::ForceWin, nullptr);
        bool closer_to_small = false;
        for (const Cell& cell : after.cells)
            if (cell.us > 0 && chebyshev(cell.x, cell.y, 0, 9) < 9) closer_to_small = true;
        CHECK(closer_to_small);
    }

    // (4) Humans we CAN take with all our creatures (even split in several
    // groups) do not trigger idling: the adjacent-conversion test still holds
    // with a lonely extra group around.
    s = board();
    s.set_cell(4, 4, 0, 6, 0);
    s.set_cell(5, 4, 5, 0, 0);
    s.set_cell(9, 9, 0, 0, 6);
    c = generate_turns(s, Side::Us, prm);
    CHECK(!c.empty() && contains_move(c[0].turn, 4, 4, 6, 5, 4));

    // (5) Danger still wins over idling: an enemy of 25 (>= 1.5 x 16) guards
    // the humans; our group must not end next to it.
    s = board(29, 15);
    s.set_cell(11, 7, 0, 16, 0);
    s.set_cell(14, 7, 20, 0, 0);
    s.set_cell(13, 8, 0, 0, 25);
    c = generate_turns(s, Side::Us, prm);
    CHECK(!c.empty());
    {
        State after = s;
        apply_turn(after, c[0].turn, Side::Us, RandomMode::ForceWin, nullptr);
        for (const Cell& cell : after.cells)
            if (cell.us > 0) CHECK(chebyshev(cell.x, cell.y, 13, 8) > 1);
    }

    // (6) Full stalemate game, movegen vs movegen, 200 plies with real dice:
    // nobody ever attacks the 20 humans, every turn is legal, and at the end
    // both groups wait near them (distance <= 2) instead of in a corner.
    std::mt19937 rng(8);
    s = stalemate_map();
    int random_battles = 0, illegal = 0;
    for (int ply = 0; ply < 200; ++ply) {
        Side side = (ply % 2 == 0) ? Side::Us : Side::Them;
        auto cands = generate_turns(s, side, prm);
        std::string reason;
        if (cands.empty() || !validate_turn(s, cands[0].turn, reason, side)) { ++illegal; break; }
        TurnReport r = apply_turn(s, cands[0].turn, side, RandomMode::Sample, &rng);
        if (r.has_random_battle()) ++random_battles;
    }
    CHECK(illegal == 0);
    CHECK(random_battles == 0);
    CHECK(s.total_humans() == 20 && s.total_us() == 16 && s.total_them() == 16);
    for (const Cell& cell : s.cells)
        if (cell.us > 0 || cell.them > 0) CHECK(chebyshev(cell.x, cell.y, 14, 7) <= 2);
}

// Runs every test of this file and prints the summary.
int main() {
    test_basic_choices();
    test_random_battle_policy();
    test_always_legal();
    test_idle();
    test_long_range();
    test_tournament_vs_random();
    test_speed();
    return check_summary();
}
