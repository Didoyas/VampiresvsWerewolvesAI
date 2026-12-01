// test_tools.cpp - Tests for the map tools (tools/maps.cpp) used by selfplay:
// loading the professor's XML maps (maps/ and maps/generated/).
// Run from the project root (it reads the folder `maps`).

#include <iostream>
#include <sstream>
#include <string>

#include "check.h"
#include "../tools/maps.h"
#include "../tools/match.h"

// The 11 real maps load, are point-symmetric, and spot values are right.
static void test_load_real_maps() {
    std::vector<std::pair<std::string, State>> maps;
    try {
        maps = load_maps({"maps"});
    } catch (const std::exception& e) {
        std::cerr << e.what() << " (run the tests from the project root)\n";
    }
    CHECK(maps.size() == 11);  // map1..map11, the test_* maps are skipped
    for (const auto& [name, s] : maps) {
        CHECK(is_symmetric(s));  // every map of MapGenerator.exe is point-symmetric
        CHECK(s.total_us() > 0 && s.total_us() == s.total_them());
        for (const Cell& c : s.cells) CHECK(in_bounds(s, c.x, c.y));
    }
    // Spot checks against the files (vampires = us, werewolves = them).
    State m1 = load_map("maps/map1.xml");
    CHECK(m1.width == 10 && m1.height == 10);
    CHECK(m1.find(9, 5) && m1.find(9, 5)->us == 16);
    CHECK(m1.find(0, 4) && m1.find(0, 4)->them == 16);
    CHECK(m1.find(0, 9) && m1.find(0, 9)->humans == 13);
    CHECK(m1.total_humans() == 2 * (13 + 7 + 2 + 9 + 1));
    State m11 = load_map("maps/map11.xml");
    CHECK(m11.width == 50 && m11.height == 50 && m11.total_humans() > 0);
    int houses = 0;
    for (const Cell& c : m11.cells) houses += c.humans > 0;
    CHECK(houses == 30);

    // Errors are reported, not crashes.
    bool thrown = false;
    try { load_map("maps/does_not_exist.xml"); } catch (const std::exception&) { thrown = true; }
    CHECK(thrown);
}

// Every map of maps/generated loads and is symmetric.
static void test_generated_maps() {
    // Maps made with the professor's MapGenerator.exe (tools/make_maps.sh).
    std::vector<std::pair<std::string, State>> maps;
    try {
        maps = load_maps({"maps/generated"});
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
    }
    CHECK(maps.size() >= 10);
    int bad = 0;
    for (const auto& [name, s] : maps) {
        int houses = 0;
        bool ok = is_symmetric(s) && s.total_us() > 0;
        for (const Cell& c : s.cells) {
            if (!in_bounds(s, c.x, c.y)) ok = false;
            if (c.humans > 0) { ++houses; if (c.humans > 19) ok = false; }
        }
        if (!ok || houses % 2 != 0) ++bad;
    }
    CHECK(bad == 0);
}

// The game statistics of selfplay on a scripted game, all values known.
static void test_game_statistics() {
    // Scripted game on a 6x1 strip, every number known in advance:
    //   A (us)   : 5 at (0,0), humans 3 at (1,0)
    //   B (them) : 2 at (5,0), humans 1 at (4,0)
    // ply 1 A converts the 3 humans (8 at (1,0)); ply 2 B converts 1 (3 at (4,0));
    // ply 3 A moves to (2,0); ply 4 B moves to (3,0), adjacent to A;
    // ply 5 A (8 >= 1.5 x 3) kills B -> extinction, A wins by 8.
    State s;
    s.width = 6;
    s.height = 1;
    s.set_cell(0, 0, 0, 5, 0);
    s.set_cell(1, 0, 3, 0, 0);
    s.set_cell(4, 0, 1, 0, 0);
    s.set_cell(5, 0, 0, 0, 2);
    int a_ply = 0, b_ply = 0;
    Player a = [&](const State&, int, std::mt19937&) {
        ++a_ply;
        if (a_ply == 1) return Turn{{0, 0, 5, 1, 0}};
        if (a_ply == 2) return Turn{{1, 0, 8, 2, 0}};
        return Turn{{2, 0, 8, 3, 0}};
    };
    Player b = [&](const State&, int, std::mt19937&) {  // B sees itself as `us`
        ++b_ply;
        if (b_ply == 1) return Turn{{5, 0, 2, 4, 0}};
        return Turn{{4, 0, 3, 3, 0}};
    };
    std::mt19937 rng(1);
    std::ostringstream trace;
    GameRecord g = play_game_record(s, a, b, true, rng, 200, &trace);
    CHECK(g.result == 1 && g.margin == 8 && g.plies == 5 && g.extinction && !g.illegal);
    CHECK(g.humans_start == 4 && g.humans_left == 0);
    CHECK(g.a_humans == 3 && g.b_humans == 1);
    CHECK(g.a_kills == 3 && g.b_kills == 0);
    CHECK(g.a_random == 0 && g.b_random == 0);
    CHECK(g.a_moves == 3 && g.b_moves == 2);
    CHECK(trace.str().find("(extinction)") != std::string::npos);

    // An illegal turn loses at once and is reported.
    Player cheater = [](const State&, int, std::mt19937&) { return Turn{{0, 0, 99, 1, 0}}; };
    GameRecord c = play_game_record(s, cheater, b, true, rng);
    CHECK(c.illegal && c.result == -1 && c.plies == 0);
}

// Runs every test of this file and prints the summary.
int main() {
    test_load_real_maps();
    test_generated_maps();
    test_game_statistics();
    return check_summary();
}
