// test_eval.cpp - Unit tests for eval.cpp and the greedy bot (search.cpp),
// + local tournaments: greedy vs movegen-reflex, greedy vs random.
//
// Build & run: build.bat (Windows) or build.sh (Linux), then test_eval

#include <cmath>
#include <iostream>
#include <random>

#include "check.h"
#include "../src/bots.h"
#include "../src/eval.h"
#include "../src/movegen.h"
#include "../src/search.h"
#include "../tools/match.h"


// An empty board of the given size.
static State board(int w = 10, int h = 10) {
    State s;
    s.width = w;
    s.height = h;
    return s;
}

static const EvalParams P;

// Finished games: extinction and end of the MOVs, win / loss / tie values.
static void test_terminal() {
    State s = board();
    s.set_cell(1, 1, 0, 5, 0);
    CHECK(evaluate(s, Side::Us, 50, P) >= WIN_SCORE);        // they are extinct
    s = board();
    s.set_cell(1, 1, 0, 0, 5);
    CHECK(evaluate(s, Side::Us, 50, P) <= -WIN_SCORE);       // we are extinct
    s = board();
    s.set_cell(1, 1, 0, 7, 0);
    s.set_cell(8, 8, 0, 0, 5);
    CHECK(evaluate(s, Side::Us, 0, P) >= WIN_SCORE);         // time out, we lead
    s.set_cell(8, 8, 0, 0, 7);
    CHECK(evaluate(s, Side::Us, 0, P) == 0.0);               // time out, tie
}

// Zero-sum: swapping the sides (and who moves) negates the evaluation.
static void test_symmetry() {
    // Swapping the two sides (and who moves) must negate the evaluation.
    std::mt19937 rng(3);
    int bad = 0;
    for (int i = 0; i < 2000; ++i) {
        State s = random_map(rng, 10);
        // scatter a few groups
        for (int k = 0; k < 4; ++k) {
            int x = static_cast<int>(rng() % static_cast<unsigned>(s.width));
            int y = static_cast<int>(rng() % static_cast<unsigned>(s.height));
            if (!s.find(x, y)) s.set_cell(x, y, 0, (k % 2) ? 1 + static_cast<int>(rng() % 15) : 0,
                                          (k % 2) ? 0 : 1 + static_cast<int>(rng() % 15));
        }
        Side tm = (rng() % 2) ? Side::Us : Side::Them;
        double a = evaluate(s, tm, 50, P);
        double b = evaluate(swapped_view(s), opponent(tm), 50, P);
        if (std::fabs(a + b) > 1e-9) ++bad;
    }
    CHECK(bad == 0);
}

// Each feature of the evaluation on a small hand-made position.
static void test_features() {
    // Converting humans must be better than standing next to them.
    State before = board();
    before.set_cell(4, 4, 0, 6, 0);
    before.set_cell(5, 4, 5, 0, 0);
    before.set_cell(9, 9, 0, 0, 6);
    State after = board();
    after.set_cell(5, 4, 0, 11, 0);
    after.set_cell(9, 9, 0, 0, 6);
    CHECK(evaluate(after, Side::Them, 50, P) > evaluate(before, Side::Them, 50, P));

    // Human race: equal distance -> the player to move wins it.
    State race = board();
    race.set_cell(2, 5, 0, 6, 0);
    race.set_cell(8, 5, 0, 0, 6);
    race.set_cell(5, 5, 4, 0, 0);   // distance 3 for both
    EvalBreakdown bu, bt;
    evaluate(race, Side::Us, 50, P, &bu);
    evaluate(race, Side::Them, 50, P, &bt);
    CHECK(bu.humans > 0 && bt.humans < 0);

    // A human group only the enemy can take (too big for us) counts for them.
    State big = board();
    big.set_cell(1, 1, 0, 3, 0);
    big.set_cell(8, 8, 0, 0, 9);
    big.set_cell(2, 2, 5, 0, 0);
    EvalBreakdown bb;
    evaluate(big, Side::Us, 50, P, &bb);
    CHECK(bb.humans < 0);

    // Threat: an enemy 1.5x adjacent is very bad if THEY move next,
    // much less if we move next (we can run).
    State thr = board();
    thr.set_cell(4, 4, 0, 4, 0);
    thr.set_cell(5, 4, 0, 0, 6);
    EvalBreakdown t_them, t_us;
    evaluate(thr, Side::Them, 50, P, &t_them);
    evaluate(thr, Side::Us, 50, P, &t_us);
    CHECK(t_them.threats < t_us.threats && t_us.threats < 0);
    CHECK(std::fabs(t_them.threats - (-P.threat_adjacent * 4)) < 1e-9);

    // Fragmentation: same material in 2 groups is slightly worse than in 1.
    State one = board(), two = board();
    one.set_cell(4, 4, 0, 10, 0);
    two.set_cell(4, 4, 0, 5, 0);
    two.set_cell(4, 6, 0, 5, 0);
    one.set_cell(9, 9, 0, 0, 3);
    two.set_cell(9, 9, 0, 0, 3);
    CHECK(evaluate(one, Side::Us, 50, P) > evaluate(two, Side::Us, 50, P));
}

