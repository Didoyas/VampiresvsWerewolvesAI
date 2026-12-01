// search.cpp - see search.h

#include "search.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

// Chance node: probability used for a turn that contains random battles
// It is the average P of its battles: exact for one battle (the usual case),
// an approximation for several (requires at least one random battle)
static double battle_probability(const TurnReport& report) {
    double sum_p = 0.0;
    int n = 0;
    for (const Fight& f : report.fights)
        if (f.kind == FightKind::RandomBattle) { sum_p += f.p; ++n; }
    return sum_p / n;
}

// Greedy bot (depth 1)

// Value of a turn after one ply, a chance node if it has random battles (see search.h)
double value_after_turn(const State& s, const Turn& turn, Side side, int plies_left,
                        const SearchParams& p) {
    State win = s;
    TurnReport report = apply_turn(win, turn, side, RandomMode::ForceWin, nullptr);
    double v_win = evaluate(win, opponent(side), plies_left - 1, p.eval);
    if (!report.has_random_battle()) return v_win;

    // Chance node (2 outcomes)
    double prob = battle_probability(report);
    State lose = s;
    apply_turn(lose, turn, side, RandomMode::ForceLose, nullptr);
    double v_lose = evaluate(lose, opponent(side), plies_left - 1, p.eval);
    return prob * v_win + (1.0 - prob) * v_lose;
}

// Greedy bot: the candidate with the best value_after_turn()
SearchResult choose_greedy(const State& s, int plies_left, const SearchParams& p) {
    MoveGenParams mg = p.movegen;
    mg.allow_random_battles = random_battles_allowed(s, Side::Us, own_moves_left(plies_left));
    std::vector<Candidate> cands = generate_turns(s, Side::Us, mg);

    SearchResult best;
    best.candidates = static_cast<int>(cands.size());
    bool first = true;
    for (const Candidate& c : cands) {
        double v = value_after_turn(s, c.turn, Side::Us, plies_left, p);
        if (first || v > best.value) {  // ties, keep the move generators order
            best.turn = c.turn;
            best.value = v;
            first = false;
        }
    }
    return best;
}

// Alpha-beta search
namespace {

using Clock = std::chrono::steady_clock;
constexpr double INF = std::numeric_limits<double>::infinity();

// Transposition table (cache of the positions searched during one decision, kept across iterations)
// splitmix64 (turns a number into a well-mixed 64-bit value)
// recipe from https://prng.di.unimi.it/splitmix64.c
std::uint64_t mix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

// Two independent 64-bit hashes of (board, side to move). Both depend on the order of State::cells
// (that order changes the move generator's tie-breaks: an order-independent hash
// changed 1 of 333 tested decisions)
// 'check' guards against two positions sharing the same key
void position_hash(const State& s, Side to_move, std::uint64_t& key, std::uint64_t& check) {
    key = (to_move == Side::Us) ? 0x1234567ULL : 0x7654321ULL;
    check = (to_move == Side::Us) ? 1 : 2;
    for (const Cell& c : s.cells) {
        const std::uint64_t v = (static_cast<std::uint64_t>(c.x & 0xFF) << 56) |
                                (static_cast<std::uint64_t>(c.y & 0xFF) << 48) |
                                (static_cast<std::uint64_t>(c.humans & 0xFFFF) << 32) |
                                (static_cast<std::uint64_t>(c.us & 0xFFFF) << 16) |
                                static_cast<std::uint64_t>(c.them & 0xFFFF);
        key = mix64(key ^ v);
        check = mix64(check ^ v ^ 0x5555555555555555ULL);
    }
}

// What a nodes search established, for alpha-betas window [alpha, beta]:
// EXACT = the true value
// LOWER = the true value is >= value (a cutoff happened)
// UPPER = the true value is <= value (nothing beat alpha)
enum class Bound : std::uint8_t { Exact, Lower, Upper };

struct TTEntry {
    std::uint64_t key = 0, check = 0;
    double value = 0.0;
    int depth = -1;       // plies searched below this position
    int plies_left = -1;  // MOVs left in the game at this position
    int best = -1;        // index of the best child in generate_turns order
    Bound bound = Bound::Exact;
};

// Fixed-size table, one entry per slot (a new entry replaces the old one)
class TranspositionTable {
public:
    // 2^bits empty entries; mask_ keeps the low bits of a key (the slot index)
    explicit TranspositionTable(int bits)
        : entries_(std::size_t{1} << bits), mask_((std::size_t{1} << bits) - 1) {}

