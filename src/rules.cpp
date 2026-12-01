// rules.cpp
// Board updates from the server, and the simulation of a turn.
//
// When creatures arrive on a cell (rules PDF, pages 3-4):
//   empty or same species  -> merge
//   humans, n >= humans    -> all humans convert (checked on the official server)
//   humans, n <  humans    -> random battle
//   enemies, n >= 1.5x     -> the enemies die
//   enemies, they >= 1.5x  -> our attackers die
//   enemies, otherwise     -> random battle
// Random battle: P = 0.5 if equal, E1/(2 E2) if E1 < E2, else E1/E2 - 0.5.
//
// The search needs one board per move, so a random battle is resolved against
// the attacker, with the expected number of survivors.
#include "twilight.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

int findCell(const State& s, int x, int y) {
    for (size_t i = 0; i < s.groups.size(); ++i)
        if (s.groups[i].x == x && s.groups[i].y == y && s.groups[i].count > 0) return int(i);
    return -1;
}

void removeEmpty(State& s) {
    s.groups.erase(std::remove_if(s.groups.begin(), s.groups.end(),
                                  [](const Group& g) { return g.count <= 0; }),
                   s.groups.end());
}

double winProbability(double attackers, double defenders) {
    if (attackers == defenders) return 0.5;
    if (attackers < defenders)  return attackers / (2 * defenders);
    return attackers / defenders - 0.5;
}

// Resolve `n` creatures of species `who` arriving on cell `d`.
void resolveArrival(Group& d, int n, Species who) {
    if (d.species == who) { d.count += n; return; }

    if (d.species == Species::Human) {
        if (n >= d.count) { d.count += n; d.species = who; return; }
        double p = winProbability(n, d.count);
        if (p > 0.5) { d.count = int(std::lround(p * (n + d.count))); d.species = who; }
        else           d.count = int(std::lround((1 - p) * d.count));
        return;
    }

    // Enemy monsters.
    if (n >= 1.5 * d.count) { d.count = n; d.species = who; return; }
    if (d.count >= 1.5 * n) return;
    // Anything else is a gamble: assume the attacker loses.
    double p = winProbability(n, d.count);
    d.count = int(std::lround((1 - p) * d.count));
}

}  // namespace

void applyMap(State& s, const std::vector<Group>& cells) {
    s.groups.clear();
    for (const Group& g : cells)
        if (g.count > 0 && g.species != Species::None) s.groups.push_back(g);
}

void applyUpdate(State& s, const std::vector<Group>& changedCells) {
    for (const Group& c : changedCells) {
        int i = findCell(s, c.x, c.y);
        if (i >= 0) s.groups[i] = c;  // count 0 = now empty, removed below
        else if (c.count > 0) s.groups.push_back(c);
    }
    removeEmpty(s);
}

State applyTurn(const State& s, const Turn& t, Species who) {
    State out = s;

    // Take the creatures off their cells and add them up per target cell.
    struct Arrival { int x, y, n; };
    std::vector<Arrival> arrivals;
    for (const Move& m : t) {
        int i = findCell(out, m.fromX, m.fromY);
        if (i < 0 || out.groups[i].species != who) continue;
        int n = std::min(m.count, out.groups[i].count);
        if (n <= 0) continue;
        out.groups[i].count -= n;
        auto a = std::find_if(arrivals.begin(), arrivals.end(),
                              [&](const Arrival& r) { return r.x == m.toX && r.y == m.toY; });
        if (a != arrivals.end()) a->n += n;
        else arrivals.push_back({m.toX, m.toY, n});
    }

    // Then resolve each target cell.
    for (const Arrival& a : arrivals) {
        int i = findCell(out, a.x, a.y);
        if (i < 0) out.groups.push_back({a.x, a.y, a.n, who});
        else resolveArrival(out.groups[i], a.n, who);
    }

    removeEmpty(out);
    return out;
}

int totalCount(const State& s, Species who) {
    int n = 0;
    for (const Group& g : s.groups) if (g.species == who) n += g.count;
    return n;
}

bool isTerminal(const State& s) {
    return totalCount(s, Species::Vampire) == 0 || totalCount(s, Species::Werewolf) == 0;
}
