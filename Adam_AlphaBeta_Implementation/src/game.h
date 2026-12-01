// game.h - Game state, moves, and legality checks
//
// Everything here is expressed from our point of view: "us" and "them"
// The translation vampires/werewolves <-> us/them happens only in main.cpp,
// when server messages are applied to the state
//
// Distances are Chebyshev distances (diagonal moves cost 1).

#pragma once

#include <string>
#include <vector>

// Game limits
// Defaults = values observed on/announced for the server. They can be
// overridden on the command line (--max-plies, --game-time, --turn-time)
constexpr int    DEFAULT_MAX_PLIES = 200;   // TOTAL MOVs of BOTH players
constexpr double DEFAULT_GAME_TIME_S = 300.0; // shared 5-minute game clock in seconds
constexpr double DEFAULT_TURN_TIME_S = 2.0;   // per turn, from UPD reception, in seconds

struct GameLimits {
    int    max_plies   = DEFAULT_MAX_PLIES;
    double game_time_s = DEFAULT_GAME_TIME_S;
    double turn_time_s = DEFAULT_TURN_TIME_S;
};

enum class Side { Us, Them };

// The other side (Us <-> Them)
inline Side opponent(Side s) { return s == Side::Us ? Side::Them : Side::Us; }

// One non-empty cell of the board. In practice a cell holds only one kind
// of creature, but we keep three counters to be able to detect anomalies
struct Cell {
    int x = 0, y = 0;
    int humans = 0;
    int us = 0;
    int them = 0;
};

// Number of creatures of 'side' on cell c
inline int count_of(const Cell& c, Side side) { return side == Side::Us ? c.us : c.them; }

// One elementary move: send 'count' of our creatures from (sx,sy) to the
// adjacent cell (tx,ty), stores the 5-byte tuple of the MOV command
struct Move {
    int sx = 0, sy = 0;
    int count = 0;
    int tx = 0, ty = 0;
};

// A full turn is a list of moves!
using Turn = std::vector<Move>;

// The board (only store non-empty cells)
struct State {
    int width = 0;   // number of columns (m in the SET command)
    int height = 0;  // number of rows (n in the SET command)
    std::vector<Cell> cells;

    // Returns the cell at (x,y), or nullptr if that cell is empty
    const Cell* find(int x, int y) const;

    // Overwrites the content of (x,y). If all counts are zero the cell is
    // removed from the list
    void set_cell(int x, int y, int humans, int us, int them);

    // Same, but with the counts given from the point of view of 'side'
    void set_cell_for(Side side, int x, int y, int humans, int mine, int enemy);

    // Total number of creatures of 'side' on the board
    int total(Side side) const { return side == Side::Us ? total_us() : total_them(); }

    // Total numbers of our creatures, enemy creatures and humans on the board
    int total_us() const;
    int total_them() const;
    int total_humans() const;

    // Logs for debugging
    std::string to_string() const;
};

// True if (x,y) is inside the board
bool in_bounds(const State& s, int x, int y);
// Chebyshev distance between two cells (number of king moves)
int  chebyshev(int x1, int y1, int x2, int y2);

// Merges moves that have the same source AND the same target into a single
// move
Turn normalize_turn(const Turn& turn);

// Legality check. Returns true if 'turn' is legal in 's' for the player
// 'side'; otherwise returns false and writes an explanation
// into 'reason'. Every turn HAS to pass this check before being sent to the
// server
bool validate_turn(const State& s, const Turn& turn, std::string& reason,
                   Side side = Side::Us);

// Emergency move used if a bot produced an illegal turn: moves our entire 
// largest group one step to an adjacent cell (preferrably empty...)
Turn fallback_turn(const State& s);

// Text form of a turn for the logs, e.g. "(2,3) -4-> (3,3)"
std::string turn_to_string(const Turn& turn);