    // The entry of this position, or nullptr if its slot holds another one
    const TTEntry* find(std::uint64_t key, std::uint64_t check) const {
        const TTEntry& e = entries_[key & mask_];
        return (e.depth >= 0 && e.key == key && e.check == check) ? &e : nullptr;
    }

    // Writes 'e' in its slot, replacing what was there
    void store(const TTEntry& e) { entries_[e.key & mask_] = e; }

private:
    std::vector<TTEntry> entries_;
    std::size_t mask_;
};

// 2^18 entries (about 12 MB), more than enough
constexpr int TT_BITS = 18;

// One search (one iteration of iterative deepening)
class AlphaBeta {
public:
    // 'tt' (optional): the transposition table shared by the iterations
    AlphaBeta(const SearchParams& p, bool use_deadline, Clock::time_point deadline,
              TranspositionTable* tt = nullptr)
        : p_(p), use_deadline_(use_deadline), deadline_(deadline), tt_(tt) {}

    // Searches the root (we are to move) to 'depth' plies, trying 'root' in order
    // Returns the index of the best candidate in 'root' and its value in 'value'
    // If the time runs out, aborted() becomes true and the result must be ignored
    int search_root(const State& s, const std::vector<Candidate>& root, int depth,
                    int plies_left, double& value) {
        if (traced(0)) *p_.trace << "=== depth " << depth << " (" << root.size() << " candidates)\n";
        int best_index = -1;
        double alpha = -INF;
        for (std::size_t i = 0; i < root.size(); ++i) {
            if (traced(0)) line(0) << "US #" << i + 1 << " " << turn_to_string(root[i].turn) << "\n";
            double v = after_turn(s, root[i].turn, Side::Us, depth, plies_left, alpha, INF, 0);
            if (aborted_) return -1;
            if (traced(0)) line(0) << "= " << v << (best_index < 0 || v > alpha ? "  (new best)" : "") << "\n";
            if (best_index < 0 || v > alpha) {  // ties, keep the earlier one
                best_index = static_cast<int>(i);
                alpha = v;
            }
        }
        value = alpha;
        return best_index;
    }

    // True if the deadline passed during this search; number of nodes visited
    bool aborted() const { return aborted_; }
    long nodes() const { return nodes_; }

private:
    const SearchParams& p_;
    bool use_deadline_;
    Clock::time_point deadline_;
    TranspositionTable* tt_;
    long nodes_ = 0;
    bool aborted_ = false;

    // Optional trace of the tree
    // 'ply' = number of turns played since the root (root = 0)
    bool traced(int ply) const { return p_.trace != nullptr && ply < p_.trace_depth; }
    // Starts a trace line, indented by 'ply'
    std::ostream& line(int ply) const {
        return *p_.trace << std::string(static_cast<std::size_t>(2 * ply), ' ');
    }

    // Counts the node (checks the clock every 16 nodes)
    bool out_of_time() {
        ++nodes_;
        if (use_deadline_ && (nodes_ & 15) == 0 && Clock::now() > deadline_) aborted_ = true;
        return aborted_;
    }

    // Leaf value (finished games are worth +/- WIN_SCORE, adding the depth
    // still to search makes a win sooner worth more, and a loss later worth more
    double leaf(const State& s, Side to_move, int depth, int plies_left, int ply) const {
        EvalBreakdown details;
        double v = evaluate(s, to_move, plies_left, p_.eval, traced(ply) ? &details : nullptr);
        if (v >= WIN_SCORE / 2) v += depth;
        else if (v <= -WIN_SCORE / 2) v -= depth;
        if (traced(ply)) line(ply) << "leaf: " << details.to_string() << "\n";
        return v;
    }

