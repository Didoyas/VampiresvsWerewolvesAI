// rules.h - What happens when a turn is played: movements, merges,
// conversions, kills and random battles
//
// apply_turn() is used:
//   - by main.cpp, to predict the board after each of our turns and compare
//     it with what the server sends back (detects any rule we got wrong)
//   - by the search, to compute successor states
//   - by the self-play simulator (tools/match.h), with real dice

#pragma once

#include <random>
#include <string>
#include <vector>

#include "game.h"

// How random battles are decided
enum class RandomMode {
    Sample,     // real random draw (one die per creature), rng
    ForceWin,   // attackers win, survivors = expected number (rounded)
    ForceLose,  // attackers lose, defender survivors = expected number (rounded)
};

enum class FightKind {
    Convert,          // attackers >= humans: all humans converted, no loss
    Kill,             // attackers >= 1.5 x enemies: enemies die, no loss
    AttackersKilled,  // enemies >= 1.5 x attackers: attackers die, no loss
    RandomBattle,     // anything else
};

// Record of one fight
struct Fight {
    int x = 0, y = 0;
    Side attacker = Side::Us;
    int attackers = 0;
    int defenders = 0;
    bool vs_humans = false;
    FightKind kind = FightKind::Convert;
    double p = 1.0;               // attackers win proba
    bool attackers_won = false;
};

struct TurnReport {
    std::vector<Fight> fights;
    // True if at least one fight of the turn was a random battle
    bool has_random_battle() const;
};

// Probability that 'attackers' beat 'defenders' in a random battle:
//   A == D : 0.5
//   A < D : A / (2D)
//   A > D : A/D - 0.5
double win_probability(int attackers, int defenders);

// Plays 'turn' for player 'side' on 's' (modified in place)
// 'rng' is only used with RandomMode::Sample
TurnReport apply_turn(State& s, const Turn& turn, Side side, RandomMode mode, std::mt19937* rng);

// Text form of a fight for the logs. show_outcome = false: do not print won/lost (used for predictions, where the
// random outcome is not known yet)
std::string fight_to_string(const Fight& f, bool show_outcome = true);
