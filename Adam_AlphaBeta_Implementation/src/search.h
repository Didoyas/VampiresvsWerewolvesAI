// search.h - Choosing our turns
//
//   choose_greedy      depth 1, evaluate the board after each
//                      candidate turn, play the best
//   choose_alphabeta   minimax with alpha-beta pruning over several
//                      plies (1 ply = 1 full turn), random battles as chance
//                      nodes, iterative deepening within a time budget

#pragma once

#include <ostream>

#include "eval.h"
#include "game.h"
#include "movegen.h"
#include "rules.h"

struct SearchParams {
    MoveGenParams movegen;     // movegen.width = candidate turns at the root
    EvalParams eval;
    int inner_width = 4;       // candidate turns per node below the root (in timed
                               // play 4 beat greedy 102-39, 8 only 88-58)
    int max_depth = 30;        // iterative deepening never goes deeper
    double think_time_s = 1.0; // time budget per turn
    double gain_bonus = 0.03;  // reward earlier gains, material gained on a path x depth still to search x gain_bonus
                               // (54.5 % ± 6.5 % alone; 57.9 % ± 3.7 % over 444 games
                               // with the one-target human race and split_cost)
    bool use_tt = true;        // transpo table (true by default): 12.3 -> 17.0 plies
                               // on average at 1 s (90 positions), 60.8 % ± 4.9 %
                               // against the same AI without it (222 games)

    // Debugging (off by defaault), if set: the alpha-beta tree is written
    // there, down to 'trace_depth' plies from the root (every node: move,
    // window, value, cutoffs; leaves: evaluation details)
    std::ostream* trace = nullptr;
    int trace_depth = 4;
};

struct SearchResult {
    Turn turn;
    double value = 0.0;   // value of the chosen turn (for us)
    int candidates = 0;   // candidate turns at the root
    int depth = 0;        // deepest completed iteration (alpha-beta)
    long nodes = 0;       // positions visited (alpha-beta)
};

// Value of 'side' playing 'turn' on 's', with 'plies_left' MOVs
// left in the game before this turn. Random battles are chance nodes with
// two outcomes: all won (expected survivors) with probability P,
// all lost with probability 1 - P (P = mean of the battles' P)
double value_after_turn(const State& s, const Turn& turn, Side side, int plies_left,
                        const SearchParams& p);

// Greedy bot (best candidate for us after one ply)
SearchResult choose_greedy(const State& s, int plies_left, const SearchParams& p);

// Alpha-beta bot (iterative deepening alpha-beta)
SearchResult choose_alphabeta(const State& s, int plies_left, const SearchParams& p);

// Value (for us, we are to move) of 's' searched to exactly 'depth' plies by
// alpha-beta, without time limit. Used by the tests to compare alpha-beta
// with plain minimax (same value expected)
double alphabeta_value(const State& s, int depth, int plies_left, const SearchParams& p);

// Our own moves left (including the current one) when we are to move with
// 'plies_left' MOVs left in the game
inline int own_moves_left(int plies_left) { return (plies_left + 1) / 2; }
