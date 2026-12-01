// movegen.cpp - see movegen.h

#include "movegen.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "rules.h"

namespace {

using XY = std::pair<int, int>;

// One possible action of one group: the moves leaving its cell (empty = the
// whole group stays) and its quick score
struct Action {
    std::vector<Move> moves;
    double score = 0.0;
};

// Sign of v: -1, 0 or 1
int sign(int v) { return (v > 0) - (v < 0); }

// Stable sort for the short lists of the move generator: 
// same order as std::stable_sort, without its memory allocation
template <typename T, typename Before>
void small_stable_sort(std::vector<T>& v, Before before) {
    for (std::size_t i = 1; i < v.size(); ++i) {
        T x = std::move(v[i]);
        std::size_t j = i;
        while (j > 0 && before(x, v[j - 1])) {
            v[j] = std::move(v[j - 1]);
            --j;
        }
        v[j] = std::move(x);
    }
}

// Expected change of material of a random battle (our creatures minus theirs, from the
// attackers point of view). Used only when random battles are allowed.
// Humans: won -> each attacker AND each human survives with probability P / lost -> all attackers die
double random_battle_ev(int attackers, int defenders, bool vs_humans) {
    double p = win_probability(attackers, defenders);
    double c = attackers, d = defenders;
    if (vs_humans) return p * (p * (c + d) - c) + (1 - p) * (-c);
    // vs enemies: won -> enemies lose d, we keep p*c / lost -> we lose c, they lose d*p
    return p * (d + p * c - c) + (1 - p) * (-c + p * d);
}

// Values that depend only on the board, computed once per generate_turns()
// call instead of once per scored part
struct Context {
    std::vector<double> decay;        // decay[d] = distance_decay^d
    std::vector<double> target_decay; // the same for humans and prey (target_decay)
    std::vector<int> contest_dist;    // per cell of s.cells (same index): distance from
                                      // the closest enemy group able to convert its
                                      // humans (a huge value if there is none)
    int our_total = 0;
};

// Builds the Context of one generate_turns() call: decay tables up to the
// largest possible distance, and for each human cell the distance of the
// closest enemy group big enough to convert it
Context make_context(const State& s, Side side, const MoveGenParams& prm) {
    Context ctx;
    const int max_d = std::max(s.width, s.height) + 1;
    ctx.decay.resize(static_cast<std::size_t>(max_d));
    for (int d = 0; d < max_d; ++d) ctx.decay[static_cast<std::size_t>(d)] = std::pow(prm.distance_decay, d);
    ctx.target_decay = ctx.decay;
    if (prm.target_decay > 0.0)
        for (int d = 0; d < max_d; ++d)
            ctx.target_decay[static_cast<std::size_t>(d)] = std::pow(prm.target_decay, d);
    ctx.contest_dist.assign(s.cells.size(), 1 << 30);
    for (std::size_t i = 0; i < s.cells.size(); ++i) {
        const Cell& t = s.cells[i];
        if (t.humans == 0) continue;
        for (const Cell& e : s.cells)
            if (count_of(e, opponent(side)) >= t.humans)
                ctx.contest_dist[i] = std::min(ctx.contest_dist[i], chebyshev(e.x, e.y, t.x, t.y));
    }
    ctx.our_total = s.total(side);
    return ctx;
}

// Quick score of 'count' creatures of 'side' ending the turn on (px,py)
// 'moving' = they arrive there this turn (false = they were already there)
// Sets 'forbidden' if the move must not be generated (suicide, or a random
// battle while random battles are not allowed)
//
//   score = immediate gain (conversion / kill / random battle)
//         + prospect_weight * best target value * decay^distance
//         - danger_weight * count   (if an enemy group >= 1.5x can reach us)
double score_part(const State& s, const Context& ctx, Side side, const MoveGenParams& prm,
                  int src_x, int src_y, int count, int px, int py, bool moving, bool& forbidden) {
    forbidden = false;
    double score = 0.0;
    int size = count;            // our size after the arrival (conversions grow it)
    const Cell* here = s.find(px, py);
    bool enemy_removed_here = false;

    if (moving && here != nullptr) {
        int humans = here->humans;
        int enemy = count_of(*here, opponent(side));
        if (humans > 0) {
            if (count >= humans) {                     // conversion
                score += humans;
                size += humans;
            } else if (prm.allow_random_battles) {
                score += random_battle_ev(count, humans, true);
            } else {
                forbidden = true;
                return 0.0;
            }
        } else if (enemy > 0) {
            if (2 * count >= 3 * enemy) {              // kill
                score += enemy;
                enemy_removed_here = true;
            } else if (2 * enemy >= 3 * count) {       // suicide???!!!
                forbidden = true;
                return 0.0;
            } else if (prm.allow_random_battles) {
                score += random_battle_ev(count, enemy, false);
                enemy_removed_here = true;  // optimistic, the fight decides
            } else {
                forbidden = true;
                return 0.0;
            }
        } else {
            size += count_of(*here, side);  // merging with our own group
        }
    }

    // Danger!! 
    // An enemy group at distance <= 1 that is >= 1.5x our size
    // can move onto us next turn and kill us without loss
    for (const Cell& c : s.cells) {
        int e = count_of(c, opponent(side));
        if (e == 0) continue;
        if (enemy_removed_here && c.x == px && c.y == py) continue;
        if (chebyshev(c.x, c.y, px, py) <= 1 && 2 * e >= 3 * size) {
            score -= prm.danger_weight * size;
            break;
        }
    }

    // Prospect, the best target we are walking towards
    double best = 0.0;
    double best_idle = 0.0;  // waiting position, used only if no real target
    const int our_total = ctx.our_total;
    for (std::size_t i = 0; i < s.cells.size(); ++i) {
        const Cell& t = s.cells[i];
        if (t.x == px && t.y == py) continue;
        int d = chebyshev(px, py, t.x, t.y);
        double decay = ctx.decay[static_cast<std::size_t>(d)];
        double tdecay = ctx.target_decay[static_cast<std::size_t>(d)];
        int enemy = count_of(t, opponent(side));
        double value = 0.0;
        if (t.humans > 0 && t.humans <= size) {
            value = t.humans * tdecay;
            // Contested, an enemy group able to convert it arrives first
            // We have already moved -> the enemy moves next, so it wins the
            // race if its distance <= our remaining distance
            if (ctx.contest_dist[i] <= d &&
                (prm.contest_radius <= 0 || ctx.contest_dist[i] <= prm.contest_radius))
                value *= prm.contested_factor;
        } else if (enemy > 0 && 2 * size >= 3 * enemy) {
            value = 0.5 * enemy * tdecay;              // they may run away
        } else if (enemy > 0 && prm.allow_random_battles && 2 * enemy < 3 * size) {
            value = 0.3 * enemy * tdecay;              // provoke a random battle
        } else if (count_of(t, side) > 0 && !(t.x == src_x && t.y == src_y)) {
            value = prm.merge_weight * std::min(size, count_of(t, side)) * decay;
        } else if (t.humans > our_total) {
            // Humans more numerous than all our creatures: nobody of ours can
            // take them, even after merging. Wait near them, ready if the
            // opponent weakens or we grow
            best_idle = std::max(best_idle, prm.idle_weight * t.humans * decay);
        }
        best = std::max(best, value);
    }
    if (best == 0.0) best = best_idle;  // no real target -> idle positioning
    score += prm.prospect_weight * best;
    return score;
}

// True if two actions of the same group send the same counts to the same
// cells (used to drop duplicate splits)
bool same_moves(const std::vector<Move>& a, const std::vector<Move>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].count != b[i].count || a[i].tx != b[i].tx || a[i].ty != b[i].ty) return false;
    return true;
}

