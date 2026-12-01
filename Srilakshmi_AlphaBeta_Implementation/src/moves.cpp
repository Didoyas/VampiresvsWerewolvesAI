// moves.cpp
// Candidate turns. With splits there are far too many turns to search them all,
// so each group gets a few options (stay, step, or split towards two human
// groups), each option gets a quick score, and the options are combined into a
// short list of legal turns, best first (which also helps alpha-beta prune).
#include "twilight.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace {

// The PDF says a MOV holds at most as many moves as we have groups. If the
// official server rejected splits, setting this to false would only move
// whole groups.
constexpr bool   ALLOW_SPLITS     = true;
constexpr int    MAX_TURNS        = 20;    // turns returned per position
constexpr int    MAX_OPTIONS_SOLO = 9;     // options kept when we have one group

// Weights of the quick score.
constexpr double W_EAT     = 10.0;  // eating humans now
constexpr double W_KILL    = 12.0;  // killing an enemy group for sure now
constexpr double W_GAMBLE  = 8.0;   // per creature sent into a random battle
constexpr double W_SUICIDE = 20.0;  // per creature walking into a sure loss
constexpr double W_EXPOSED = 15.0;  // ending next to an enemy that can kill us
constexpr double W_FOOD    = 3.0;   // closer to humans we can take first
constexpr double W_PREY    = 2.0;   // closer to enemies we can kill
constexpr double W_FLEE    = 4.0;   // away from enemies that can kill us
constexpr double W_MERGE   = 2.0;   // joining one of our groups
constexpr double W_CENTRE  = 0.1;   // tie-breaker
constexpr double W_SPLIT   = 5.0;   // cost of a split

int dist(int x1, int y1, int x2, int y2) {  // max(|dx|, |dy|)
    return std::max(std::abs(x1 - x2), std::abs(y1 - y2));
}
int sgn(int v) { return (v > 0) - (v < 0); }
bool sureKill(int attackers, int defenders) { return attackers >= 1.5 * defenders; }

const Group* groupAt(const State& s, int x, int y) {
    for (const Group& g : s.groups)
        if (g.x == x && g.y == y && g.count > 0) return &g;
    return nullptr;
}

// What one group does: no move (stay), one move, or two moves (split).
struct Option {
    std::vector<Move> moves;
    double score = 0;
};

// Value of `n` of our creatures standing on (x, y). `ignoreEnemy` is the enemy
// group we kill this turn, so it is not counted as a threat.
double positionValue(const State& s, Species who, int x, int y, int n,
                     const Group* ignoreEnemy) {
    Species enemy = enemyOf(who);
    double v = 0;

    double bestFood = 0, bestPrey = 0, threat = 0;
    for (const Group& g : s.groups) {
        if (&g == ignoreEnemy || g.count <= 0) continue;
        int d = std::max(1, dist(x, y, g.x, g.y));

        if (g.species == Species::Human && g.count <= n) {
            // The enemy moves right after us, so it wins ties.
            bool enemyFirst = false;
            for (const Group& e : s.groups)
                if (e.species == enemy && e.count >= g.count &&
                    dist(e.x, e.y, g.x, g.y) <= dist(x, y, g.x, g.y)) { enemyFirst = true; break; }
            if (!enemyFirst) bestFood = std::max(bestFood, double(g.count) / d);
        } else if (g.species == enemy) {
            if (sureKill(n, g.count))      bestPrey = std::max(bestPrey, double(g.count) / d);
            else if (sureKill(g.count, n)) {
                threat += double(n) / d;
                if (d <= 1) v -= W_EXPOSED * n;
            } else if (g.count > n && d <= 1) {
                v -= W_GAMBLE * n;  // it would probably win a fight
            }
        }
    }
    v += W_FOOD * bestFood + W_PREY * bestPrey - W_FLEE * threat;

    double cx = (s.cols - 1) / 2.0, cy = (s.rows - 1) / 2.0;
    double maxD = std::max(1.0, std::max(cx, cy));
    v -= W_CENTRE * n * std::max(std::abs(x - cx), std::abs(y - cy)) / maxD;
    return v;
}

// Immediate result of sending `n` creatures onto (x, y). Sets `killed` to the
// enemy group we remove, if any.
double arrivalValue(const State& s, Species who, int x, int y, int n, const Group** killed) {
    *killed = nullptr;
    const Group* t = groupAt(s, x, y);
    if (!t) return 0;
    if (t->species == who) return W_MERGE;
    if (t->species == Species::Human) {
        if (n >= t->count) return W_EAT * t->count;
        return -W_GAMBLE * n;
    }
    if (sureKill(n, t->count)) { *killed = t; return W_KILL * t->count; }
    if (sureKill(t->count, n)) return -W_SUICIDE * n;
    return -W_GAMBLE * n;
}

// Our size on the target cell after arriving.
int sizeAfter(const State& s, Species who, int x, int y, int n) {
    const Group* t = groupAt(s, x, y);
    if (!t) return n;
    if (t->species == who) return n + t->count;
    if (t->species == Species::Human && n >= t->count) return n + t->count;
    return n;
}

// Score of moving `n` creatures of `g` to (x, y), compared with staying.
double moveScore(const State& s, Species who, const Group& g, int x, int y, int n) {
    const Group* killed = nullptr;
    double v = arrivalValue(s, who, x, y, n, &killed);
    v += positionValue(s, who, x, y, sizeAfter(s, who, x, y, n), killed);
    v -= positionValue(s, who, g.x, g.y, g.count, nullptr) * (double(n) / g.count);
    return v;
}

