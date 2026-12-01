// rules.cpp - see rules.h

#include "rules.h"

#include <cmath>
#include <sstream>

// True if at least one fight of the turn was a random battle
bool TurnReport::has_random_battle() const {
    for (const Fight& f : fights)
        if (f.kind == FightKind::RandomBattle) return true;
    return false;
}

// Win probability of the attackers in a random battle (formula in rules.h)
double win_probability(int attackers, int defenders) {
    if (attackers == defenders) return 0.5;
    if (attackers < defenders) return attackers / (2.0 * defenders);
    return static_cast<double>(attackers) / defenders - 0.5;
}

// Number of survivors among n creatures that each survive with proba p
static int survivors(int n, double p, RandomMode mode, std::mt19937* rng) {
    if (mode == RandomMode::Sample) {
        // One independent draw per creature = binomial dist
        std::binomial_distribution<int> draw(n, p);
        return draw(*rng);
    }
    return static_cast<int>(std::lround(n * p));  // expected value, rounded
}

// Do the attackers win a random battle with win probability p?
static bool attackers_win(double p, RandomMode mode, std::mt19937* rng) {
    if (mode == RandomMode::Sample) return std::uniform_real_distribution<double>(0.0, 1.0)(*rng) < p;
    return mode == RandomMode::ForceWin;
}

// 'attackers' creatures of 'side' arrive on (x,y)
static void arrive(State& s, int x, int y, int attackers, Side side,
                   RandomMode mode, std::mt19937* rng, TurnReport& report) {
    const Cell* c = s.find(x, y);
    int humans = c ? c->humans : 0;
    int mine   = c ? count_of(*c, side) : 0;
    int enemy  = c ? count_of(*c, opponent(side)) : 0;

    // Empty cell or our own creatures (simple merge)
    if (humans == 0 && enemy == 0) {
        s.set_cell_for(side, x, y, 0, mine + attackers, 0);
        return;
    }

    Fight f;
    f.x = x; f.y = y;
    f.attacker = side;
    f.attackers = attackers;

    if (humans > 0) {
        // Against humans
        f.vs_humans = true;
        f.defenders = humans;
        if (attackers >= humans) {
            f.kind = FightKind::Convert;
            f.attackers_won = true;
            s.set_cell_for(side, x, y, 0, mine + attackers + humans, 0);
        } else {
            f.kind = FightKind::RandomBattle;
            f.p = win_probability(attackers, humans);
            f.attackers_won = attackers_win(f.p, mode, rng);
            if (f.attackers_won) {
                // Each attacker and each human survives with probability P
                int alive = survivors(attackers, f.p, mode, rng);
                alive += survivors(humans, f.p, mode, rng);
                s.set_cell_for(side, x, y, 0, mine + alive, 0);
            } else {
                int humans_left = survivors(humans, 1.0 - f.p, mode, rng);
                s.set_cell_for(side, x, y, humans_left, mine, 0);
            }
        }
    } else {
        // Against foes!
        // "1.5 times or more", compared with integers: 2A >= 3D  <=>  A >= 1.5 D
        f.defenders = enemy;
        if (2 * attackers >= 3 * enemy) {
            f.kind = FightKind::Kill;
            f.attackers_won = true;
            s.set_cell_for(side, x, y, 0, mine + attackers, 0);
        } else if (2 * enemy >= 3 * attackers) {
            f.kind = FightKind::AttackersKilled;
            f.p = 0.0;
            f.attackers_won = false;
            // the cell is unchanged
        } else {
            f.kind = FightKind::RandomBattle;
            f.p = win_probability(attackers, enemy);
            f.attackers_won = attackers_win(f.p, mode, rng);
            if (f.attackers_won) {
                int alive = survivors(attackers, f.p, mode, rng);
                s.set_cell_for(side, x, y, 0, mine + alive, 0);
            } else {
                int enemy_left = survivors(enemy, 1.0 - f.p, mode, rng);
                s.set_cell_for(side, x, y, 0, mine, enemy_left);
            }
        }
    }
    report.fights.push_back(f);
}

// Plays 'turn' for 'side': all departures first, then the arrivals, summed
// per target cell, each resolved by arrive()
TurnReport apply_turn(State& s, const Turn& turn, Side side, RandomMode mode, std::mt19937* rng) {
    TurnReport report;

    // Creature departures
    for (const Move& m : turn) {
        const Cell* src = s.find(m.sx, m.sy);
        int mine = src ? count_of(*src, side) : 0;
        int enemy = src ? count_of(*src, opponent(side)) : 0;
        int humans = src ? src->humans : 0;
        s.set_cell_for(side, m.sx, m.sy, humans, mine - m.count, enemy);
    }

    // Arrivals
    struct Arrival { int x, y, count; };
    std::vector<Arrival> arrivals;
    for (const Move& m : turn) {
        bool found = false;
        for (Arrival& a : arrivals) {
            if (a.x == m.tx && a.y == m.ty) {
                a.count += m.count;
                found = true;
                break;
            }
        }
        if (!found) arrivals.push_back({m.tx, m.ty, m.count});
    }
    for (const Arrival& a : arrivals)
        arrive(s, a.x, a.y, a.count, side, mode, rng, report);
    return report;
}

// Text form of a fight for the logs
std::string fight_to_string(const Fight& f, bool show_outcome) {
    std::ostringstream o;
    o << "(" << f.x << "," << f.y << ") "
      << (f.attacker == Side::Us ? "us" : "them") << " " << f.attackers << " vs "
      << f.defenders << (f.vs_humans ? " humans" : (f.attacker == Side::Us ? " them" : " us"))
      << ": ";
    switch (f.kind) {
        case FightKind::Convert:         o << "conversion"; break;
        case FightKind::Kill:            o << "kill (>= 1.5x)"; break;
        case FightKind::AttackersKilled: o << "attackers killed (defenders >= 1.5x)"; break;
        case FightKind::RandomBattle:
            o << "RANDOM BATTLE P=" << f.p;
            if (show_outcome) o << " -> " << (f.attackers_won ? "won" : "lost");
            else o << " (outcome known at next UPD)";
            break;
    }
    return o.str();
}
