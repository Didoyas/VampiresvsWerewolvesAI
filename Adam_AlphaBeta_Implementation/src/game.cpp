// game.cpp - see game.h

#include "game.h"

#include <cstddef>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>
#include <utility>

// State

// Returns the cell at (x,y), or nullptr if it is empty (linear search over the non-empty cells)
const Cell* State::find(int x, int y) const {
    for (const Cell& c : cells)
        if (c.x == x && c.y == y) return &c;
    return nullptr;
}

// Overwrites (x,y): an all-zero cell is removed from the list, a new cell is appended at the end
void State::set_cell(int x, int y, int humans, int us, int them) {
    for (size_t i = 0; i < cells.size(); ++i) {
        if (cells[i].x == x && cells[i].y == y) {
            if (humans == 0 && us == 0 && them == 0) {
                cells.erase(cells.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                cells[i].humans = humans;
                cells[i].us = us;
                cells[i].them = them;
            }
            return;
        }
    }
    if (humans == 0 && us == 0 && them == 0) return;  // nothing to add
    Cell c;
    c.x = x; c.y = y; c.humans = humans; c.us = us; c.them = them;
    cells.push_back(c);
}

// set_cell() with the counts given from the point of view of 'side'
void State::set_cell_for(Side side, int x, int y, int humans, int mine, int enemy) {
    if (side == Side::Us) set_cell(x, y, humans, mine, enemy);
    else                  set_cell(x, y, humans, enemy, mine);
}

// Total number of our creatures on the board
int State::total_us() const {
    int t = 0;
    for (const Cell& c : cells) t += c.us;
    return t;
}

// Total number of ennemies on the board
int State::total_them() const {
    int t = 0;
    for (const Cell& c : cells) t += c.them;
    return t;
}

// Total number of humans left on the board
int State::total_humans() const {
    int t = 0;
    for (const Cell& c : cells) t += c.humans;
    return t;
}

// Text dump of the board (totals, then one line per cell) for the logs
std::string State::to_string() const {
    std::ostringstream out;
    out << "board " << width << "x" << height
        << " | us=" << total_us() << " them=" << total_them()
        << " humans=" << total_humans() << "\n";
    for (const Cell& c : cells) {
        out << "  (" << c.x << "," << c.y << ")";
        if (c.us)     out << " us=" << c.us;
        if (c.them)   out << " them=" << c.them;
        if (c.humans) out << " humans=" << c.humans;
        out << "\n";
    }
    return out.str();
}

// Helpers

// True if (x,y) is inside the board
bool in_bounds(const State& s, int x, int y) {
    return x >= 0 && y >= 0 && x < s.width && y < s.height;
}

// Chebyshev distance
int chebyshev(int x1, int y1, int x2, int y2) {
    int dx = std::abs(x1 - x2);
    int dy = std::abs(y1 - y2);
    return dx > dy ? dx : dy;
}

// Turn to string for logs
std::string turn_to_string(const Turn& turn) {
    std::ostringstream out;
    for (size_t i = 0; i < turn.size(); ++i) {
        const Move& m = turn[i];
        if (i) out << " ; ";
        out << "(" << m.sx << "," << m.sy << ") -" << m.count
            << "-> (" << m.tx << "," << m.ty << ")";
    }
    if (turn.empty()) out << "<empty turn>";
    return out.str();
}

// Merges the moves with the same source and target into one move, keeping
// the order of first appearance

Turn normalize_turn(const Turn& turn) {
    Turn result;
    for (const Move& m : turn) {
        bool merged = false;
        for (Move& r : result) {
            if (r.sx == m.sx && r.sy == m.sy && r.tx == m.tx && r.ty == m.ty) {
                r.count += m.count;
                merged = true;
                break;
            }
        }
        if (!merged) result.push_back(m);
    }
    return result;
}

// Legality check of 'turn' for 'side' (see game.h). Checks, in order:
//   at least one move, every move carries >= 1 creature
//   at most 255 moves (the count is sent on one byte)
//   source and target inside the board
//   target is one of the 8 neighbours of the source
//   source holds our creatures
//   total sent from a source <= creatures on that source
//   no cell is both a source and a target in this turn

bool validate_turn(const State& s, const Turn& turn, std::string& reason, Side side) {
    if (turn.empty()) {
        reason = "turn has no move (rule 1)";
        return false;
    }
    if (turn.size() > 255) {
        reason = "more than 255 moves (cannot be encoded)";
        return false;
    }

    std::map<std::pair<int, int>, int> sent_from;  // source -> total sent
    std::set<std::pair<int, int>> targets;

    for (const Move& m : turn) {
        std::ostringstream where;
        where << " in move (" << m.sx << "," << m.sy << ") -" << m.count
              << "-> (" << m.tx << "," << m.ty << ")";

        if (m.count < 1) {
            reason = "count < 1 (rule 6)" + where.str();
            return false;
        }
        if (!in_bounds(s, m.sx, m.sy)) {
            reason = "source out of the board" + where.str();
            return false;
        }
        if (!in_bounds(s, m.tx, m.ty)) {
            reason = "target out of the board" + where.str();
            return false;
        }
        if (chebyshev(m.sx, m.sy, m.tx, m.ty) != 1) {
            reason = "target is not adjacent to source (rule 4)" + where.str();
            return false;
        }
        const Cell* src = s.find(m.sx, m.sy);
        if (src == nullptr || count_of(*src, side) <= 0) {
            reason = "source holds none of the player's creatures (rule 2)" + where.str();
            return false;
        }
        sent_from[{m.sx, m.sy}] += m.count;
        targets.insert({m.tx, m.ty});
    }

    for (const auto& entry : sent_from) {
        const Cell* src = s.find(entry.first.first, entry.first.second);
        if (entry.second > count_of(*src, side)) {
            std::ostringstream o;
            o << "sending " << entry.second << " creatures from ("
              << entry.first.first << "," << entry.first.second
              << ") which only holds " << count_of(*src, side) << " (rule 3)";
            reason = o.str();
            return false;
        }
        if (targets.count(entry.first)) {
            std::ostringstream o;
            o << "cell (" << entry.first.first << "," << entry.first.second
              << ") is both a source and a target (rule 5)";
            reason = o.str();
            return false;
        }
    }

    reason.clear();
    return true;
}

// Emergency turn: our biggest group moves, entirely, to a neighbour (an empty
// cell first, then one of our cells, then any cell inside the board)

Turn fallback_turn(const State& s) {
    const Cell* biggest = nullptr;
    for (const Cell& c : s.cells)
        if (c.us > 0 && (biggest == nullptr || c.us > biggest->us)) biggest = &c;
    if (biggest == nullptr) return Turn();  // we have no creature left :(

    // Prefer an empty neighbour, otherwise one of our own cells
    // (merge), otherwise any in-bounds neighbour
    int best_score = -1, best_x = -1, best_y = -1;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            int tx = biggest->x + dx, ty = biggest->y + dy;
            if (!in_bounds(s, tx, ty)) continue;
            const Cell* t = s.find(tx, ty);
            int score = 0;
            if (t == nullptr) score = 2;
            else if (t->us > 0 && t->humans == 0 && t->them == 0) score = 1;
            if (score > best_score) { best_score = score; best_x = tx; best_y = ty; }
        }
    }
    if (best_score < 0) return Turn(); // should never happen, but just in case things go nuts

    Move m;
    m.sx = biggest->x; m.sy = biggest->y; m.count = biggest->us;
    m.tx = best_x; m.ty = best_y;
    return Turn{m};
}