    // gain_bonus, material gained by a turn (for us, negative if the
    // opponent gains) x depth still to search x gain_bonus
    // The same gain is worth more when it happens earlier on the path, so "take it now" beats
    // "take it next turn" (procrastinates without it, don't be lazy!!!)
    double earlier_gain_bonus(const State& before, const State& after, int depth) const {
        if (p_.gain_bonus == 0.0) return 0.0;
        int gain = (after.total_us() - after.total_them()) - (before.total_us() - before.total_them());
        return p_.gain_bonus * depth * gain;
    }

    // Value of 'side' playing 'turn' on 's' (at 'ply'), then 'depth - 1' more plies
    // Random battles: chance node (see value_after_turn), each
    // outcome searched with a full window so that both values are exact
    // With gain_bonus, the bonus is added to the child's value, so the child
    // is searched with the window shifted by the same amount
    double after_turn(const State& s, const Turn& turn, Side side, int depth, int plies_left,
                      double alpha, double beta, int ply) {
        State win = s;
        TurnReport report = apply_turn(win, turn, side, RandomMode::ForceWin, nullptr);
        if (!report.has_random_battle()) {
            double bonus = earlier_gain_bonus(s, win, depth);
            return bonus + node(win, opponent(side), depth - 1, plies_left - 1, alpha - bonus,
                                beta - bonus, ply + 1);
        }

        double prob = battle_probability(report);
        State lose = s;
        apply_turn(lose, turn, side, RandomMode::ForceLose, nullptr);
        if (traced(ply + 1)) line(ply + 1) << "chance node: won with P=" << prob << "\n";
        double v_win = earlier_gain_bonus(s, win, depth) +
                       node(win, opponent(side), depth - 1, plies_left - 1, -INF, INF, ply + 1);
        if (traced(ply + 1)) line(ply + 1) << "chance node: lost with P=" << 1.0 - prob << "\n";
        double v_lose = earlier_gain_bonus(s, lose, depth) +
                        node(lose, opponent(side), depth - 1, plies_left - 1, -INF, INF, ply + 1);
        return prob * v_win + (1.0 - prob) * v_lose;
    }

