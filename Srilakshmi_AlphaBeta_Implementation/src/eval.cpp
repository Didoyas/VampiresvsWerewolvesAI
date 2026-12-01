// eval.cpp
// The heuristic: one number for a board, positive when it is good for `me`.
// It runs at every leaf of the search, so it only loops over groups.
//
//   1. win / loss     +-1e6, minus ply so that faster wins score higher
//   2. material       creatures difference, plus a ratio (8 vs 4 is safer than 108 vs 104)
//   3. food race      each human group counts for the side that can eat it and
//                     gets there first; the side to move wins ties
//   4. attack or run  enemies we can kill nearby are good, enemies that can kill
//                     us nearby are bad, worse if the attacker moves next
//   5. game phase     with no humans left, fights count double
//   6. extras         fewer groups, a slight preference for the centre
#include "twilight.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <vector>

namespace {

// One copy per thread, for the tuner.
thread_local EvalWeights W;

// Moves can be diagonal, so the distance is max(|dx|, |dy|).
int dist(const Group& a, const Group& b) {
    return std::max(std::abs(a.x - b.x), std::abs(a.y - b.y));
}
bool sureKill(int attackers, int defenders) { return attackers >= 1.5 * defenders; }

// Distance from the closest group of `side` that can convert `h`.
int eatDistance(const std::vector<const Group*>& side, const Group& h) {
    int best = INT_MAX;
    for (const Group* g : side)
        if (g->count >= h.count) best = std::min(best, dist(*g, h));
    return best;
}

double centreScore(const State& s, const std::vector<const Group*>& side) {
    double cx = (s.cols - 1) / 2.0, cy = (s.rows - 1) / 2.0;
    double maxD = std::max(1.0, std::max(cx, cy)), v = 0;
    for (const Group* g : side)
        v -= g->count * std::max(std::abs(g->x - cx), std::abs(g->y - cy)) / maxD;
    return v;
}

}  // namespace

void setEvalWeights(const EvalWeights& w) { W = w; }
EvalWeights getEvalWeights() { return W; }

double evaluate(const State& s, Species me, int ply, Species toMove) {
    const Species enemy = enemyOf(me);
    std::vector<const Group*> mine, theirs, humans;
    int myCount = 0, theirCount = 0;
    for (const Group& g : s.groups) {
        if (g.count <= 0) continue;
        if (g.species == me)                  { mine.push_back(&g);   myCount += g.count; }
        else if (g.species == enemy)          { theirs.push_back(&g); theirCount += g.count; }
        else if (g.species == Species::Human)   humans.push_back(&g);
    }

    // 1. Win / loss.
    if (myCount == 0 && theirCount == 0) return 0;
    if (theirCount == 0) return  1e6 - ply;
    if (myCount == 0)    return -1e6 + ply;

    // 2. Material.
    double score = W.material * (myCount - theirCount)
                 + W.ratio * double(myCount - theirCount) / (myCount + theirCount);

    // 3. Food race.
    for (const Group* h : humans) {
        int dMe = eatDistance(mine, *h), dThem = eatDistance(theirs, *h);
        if (dMe == INT_MAX && dThem == INT_MAX) continue;
        bool oursFirst = dMe < dThem || (dMe == dThem && toMove == me);
        int d = std::max(1, oursFirst ? dMe : dThem);
        score += (oursFirst ? 1 : -1) * W.food * h->count / d;
    }

    // 4. Attack or run, and 5. game phase.
    double fight = humans.empty() ? 2.0 : 1.0;
    for (const Group* a : mine)
        for (const Group* b : theirs) {
            int d = std::max(1, dist(*a, *b));
            if (sureKill(a->count, b->count)) {
                score += fight * W.prey * b->count / d;
                if (d == 1 && toMove == me) score += W.strike * b->count;
            } else if (sureKill(b->count, a->count)) {
                score -= fight * W.danger * a->count / d;
                if (d == 1 && toMove == enemy) score -= W.strike * a->count;
            } else if (d == 1) {
                // No sure winner: bad for the smaller side.
                score -= W.risk * (a->count < b->count ? a->count : -b->count);
            }
        }

    // 6. Extras.
    score -= W.groups * (double(mine.size()) - double(theirs.size()));
    score += W.centre * (centreScore(s, mine) - centreScore(s, theirs));
    return score;
}