// All candidate actions of the group on cell g, best first, at most per_group
std::vector<Action> group_actions(const State& s, const Context& ctx, Side side,
                                  const MoveGenParams& prm, const Cell& g, bool can_split) {
    const int c = count_of(g, side);
    std::vector<Action> actions;
    bool forbidden = false;

    // the whole group stays
    {
        Action a;
        a.score = score_part(s, ctx, side, prm, g.x, g.y, c, g.x, g.y, false, forbidden);
        actions.push_back(a);
    }

    // the whole group moves one step
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            int nx = g.x + dx, ny = g.y + dy;
            if (!in_bounds(s, nx, ny)) continue;
            double sc = score_part(s, ctx, side, prm, g.x, g.y, c, nx, ny, true, forbidden);
            if (forbidden) continue;
            Action a;
            a.moves.push_back(Move{g.x, g.y, c, nx, ny});
            a.score = sc;
            actions.push_back(a);
        }
    }

    // splits: exactly h creatures towards a human group of size h < c,
    // the rest (c - h) stays or goes to its own best neighbour.
    if (can_split && c >= 2) {
        for (const Cell& t : s.cells) {
            if (t.humans == 0 || t.humans >= c) continue;
            if (t.x == g.x && t.y == g.y) continue;
            int h = t.humans;
            int n1x = g.x + sign(t.x - g.x), n1y = g.y + sign(t.y - g.y);
            double s1 = score_part(s, ctx, side, prm, g.x, g.y, h, n1x, n1y, true, forbidden);
            if (forbidden) continue;

            int rest = c - h;
            // Best place for the rest: stay, or any other neighbour
            double best_rest = score_part(s, ctx, side, prm, g.x, g.y, rest, g.x, g.y, false, forbidden);
            int rx = g.x, ry = g.y;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    int nx = g.x + dx, ny = g.y + dy;
                    if (!in_bounds(s, nx, ny) || (nx == n1x && ny == n1y)) continue;
                    double sc = score_part(s, ctx, side, prm, g.x, g.y, rest, nx, ny, true, forbidden);
                    if (!forbidden && sc > best_rest) { best_rest = sc; rx = nx; ry = ny; }
                }
            }
            Action a;
            a.moves.push_back(Move{g.x, g.y, h, n1x, n1y});
            if (rx != g.x || ry != g.y) a.moves.push_back(Move{g.x, g.y, rest, rx, ry});
            a.score = s1 + best_rest - prm.split_cost;
            bool duplicate = false;
            for (const Action& other : actions)
                if (same_moves(other.moves, a.moves)) { duplicate = true; break; }
            if (!duplicate) actions.push_back(a);
        }
    }

    small_stable_sort(actions, [](const Action& a, const Action& b) { return a.score > b.score; });
    if (static_cast<int>(actions.size()) > prm.per_group) {
        // "stay" adds no move
        Action stay;
        bool stay_cut = false;
        for (std::size_t i = static_cast<std::size_t>(prm.per_group); i < actions.size(); ++i)
            if (actions[i].moves.empty()) { stay = actions[i]; stay_cut = true; break; }
        actions.resize(static_cast<std::size_t>(prm.per_group));
        if (prm.keep_stay && stay_cut) actions.push_back(stay);
    }
    return actions;
}