    // Classic alpha-beta: the value is exact if it lies strictly between
    // alpha and beta, otherwise it is only a bound (we prune)
    double node(const State& s, Side to_move, int depth, int plies_left, double alpha,
                double beta, int ply) {
        if (out_of_time()) return 0.0;  // ignored, the iteration is discarded
        bool game_over = s.total_us() == 0 || s.total_them() == 0 || plies_left <= 0;
        if (depth == 0 || game_over) return leaf(s, to_move, depth, plies_left, ply);

        // Transpo table
        std::uint64_t key = 0, check = 0;
        int tt_best = -1;
        if (tt_ != nullptr) {
            position_hash(s, to_move, key, check);
            if (const TTEntry* e = tt_->find(key, check)) {
                if (e->depth == depth && e->plies_left == plies_left) {
                    if (e->bound == Bound::Exact) return e->value;
                    if (e->bound == Bound::Lower && e->value >= beta) return e->value;
                    if (e->bound == Bound::Upper && e->value <= alpha) return e->value;
                }
                tt_best = e->best;  // try its best reply first (any depth)
            }
        }
        const double alpha0 = alpha, beta0 = beta;

        MoveGenParams mg = p_.movegen;
        mg.width = p_.inner_width;
        mg.allow_random_battles = random_battles_allowed(s, to_move, own_moves_left(plies_left));
        std::vector<Candidate> children = generate_turns(s, to_move, mg);
        if (children.empty()) return leaf(s, to_move, depth, plies_left, ply);  // cannot happen!!

        // Search order: generate_turns order, with the table's best reply first
        std::vector<int> order(children.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
        if (tt_best > 0 && tt_best < static_cast<int>(order.size()))
            std::rotate(order.begin(), order.begin() + tt_best, order.begin() + tt_best + 1);

        const bool maximize = (to_move == Side::Us);
        double best = maximize ? -INF : INF;
        int best_child = order[0];
        for (std::size_t k = 0; k < order.size(); ++k) {
            const Candidate& child = children[static_cast<std::size_t>(order[k])];
            if (traced(ply))
                line(ply) << (maximize ? "US #" : "THEM #") << k + 1 << " "
                          << turn_to_string(child.turn) << "   window [" << alpha << ", "
                          << beta << "]\n";
            double v = after_turn(s, child.turn, to_move, depth, plies_left, alpha, beta, ply);
            if (aborted_) return 0.0;
            if (traced(ply)) line(ply) << "= " << v << "\n";
            if (maximize ? v > best : v < best) best_child = order[k];
            if (maximize) {
                best = std::max(best, v);
                alpha = std::max(alpha, best);
            } else {
                best = std::min(best, v);
                beta = std::min(beta, best);
            }
            if (alpha >= beta) {  // the player who moves before will avoid this position
                if (traced(ply) && k + 1 < order.size())
                    line(ply) << "cutoff: " << order.size() - k - 1 << " candidate(s) skipped\n";
                break;
            }
        }
        if (tt_ != nullptr) {
            TTEntry e;
            e.key = key;
            e.check = check;
            e.value = best;
            e.depth = depth;
            e.plies_left = plies_left;
            e.best = best_child;
            e.bound = best <= alpha0 ? Bound::Upper : (best >= beta0 ? Bound::Lower : Bound::Exact);
            tt_->store(e);
        }
        return best;
    }
};

// Candidate turns at the root: 'width' of them (inner nodes use
// inner_width), with the endgame random-battle policy applied for us
std::vector<Candidate> root_candidates(const State& s, int plies_left, const SearchParams& p) {
    MoveGenParams mg = p.movegen;
    mg.allow_random_battles = random_battles_allowed(s, Side::Us, own_moves_left(plies_left));
    return generate_turns(s, Side::Us, mg);
}

}

// Alpha-beta bot: iterative deepening within the time budget (see search.h)
SearchResult choose_alphabeta(const State& s, int plies_left, const SearchParams& p) {
    const Clock::time_point start = Clock::now();
    const Clock::time_point deadline =
        start + std::chrono::microseconds(static_cast<long>(p.think_time_s * 1e6));

    SearchResult result;
    std::vector<Candidate> root = root_candidates(s, plies_left, p);
    result.candidates = static_cast<int>(root.size());
    if (root.empty()) return result;
    result.turn = root[0].turn;
    std::unique_ptr<TranspositionTable> tt;
    if (p.use_tt) tt = std::make_unique<TranspositionTable>(TT_BITS);

    // Iterative deepening
    // Depth 1 is always completed (no deadline) so that we always have a searched move
    for (int depth = 1; depth <= p.max_depth && depth <= plies_left; ++depth) {
        AlphaBeta search(p, depth > 1, deadline, tt.get());
        double value = 0.0;
        int best = search.search_root(s, root, depth, plies_left, value);
        result.nodes += search.nodes();
        if (search.aborted() || best < 0) break;

        result.turn = root[static_cast<std::size_t>(best)].turn;
        result.value = value;
        result.depth = depth;
        // Move ordering, always try best move next
        std::rotate(root.begin(), root.begin() + best, root.begin() + best + 1);

        if (value >= WIN_SCORE / 2) break;  // forced win found, no need to look further
        
        // Break if we are already over 40% of the time budget, to avoid running out of time in the next iteration
        double used = std::chrono::duration<double>(Clock::now() - start).count();
        if (used > 0.4 * p.think_time_s) break;
    }
    return result;
}

// Fixed-depth alpha-beta value without time limit, for the tests (see search.h)
double alphabeta_value(const State& s, int depth, int plies_left, const SearchParams& p) {
    std::vector<Candidate> root = root_candidates(s, plies_left, p);
    if (root.empty()) return evaluate(s, Side::Us, plies_left, p.eval);
    std::unique_ptr<TranspositionTable> tt;
    if (p.use_tt) tt = std::make_unique<TranspositionTable>(TT_BITS);
    AlphaBeta search(p, false, Clock::now(), tt.get());
    double value = 0.0;
    search.search_root(s, root, depth, plies_left, value);
    return value;
}
