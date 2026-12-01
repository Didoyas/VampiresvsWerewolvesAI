// twilight.h
// Types shared by all the files, and the functions each .cpp provides.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// ---- Board ----

enum class Species : uint8_t { None, Human, Vampire, Werewolf };

inline Species enemyOf(Species s) {
    return s == Species::Vampire ? Species::Werewolf : Species::Vampire;
}

// One non-empty cell. x = column, y = row, (0,0) is the top-left corner.
struct Group {
    int x, y;
    int count;
    Species species;
};

// One move, sent to the server as 5 bytes.
struct Move {
    int fromX, fromY, count, toX, toY;
};
using Turn = std::vector<Move>;

// Only the non-empty cells are stored.
struct State {
    int rows = 0, cols = 0;
    std::vector<Group> groups;
};

// ---- Network (client.cpp) ----

struct Message {
    std::string code;          // SET, HUM, HME, MAP, UPD, END or BYE ("" if the connection closed)
    std::vector<int> header;   // SET: rows, cols / HME: x, y
    std::vector<Group> cells;  // MAP / UPD
};

class Client {
public:
    bool connectTo(const std::string& ip, int port);
    void sendName(const std::string& name);  // NME
    Message receive();                       // blocks until a whole message has arrived
    void sendTurn(const Turn& t);            // MOV
private:
    long long sock_ = -1;  // an int on macOS/Linux, a SOCKET on Windows
};

// ---- Rules (rules.cpp) ----

void applyMap(State& s, const std::vector<Group>& cells);
void applyUpdate(State& s, const std::vector<Group>& changedCells);

// Board after `who` plays `t`. Random battles use expected values.
State applyTurn(const State& s, const Turn& t, Species who);

int  totalCount(const State& s, Species who);
bool isTerminal(const State& s);  // vampires or werewolves are all gone

// ---- Evaluation (eval.cpp) ----

// Weights of the heuristic terms. Chosen by hand; tools/tune.cpp found nothing
// clearly better. Each thread has its own copy so the tuner can run two
// differently weighted bots at once.
struct EvalWeights {
    double material = 10.0;  // per creature
    double ratio    = 20.0;  // (me - them) / (me + them)
    double food     = 4.0;   // per human we reach first, divided by the distance
    double prey     = 3.0;   // per enemy creature we can kill for sure, divided by the distance
    double danger   = 3.0;   // per own creature that can be killed for sure, divided by the distance
    double strike   = 6.0;   // per creature, when a sure kill can happen this turn
    double risk     = 1.0;   // per own creature next to an enemy we can't beat for sure
    double groups   = 1.5;   // per extra group
    double centre   = 0.05;  // per creature, tie-breaker
};
void setEvalWeights(const EvalWeights& w);
EvalWeights getEvalWeights();

// Score of `s` for `me` (positive = good for me).
// ply: depth below the root, so that faster wins score higher.
// toMove: who plays next in `s` (the side to move wins tied races).
double evaluate(const State& s, Species me, int ply, Species toMove);

// ---- Move generation (moves.cpp) ----

// A short list of legal candidate turns for `who`, best first.
std::vector<Turn> generateTurns(const State& s, Species who);

// ---- Search (search.cpp) ----

// Alpha-beta with iterative deepening. Returns before timeLimitSec.
Turn findBestTurn(const State& s, Species me, double timeLimitSec);

// Used by the tuner: a fixed depth (0 = no limit) and no log line.
void setSearchDepthLimit(int maxDepth);
void setSearchQuiet(bool quiet);