// A turn under construction during the beam search
struct Partial {
    Turn turn;
    double score = 0.0;
    std::vector<XY> sources, targets;
};

// True if the cell 'xy' is in 'v'
bool contains(const std::vector<XY>& v, XY xy) {
    return std::find(v.begin(), v.end(), xy) != v.end();
}

// Last resort when the beam produced no non-empty turn:
// the best single whole-group move, even a bad one (since we have to...)
std::vector<Candidate> forced_move(const State& s, const Context& ctx, Side side,
                                   const MoveGenParams& prm) {
    Candidate best;
    double best_score = -1e18;
    bool forbidden = false;
    for (const Cell& g : s.cells) {
        int c = count_of(g, side);
        if (c == 0) continue;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                int nx = g.x + dx, ny = g.y + dy;
                if (!in_bounds(s, nx, ny)) continue;
                double sc = score_part(s, ctx, side, prm, g.x, g.y, c, nx, ny, true, forbidden);
                if (forbidden) sc -= 1e9;  // only if nothing else exists
                if (sc > best_score) {
                    best_score = sc;
                    best.turn = Turn{Move{g.x, g.y, c, nx, ny}};
                    best.score = sc;
                }
            }
    }
    if (best.turn.empty()) return {};
    return {best};
}

// generate_turns() with the long-range settings
std::vector<Candidate> generate_with(const State& s, Side side, const MoveGenParams& prm) {
    // Our groups, biggest first (the bigger the more important)
    std::vector<const Cell*> groups;
    for (const Cell& c : s.cells)
        if (count_of(c, side) > 0) groups.push_back(&c);
    if (groups.empty()) return {};
    small_stable_sort(groups, [side](const Cell* a, const Cell* b) {
        return count_of(*a, side) > count_of(*b, side);
    });
    bool can_split = static_cast<int>(groups.size()) < prm.max_groups;
    const Context ctx = make_context(s, side, prm);

    // Beam search over the groups. We keep 2x width partial turns so that
    // enough remain after removing the empty turn ("everybody stays")
    const std::size_t beam_size = static_cast<std::size_t>(std::max(1, 2 * prm.width));
    std::vector<Partial> beam(1);
    for (const Cell* g : groups) {
        std::vector<Action> actions = group_actions(s, ctx, side, prm, *g, can_split);
        XY source{g->x, g->y};
        std::vector<Partial> next;
        for (const Partial& p : beam) {
            for (const Action& a : actions) {
                // No cell both source and target
                bool conflict = false;
                if (!a.moves.empty() && contains(p.targets, source)) conflict = true;
                for (const Move& m : a.moves)
                    if (contains(p.sources, {m.tx, m.ty})) conflict = true;
                if (conflict) continue;
                Partial q = p;
                q.score += a.score;
                for (const Move& m : a.moves) {
                    q.turn.push_back(m);
                    if (!contains(q.targets, {m.tx, m.ty})) q.targets.push_back({m.tx, m.ty});
                }
                if (!a.moves.empty()) q.sources.push_back(source);
                next.push_back(std::move(q));
            }
        }
        small_stable_sort(next, [](const Partial& a, const Partial& b) { return a.score > b.score; });
        if (next.size() > beam_size) next.resize(beam_size);
        beam = std::move(next);
    }

    std::vector<Candidate> result;
    std::string reason;
    for (const Partial& p : beam) {
        if (p.turn.empty()) continue;  // at least one move
        Turn t = normalize_turn(p.turn);
        if (!validate_turn(s, t, reason, side)) continue;  // should never happen!!!!
        result.push_back(Candidate{t, p.score});
        if (static_cast<int>(result.size()) >= prm.width) break;
    }
    if (result.empty()) return forced_move(s, ctx, side, prm);
    return result;
}

}

// Candidate turns for 'side' (see movegen.h); on boards smaller than
// long_range_board, the long-range settings are switched off
std::vector<Candidate> generate_turns(const State& s, Side side, const MoveGenParams& prm) {
    // Long-range mode?
    if (prm.long_range_board <= 0 || std::max(s.width, s.height) >= prm.long_range_board)
        return generate_with(s, side, prm);
    MoveGenParams near = prm;
    near.keep_stay = false;
    near.target_decay = 0.0;
    near.contest_radius = 0;
    return generate_with(s, side, near);
}

// Endgame policy for random battles (see movegen.h)
bool random_battles_allowed(const State& s, Side side, int moves_left, int endgame_moves) {
    return s.total_humans() == 0 && s.total(side) < s.total(opponent(side)) &&
           moves_left <= endgame_moves;
}