// The greedy bot picks the obvious move in simple positions.
static void test_greedy_choices() {
    SearchParams sp;
    // Converts adjacent humans.
    State s = board();
    s.set_cell(4, 4, 0, 6, 0);
    s.set_cell(5, 4, 5, 0, 0);
    s.set_cell(9, 9, 0, 0, 6);
    SearchResult r = choose_greedy(s, 100, sp);
    bool converts = false;
    for (const Move& m : r.turn) if (m.tx == 5 && m.ty == 4 && m.count >= 5) converts = true;
    CHECK(converts);
    // Does not stay next to a 1.5x enemy.
    s = board();
    s.set_cell(4, 4, 0, 4, 0);
    s.set_cell(6, 4, 0, 0, 7);
    r = choose_greedy(s, 100, sp);
    State after = s;
    apply_turn(after, r.turn, Side::Us, RandomMode::ForceWin, nullptr);
    bool safe = true;
    for (const Cell& c : after.cells)
        if (c.us > 0 && chebyshev(c.x, c.y, 6, 4) <= 1) safe = false;
    CHECK(safe);
}

// Greedy vs random and greedy vs movegen (printed; more wins expected).
static void test_tournaments() {
    SearchParams sp;
    Player greedy = [&](const State& v, int plies_left, std::mt19937&) {
        return choose_greedy(v, plies_left, sp).turn;
    };
    Player reflex = [&](const State& v, int plies_left, std::mt19937&) {
        MoveGenParams mg = sp.movegen;
        mg.allow_random_battles = random_battles_allowed(v, Side::Us, own_moves_left(plies_left));
        return generate_turns(v, Side::Us, mg)[0].turn;
    };
    Player random_player = [](const State& v, int, std::mt19937& rng) {
        return random_turn(v, rng);
    };
    MatchResult r1 = run_match("greedy vs random ", greedy, random_player, 100, 11);
    CHECK(r1.wins >= 95);
    MatchResult r2 = run_match("greedy vs movegen", greedy, reflex, 400, 12);
    CHECK(r2.wins > r2.losses);
}

// Human race (assignment): zero-sum, tempo on equal distances, and the
// map6 case where stepping towards the near humans must be the best step.
static void test_smooth_race() {
    EvalParams sm = P;
    // Exact zero-sum symmetry also holds for the smooth race.
    std::mt19937 rng(4);
    int bad = 0;
    for (int i = 0; i < 2000; ++i) {
        State s = random_map(rng, 10);
        Side tm = (rng() % 2) ? Side::Us : Side::Them;
        if (std::fabs(evaluate(s, tm, 50, sm) + evaluate(swapped_view(s), opponent(tm), 50, sm)) > 1e-9) ++bad;
    }
    CHECK(bad == 0);
    // Equal distances: the side to move has the advantage, smaller than before.
    State race = board();
    race.set_cell(2, 5, 0, 6, 0);
    race.set_cell(8, 5, 0, 0, 6);
    race.set_cell(5, 5, 4, 0, 0);
    EvalBreakdown bu, bt;
    evaluate(race, Side::Us, 50, sm, &bu);
    evaluate(race, Side::Them, 50, sm, &bt);
    CHECK(bu.humans > 0 && bt.humans < 0 && std::fabs(bu.humans + bt.humans) < 1e-9);
    // The map6 case: one group of 27, 15 humans 3 cells
    // away, other groups far. With the smooth race, stepping towards the 15
    // humans is the best whole-group step (it was the worst before).
    State m;
    m.width = 30; m.height = 30;
    int humans[][3] = {{4,14,5},{25,15,5},{11,0,15},{18,29,15},{13,15,3},{16,14,3},{1,4,5},{28,25,5},
                       {0,28,9},{29,1,9},{2,28,6},{27,1,6},{1,6,15},{28,23,15},{7,20,15},{22,9,15},{6,22,4},{23,7,4}};
    for (auto& h : humans) m.set_cell(h[0], h[1], h[2], 0, 0);
    m.set_cell(10, 3, 0, 0, 27);
    m.set_cell(19, 26, 0, 27, 0);
    double best = -1e18; int best_dist = 0;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            if (!dx && !dy) continue;
            State a = m;
            apply_turn(a, {{19, 26, 27, 19 + dx, 26 + dy}}, Side::Us, RandomMode::ForceWin, nullptr);
            double v = evaluate(a, Side::Them, 193, sm);
            if (v > best) { best = v; best_dist = chebyshev(19 + dx, 26 + dy, 18, 29); }
        }
    CHECK(best_dist == 2);  // the best step gets closer to (18,29)
}

// Runs every test of this file and prints the summary.
int main() {
    test_terminal();
    test_symmetry();
    test_features();
    test_greedy_choices();
    test_smooth_race();
    test_tournaments();
    return check_summary();
}
