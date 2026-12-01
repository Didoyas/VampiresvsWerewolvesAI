// players.h - Bot configurations for the local tools (selfplay, audit,
// inspect): "bot=alphabeta think=50 inner=4 human_weight=0.5 ..." strings,
// turned into SearchParams and into players for the match harness.

#pragma once

#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "../src/bots.h"
#include "../src/search.h"
#include "match.h"

struct BotConfig {
    std::string bot = "alphabeta";
    SearchParams p;
    std::string text;  // as given on the command line
};

// Every setting a bot accepts: name -> where it is stored (as a double).
// Integers are stored through a double and rounded.
struct Setting {
    const char* name;
    const char* help;
    double* d = nullptr;
    int* i = nullptr;
    bool* b = nullptr;  // given as 0 or 1
};

// Table of every setting a bot accepts, each pointing into the
// SearchParams of `c` (so parsing a setting writes it directly).
inline std::vector<Setting> settings_of(BotConfig& c) {
    SearchParams& p = c.p;
    return {
        {"think", "alphabeta: milliseconds per move", &p.think_time_s, nullptr},
        {"depth", "alphabeta: maximum depth", nullptr, &p.max_depth},
        {"inner", "alphabeta: candidate turns below the root", nullptr, &p.inner_width},
        {"gain_bonus", "alphabeta: reward earlier gains (D32)", &p.gain_bonus, nullptr},
        {"tt", "alphabeta: 1 = transposition table (D43)", nullptr, nullptr, &p.use_tt},
        {"width", "move generator: candidate turns (root)", nullptr, &p.movegen.width},
        {"per_group", "move generator: actions per group", nullptr, &p.movegen.per_group},
        {"max_groups", "move generator: no split beyond", nullptr, &p.movegen.max_groups},
        {"prospect_weight", "move generator", &p.movegen.prospect_weight, nullptr},
        {"distance_decay", "move generator", &p.movegen.distance_decay, nullptr},
        {"contested_factor", "move generator", &p.movegen.contested_factor, nullptr},
        {"merge_weight", "move generator", &p.movegen.merge_weight, nullptr},
        {"danger_weight", "move generator", &p.movegen.danger_weight, nullptr},
        {"idle_weight", "move generator", &p.movegen.idle_weight, nullptr},
        {"split_cost", "move generator: cost of a split (D33)", &p.movegen.split_cost, nullptr},
        {"keep_stay", "move generator: 1 = every group keeps 'stay' (D39)", nullptr, nullptr, &p.movegen.keep_stay},
        {"target_decay", "move generator: decay for humans/prey, 0 = distance_decay (D39)", &p.movegen.target_decay, nullptr},
        {"contest_radius", "move generator: contested only if the enemy is this close, 0 = off (D39)", nullptr, &p.movegen.contest_radius},
        {"long_range_board", "move generator: D39 settings only if max(width,height) >= this, 0 = always (D41)", nullptr, &p.movegen.long_range_board},
        {"human_weight", "evaluation", &p.eval.human_weight, nullptr},
        {"human_decay", "evaluation", &p.eval.human_decay, nullptr},
        {"threat_adjacent", "evaluation", &p.eval.threat_adjacent, nullptr},
        {"threat_weight", "evaluation", &p.eval.threat_weight, nullptr},
        {"threat_decay", "evaluation", &p.eval.threat_decay, nullptr},
        {"split_weight", "evaluation", &p.eval.split_weight, nullptr},
    };
}

// Parses "key=value key=value" (spaces or commas). Throws on error.
inline BotConfig parse_bot(const std::string& text) {
    BotConfig c;
    c.text = text;
    std::string spec = text;
    for (char& ch : spec)
        if (ch == ',') ch = ' ';
    std::istringstream in(spec);
    std::string token;
    while (in >> token) {
        std::size_t eq = token.find('=');
        if (eq == std::string::npos) throw std::runtime_error("expected key=value, got '" + token + "'");
        std::string key = token.substr(0, eq), value = token.substr(eq + 1);
        if (key == "bot") {
            if (value != "alphabeta" && value != "greedy" && value != "movegen" && value != "random")
                throw std::runtime_error("unknown bot '" + value + "'");
            c.bot = value;
            continue;
        }
        bool found = false;
        for (Setting& s : settings_of(c)) {
            if (key != s.name) continue;
            double v = std::stod(value);
            if (key == "think") v /= 1000.0;  // given in ms, stored in s
            if (s.d) *s.d = v;
            else if (s.i) *s.i = static_cast<int>(std::lround(v));
            else *s.b = v != 0.0;
            found = true;
        }
        if (!found) throw std::runtime_error("unknown setting '" + key + "' (see --list-settings)");
    }
    return c;
}

// Turns a configuration into a Player (a function: board -> turn).
inline Player make_player(const BotConfig& c) {
    const SearchParams p = c.p;
    if (c.bot == "alphabeta")
        return [p](const State& v, int plies_left, std::mt19937&) {
            return choose_alphabeta(v, plies_left, p).turn;
        };
    if (c.bot == "greedy")
        return [p](const State& v, int plies_left, std::mt19937&) {
            return choose_greedy(v, plies_left, p).turn;
        };
    if (c.bot == "movegen")
        return [p](const State& v, int plies_left, std::mt19937&) {
            MoveGenParams mg = p.movegen;
            mg.allow_random_battles = random_battles_allowed(v, Side::Us, own_moves_left(plies_left));
            return generate_turns(v, Side::Us, mg)[0].turn;
        };
    return [](const State& v, int, std::mt19937& rng) { return random_turn(v, rng); };
}

// Prints every setting with its default value (--list-settings).
inline void list_settings() {
    BotConfig c;
    std::cout << "bot = alphabeta | greedy | movegen | random   (default alphabeta)\n";
    for (Setting& s : settings_of(c)) {
        double def = s.d ? *s.d : (s.i ? *s.i : (*s.b ? 1.0 : 0.0));
        if (std::string(s.name) == "think") def *= 1000.0;
        std::cout << "  " << std::left << std::setw(18) << s.name << " default " << std::setw(8)
                  << def << " (" << s.help << ")\n";
    }
}

