// movegen.h - Candidate turns generation
//
// The number of legal turns is too big (every group can be
// split in many ways towards 8 directions, and the choices of all groups
// multiply). The search can only look at a few of them, so this file
// proposes a short, ordered list of sensible legal turns:
//
//   - per group: a few candidate ACTIONS each with a quick score
//   - the top 'per_group' actions of every group are combined into full
//     turns by a small beam search that respects rule 5, keeping the best
//     'width' turns
//   - every resulting turn is checked with validate_turn()
//
// The quick score is not the evaluation function (eval.cpp), it only orders
// the candidates so that the search looks at the promising ones first

#pragma once

#include <vector>

#include "game.h"

struct MoveGenParams {
    int width = 12;            // max number of full turns returned
    int per_group = 4;         // max actions kept per group before combining
    int max_groups = 4;        // max splitted groups
    bool allow_random_battles = false;  // see random_battles_allowed()

    // Quick-score weights (see score_part in movegen.cpp)
    double prospect_weight = 0.5;   // value of a target we are walking to
    double distance_decay = 0.8;    // value x decay^distance
    double contested_factor = 0.2;  // the enemy reaches the target first
    double merge_weight = 0.1;      // small attraction between our groups
    double danger_weight = 1.0;     // ending next to an enemy >= 1.5x us
    double split_cost = 0.25;       // subtracted from every splits quick score:
                                    // a splits two parts each get a prospect bonus;
                                    // 0.25 vs 0: 56.3 % ± 5.0 % over 222 games, split
                                    // then re-merge 2.8 -> 1.1 per 100 turns
    double idle_weight = 0.05;      // no real target: drift towards humans
                                    // bigger than all our creatures together (fixes
                                    // groups idling in a corner; no loss of strength
                                    // over 2000 games: 969-983 and 1008-952)

    // Long-range planning, used on big boards only: on a board whose larger
    // side is < long_range_board, generate_turns() switches the
    // three settings below off. On 40x40 and 50x50 boards they scored 61.0 % ± 9.3 %
    // against the same AI without them (226 games), but 46.1 % ± 6.5 % on smaller
    // boards, hence the switch
    bool keep_stay = true;          // every group keeps its "stay" action in the
                                    // beam, so rule 5 can never empty it (without it:
                                    // empty beam in 1.0-1.2 % of calls with 2+ groups)
    double target_decay = 0.9;      // decay^distance for humans and prey targets;
                                    // 0 = distance_decay (merging always uses it)
    int contest_radius = 4;         // a target is contested only if the enemy is
                                    // also within this distance of it
    int long_range_board = 40;      // the three settings above apply when
                                    // max(width, height) >= this (0 = always)
};

// A full turn with its quick score
struct Candidate {
    Turn turn;
    double score = 0.0;
};

// Returns at most params.width legal, non-empty turns for 'side', best
// first. Returns an empty list only if 'side' has no creature
std::vector<Candidate> generate_turns(const State& s, Side side, const MoveGenParams& params);

// Endgame policy for random battles:
// allowed only when no humans are left, 'side' is behind on material, and
// at most 'endgame_moves' of its own moves remain (on average a random battle
// loses creatures: about -3.1 for 5 attackers against 6 humans)
bool random_battles_allowed(const State& s, Side side, int moves_left, int endgame_moves = 20);
