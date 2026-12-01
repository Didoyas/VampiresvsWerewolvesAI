// eval.cpp - see eval.h

#include "eval.h"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <vector>

// One-line text of the breakdown for the logs
std::string EvalBreakdown::to_string() const {
    std::ostringstream o;
    o << "eval " << total;
    if (terminal) o << " (game over)";
    else o << " = material " << material << " + humans " << humans << " + threats "
           << threats << " - groups " << groups;
    return o.str();
}

// Human race credit of 'side': each of its groups is credited
// for ONE human group it can convert (its size is >= the humans), worth
// h x decay^d (d = distance, minus half a cell for the side to move: it
// arrives first on equal distances), and each human group is credited to at
// most one group
// A single army cannot take every human group at once: crediting all of them 
// made "close to everything" worth more than "take the next one"
// Tested: crediting every human group scored 44.7 % ± 6.8 % against the
// previous version; one target per group never left a reachable human group
// untaken for 5 turns or more (longest wait 4 turns instead of 17)
static double assigned_credit(const State& s, Side side, Side to_move, double decay) {
    struct Pair { double value; std::size_t group, human; };
    std::vector<const Cell*> groups, humans;
    for (const Cell& c : s.cells) {
        if (count_of(c, side) > 0) groups.push_back(&c);
        if (c.humans > 0) humans.push_back(&c);
    }
    std::vector<Pair> pairs;
    for (std::size_t g = 0; g < groups.size(); ++g)
        for (std::size_t h = 0; h < humans.size(); ++h) {
            if (humans[h]->humans > count_of(*groups[g], side)) continue;  // cannot convert it
            const int steps = chebyshev(groups[g]->x, groups[g]->y, humans[h]->x, humans[h]->y);
            double d = steps - (to_move == side ? 0.5 : 0.0);
            pairs.push_back({humans[h]->humans * std::pow(decay, d), g, h});
        }
    std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.value > b.value; });
    std::vector<bool> group_used(groups.size(), false), human_used(humans.size(), false);
    double total = 0.0;
    for (const Pair& p : pairs) {
        if (group_used[p.group] || human_used[p.human]) continue;
        group_used[p.group] = human_used[p.human] = true;
        total += p.value;
    }
    return total;
}

// Value of the board for us (formula in eval.h), or +/- WIN_SCORE if the game is over
double evaluate(const State& s, Side to_move, int plies_left, const EvalParams& p,
                EvalBreakdown* details) {
    EvalBreakdown b;
    const int us = s.total_us(), them = s.total_them();

    // Terminal states
    // A species has disappeared, or no MOV is left: the bigger one wins
    // We add the material so that bigger wins are preferred, and subtract
    // nothing for time: the search prefers faster wins by itself
    if (us == 0 || them == 0 || plies_left <= 0) {
        b.terminal = true;
        b.material = us - them;
        if (us > them) b.total = WIN_SCORE + (us - them);
        else if (us < them) b.total = -WIN_SCORE + (us - them);
        else b.total = 0.0;  // tie
        if (details) *details = b;
        return b.total;
    }

    // Material
    b.material = us - them;

    // Humans
    // Our credit for the humans we can reach minus theirs (assigned_credit()).
    b.humans = assigned_credit(s, Side::Us, to_move, p.human_decay) -
               assigned_credit(s, Side::Them, to_move, p.human_decay);

    // Threats
    // For each group, the strongest threat against it: an enemy group
    // >= 1.5x its size. Adjacent with the attacker to move = almost certain
    // kill; otherwise the victim can usually run away -> small, decaying value
    for (const Cell& victim : s.cells) {
        Side vside;
        if (victim.us > 0) vside = Side::Us;
        else if (victim.them > 0) vside = Side::Them;
        else continue;
        int v = count_of(victim, vside);
        Side attacker = opponent(vside);
        double worst = 0.0;
        for (const Cell& a : s.cells) {
            int n = count_of(a, attacker);
            if (n == 0 || 2 * n < 3 * v) continue;
            int d = chebyshev(a.x, a.y, victim.x, victim.y);
            double t = (d == 1 && to_move == attacker)
                           ? p.threat_adjacent
                           : p.threat_weight * std::pow(p.threat_decay, d - 1);
            worst = std::max(worst, t);
        }
        double value = worst * v;
        b.threats += (vside == Side::Them) ? value : -value;
    }

    // Fragmentation
    int our_groups = 0, their_groups = 0;
    for (const Cell& c : s.cells) {
        if (c.us > 0) ++our_groups;
        if (c.them > 0) ++their_groups;
    }
    // (our_groups - 1) - (their_groups - 1)
    b.groups = p.split_weight * (our_groups - their_groups);

    b.humans *= p.human_weight;
    b.total = b.material + b.humans + b.threats - b.groups;
    if (details) *details = b;
    return b.total;
}