std::vector<Option> optionsForGroup(const State& s, const Group& g, Species who) {
    std::vector<Option> opts;
    opts.push_back(Option{});  // stay, score 0

    // Whole group to each neighbour.
    for (int dx = -1; dx <= 1; ++dx)
        for (int dy = -1; dy <= 1; ++dy) {
            if (!dx && !dy) continue;
            int x = g.x + dx, y = g.y + dy;
            if (x < 0 || y < 0 || x >= s.cols || y >= s.rows) continue;
            Option o;
            o.moves.push_back({g.x, g.y, g.count, x, y});
            o.score = moveScore(s, who, g, x, y, g.count);
            opts.push_back(o);
        }

    // Split towards two human groups, each part big enough to convert its target.
    if (ALLOW_SPLITS && g.count >= 2) {
        // Only humans we reach before an enemy group that could eat them.
        std::vector<const Group*> food;
        for (const Group& h : s.groups) {
            if (h.species != Species::Human || h.count <= 0 || h.count >= g.count) continue;
            int myD = dist(g.x, g.y, h.x, h.y) - 1;  // after our first step
            bool lost = false;
            for (const Group& e : s.groups)
                if (e.species == enemyOf(who) && e.count >= h.count &&
                    dist(e.x, e.y, h.x, h.y) <= myD) { lost = true; break; }
            if (!lost) food.push_back(&h);
        }
        std::sort(food.begin(), food.end(), [&](const Group* a, const Group* b) {
            return double(a->count) / std::max(1, dist(g.x, g.y, a->x, a->y)) >
                   double(b->count) / std::max(1, dist(g.x, g.y, b->x, b->y));
        });
        if (food.size() > 3) food.resize(3);

        for (size_t i = 0; i < food.size(); ++i)
            for (size_t j = 0; j < food.size(); ++j) {
                if (i == j) continue;
                const Group *a = food[i], *b = food[j];
                int n1 = a->count, n2 = g.count - n1;  // exactly enough for a, the rest to b
                if (n2 < b->count) continue;
                int x1 = g.x + sgn(a->x - g.x), y1 = g.y + sgn(a->y - g.y);
                int x2 = g.x + sgn(b->x - g.x), y2 = g.y + sgn(b->y - g.y);
                if (x1 == x2 && y1 == y2) continue;
                Option o;
                o.moves.push_back({g.x, g.y, n1, x1, y1});
                o.moves.push_back({g.x, g.y, n2, x2, y2});
                o.score = moveScore(s, who, g, x1, y1, n1) + moveScore(s, who, g, x2, y2, n2)
                          - W_SPLIT;
                opts.push_back(o);
            }
    }

    std::sort(opts.begin(), opts.end(),
              [](const Option& a, const Option& b) { return a.score > b.score; });
    return opts;
}

// A turn is legal if it moves something and no cell is both a source and a target.
bool legal(const Turn& t) {
    if (t.empty()) return false;
    std::set<std::pair<int, int>> sources;
    for (const Move& m : t) sources.insert({m.fromX, m.fromY});
    for (const Move& m : t)
        if (sources.count({m.toX, m.toY})) return false;
    return true;
}

// Same moves in any order give the same key (to remove duplicate turns).
std::vector<std::tuple<int, int, int, int, int>> turnKey(const Turn& t) {
    std::vector<std::tuple<int, int, int, int, int>> k;
    for (const Move& m : t) k.emplace_back(m.fromX, m.fromY, m.count, m.toX, m.toY);
    std::sort(k.begin(), k.end());
    return k;
}

}  // namespace

std::vector<Turn> generateTurns(const State& s, Species who) {
    std::vector<const Group*> mine;
    for (const Group& g : s.groups)
        if (g.species == who && g.count > 0) mine.push_back(&g);
    if (mine.empty()) return {};

    // The more groups, the fewer options each.
    int keep = std::max(2, MAX_OPTIONS_SOLO / int(mine.size()));
    std::vector<std::vector<Option>> opts;
    for (const Group* g : mine) {
        auto o = optionsForGroup(s, *g, who);
        if (int(o.size()) > keep + 1) o.resize(keep + 1);
        opts.push_back(o);
    }

    std::vector<std::pair<double, Turn>> cands;
    auto add = [&](const std::vector<int>& pick) {
        Turn t; double sc = 0;
        for (size_t i = 0; i < pick.size(); ++i) {
            const Option& o = opts[i][pick[i]];
            t.insert(t.end(), o.moves.begin(), o.moves.end());
            sc += o.score;
        }
        if (legal(t)) cands.push_back({sc, t});
    };

    // Every group's best option, then one group changed at a time.
    std::vector<int> best(mine.size(), 0);
    add(best);
    for (size_t i = 0; i < mine.size(); ++i)
        for (size_t k = 1; k < opts[i].size(); ++k) {
            std::vector<int> p = best; p[i] = int(k); add(p);
        }
    // One group moves, the others stay. Always legal, so the list is never empty.
    for (size_t i = 0; i < mine.size(); ++i)
        for (size_t k = 0; k < opts[i].size(); ++k) {
            if (opts[i][k].moves.empty()) continue;
            cands.push_back({opts[i][k].score, opts[i][k].moves});
        }

    std::sort(cands.begin(), cands.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<Turn> out;
    std::set<std::vector<std::tuple<int, int, int, int, int>>> seen;
    for (auto& c : cands) {
        if (!seen.insert(turnKey(c.second)).second) continue;
        out.push_back(c.second);
        if (int(out.size()) >= MAX_TURNS) break;
    }
    return out;
}
