// eval.h - Evaluation function: how good is a board for US?
//
//   eval = material                          (us - them)
//        + human_weight  * human race        (humans each side will get first)
//        + threat_weight * threats           (1.5x kills available / suffered)
//        - split_weight  * extra groups      (fragmentation)
//   or   +/- WIN_SCORE for finished games
//
// Everything is measured in "creatures", so the weights read as "how many
// creatures is this worth". The function is symmetric: evaluating the board
// for the opponent gives exactly the opposite value (zero-sum game)

#pragma once

#include <string>

#include "game.h"

constexpr double WIN_SCORE = 1e6;

struct EvalParams {
    double human_weight = 0.5;      // weight of the human race (0.7 tested: 50.9 % ± 4.7 %
                                    // against 0.5 over 222 games, no gain)
    double human_decay = 0.95;      // a human group of size h at distance d is worth
                                    // h x decay^d. 0.95 beat 0.85 in greedy self-play:
                                    // +83 net wins over 600 games, +56 over 1000 others
    double threat_adjacent = 0.9;   // victim adjacent, attacker to move: almost dead
    double threat_weight = 0.3;     // other threats
    double threat_decay = 0.5;      // threats x decay^distance
    double split_weight = 0.5;      // per group beyond the first
};

// Details of an evaluation (only for logs/testing)
struct EvalBreakdown {
    double material = 0, humans = 0, threats = 0, groups = 0, total = 0;
    bool terminal = false;
    // One-line text of the breakdown for the logs
    std::string to_string() const;
};

// Value of 's' for US. 'to_move' = the player who plays next (an adjacent 1.5x kill is real only if the attacker moves first)
// 'plies_left' = MOVs left in the game (for both players)
double evaluate(const State& s, Side to_move, int plies_left, const EvalParams& p,
                EvalBreakdown* details = nullptr);
