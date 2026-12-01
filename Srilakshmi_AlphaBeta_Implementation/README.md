# Vampires vs Werewolves: alpha-beta agent (C++)

An alpha-beta bot for Vampires vs Werewolves, written in C++17 with only the
standard library and the system's sockets.

- `src/`: the bot (network, rules, evaluation, move generation, search)
- `tests/`: three test programs
- `tools/tune.cpp`: self-play tuning of the evaluation weights

All commands below are run from this folder (`Srilakshmi_AlphaBeta_Implementation/`).

---

## 1. Build

You need a C++17 compiler and CMake 3.15 or newer.

**macOS / Linux**

```bash
cmake -B build
cmake --build build
```

**Windows** (in *Developer PowerShell for Visual Studio*, with the *Desktop
development with C++* workload installed):

```powershell
cmake -B build
cmake --build build --config Release
```

This gives `build/twilight` (or `build\Release\twilight.exe`). The build is
optimised by default, which matters because the search depth depends on speed.
On Windows the runtime is linked statically, so the `.exe` runs on a machine
with nothing installed.

Without CMake, one command is enough for the bot itself:

```bash
clang++ -std=c++17 -O2 -Iinclude src/*.cpp -o twilight      # macOS (g++ on Linux)
```

```powershell
g++ -std=c++17 -O2 -Iinclude src/main.cpp src/client.cpp src/rules.cpp src/eval.cpp src/moves.cpp src/search.cpp -o twilight.exe -lws2_32 -static   # Windows, MinGW
```

---

## 2. Test

```bash
ctest --test-dir build --output-on-failure            # add -C Release on Windows
```

| Test | Checks | Ends with |
|---|---|---|
| `rules` | every arrival case of the rules (conversions, the 1.5× rule both ways, random battles, splits, merges), MAP and UPD updates, basic properties of the evaluation | `ALL RULES TESTS PASSED` |
| `search` | bot-vs-bot games on `thetrap`, `testmap2`, a 50×50, a 255×255 with counts up to 255 and a crowded 10×10 board: every move legal and on time | `ALL TESTS PASSED` |
| `protocol` | a fake server starts the real program like the launcher does and plays two full games (`END` in between, then `BYE`) over a socket. macOS / Linux only | `ALL PROTOCOL TESTS PASSED` |

`search` plays real timed games, so it takes a few minutes.

---

## 3. Play

The IP and the port are always the last two arguments:

```bash
./build/twilight 192.168.1.20 5555                 # macOS / Linux
.\build\Release\twilight.exe 192.168.1.20 5555     # Windows
```

The bot sends its name (`AlphaBeta`), plays every game until `BYE`, and prints
one line per move:

```text
[main] new game, we are vampires
[search] depth 12, 853248 nodes, score 10, 1.19873 s
```

For a local game, start a server first, then two bots on its address. On
macOS or Linux, the open-source Go server
[Succo/twilight](https://github.com/Succo/twilight) works; note that it makes
an attack on humans with exactly as many creatures a coin flip, while the
official server always converts them.

---

## 4. How the AI works

Each turn: `client.cpp` reads the server, `rules.cpp` updates the board,
`search.cpp` picks a turn among the candidates from `moves.cpp` (scoring
positions with `eval.cpp`), and `client.cpp` sends it.

### 4.1 Board

`include/twilight.h`: a `State` is the grid size plus a list of `Group`s, one
per non-empty cell (position, species, count). Empty cells are not stored, so
a 255×255 board costs no more than a small one.

`rules.cpp`: `applyMap()` and `applyUpdate()` follow the server; `applyTurn()`
simulates a turn so the search can look ahead. Humans convert when attacked by
at least as many creatures (checked on the official server), enemies die
against 1.5× their number. The search needs one board per move, so a random
battle is resolved against the attacker with the expected survivors: the bot
never plans on luck.

### 4.2 Search

`search.cpp`, `Searcher::negamax()` and `searchBestTurn()`:

- **alpha-beta** in negamax form, the opponent's replies included;
- **iterative deepening**: depth 1, 2, 3, …; the move of the last finished
  depth is played;
- **time limit**: 1.2 s per move (the limit is 2 s); no new depth after half
  the time; the clock is checked every 16 positions;
- **transposition table**: `hashState()` gives the same hash whatever the order
  of the groups;
- **move ordering**: the previous best move first;
- **fallback**: if the search returns nothing, `fallbackTurn()` sends a legal
  one-step move.

Depth reached: 12–16 on `thetrap`, 6–8 on a 50×50 board with 40 human groups
(measured with a 1.7 s limit).

### 4.3 Branching factor

`moves.cpp`, `generateTurns()` and `optionsForGroup()`. With splits, the number
of turns explodes, so each group only gets:

- stay;
- move the whole group one step (8 directions);
- split into two parts, each sent towards a human group it can convert and
  reach before the enemy; the first part is exactly the size of its target.

Each option gets a quick score (`moveScore()`: eating and sure kills are good;
random battles, sure losses, ending next to a stronger enemy and splitting
cost points). The options are combined into at most **20 legal turns**, best
first, which also makes alpha-beta prune more.

### 4.4 Heuristic

`eval.cpp`, `evaluate()`, weights in `EvalWeights` (`twilight.h`):

| Term | Meaning | Weight |
|---|---|---|
| Win / loss | ±1,000,000, sooner wins score higher | |
| Material | our creatures − theirs | 10 |
| Ratio | 8 vs 4 is safer than 108 vs 104 | 20 |
| Food race | humans we can convert and reach first; the side to move wins ties | 4 |
| Prey | enemy groups we can kill for sure, closer = better | 3 |
| Danger | enemy groups that can kill us, worse if they move next | 3 |
| Strike | a sure kill possible this turn | 6 |
| Risk | standing next to an enemy we can't beat for sure | 1 |
| Groups | per extra group (small groups get eaten) | 1.5 |
| Centre | tie-breaker | 0.05 |

With no humans left, the fight terms count double.

---

## 5. What we tested

**Weight tuning** (`tools/tune.cpp`): change one weight (× or ÷ 2.5), play the
changed bot against the current one on 50 random point-symmetric maps, twice
per map with the sides swapped, keep the change only if it scores ≥ 0.56.

```bash
./build/twilight_tune 3 50 6 2                          # rounds, maps, depth, threads
./build/twilight_tune try 100 6 2 danger=1.2 groups=3   # one candidate
```

Last run, about 2,000 games: no change won clearly, so the hand-picked weights
stayed. Lowering the food weight clearly hurt (10 wins, 22 losses). The two
changes that looked promising, less danger and fewer groups, did not hold up
together on 100 new maps (29–33).

**What did not work at first:**

- *Equal attacks on humans.* The Go server makes them a coin flip, so the bot
  first required strictly more creatures. The official server converts every
  time, so we went back to "at least as many".
- *Splitting for nothing.* Early versions split without gain. Fixed with a
  split cost and by only splitting towards humans we reach first.
- *Late answers.* On a crowded 10×10 board one move took 1.73 s for a 1.7 s
  limit. The clock is now checked every 16 positions.

---

## 6. Results

Slowest move in the tests (1.7 s limit):

| Board | Size | Slowest move |
|---|---|---|
| thetrap | 10×5 | 1.2 s |
| random, 40 houses | 50×50 | 1.6 s |
| counts up to 255 | 255×255 | 1.1 s |
| crowded, 90 houses | 10×10 | 1.6 s |

With the 1.2 s limit used in games, the slowest answer over a socket was
0.93 s. No illegal move in any test game.

---

## 7. Files

| File | Content |
|---|---|
| `include/twilight.h` | shared types, weights, function signatures |
| `src/main.cpp` | game loop, time limit, arguments |
| `src/client.cpp` | TCP and the protocol (`connectTo`, `receive`, `sendName`, `sendTurn`) |
| `src/rules.cpp` | board updates, turn simulation, battles (`applyTurn`, `resolveArrival`, `winProbability`) |
| `src/eval.cpp` | heuristic (`evaluate`) |
| `src/moves.cpp` | candidate turns, legality (`generateTurns`, `optionsForGroup`, `legal`) |
| `src/search.cpp` | alpha-beta, iterative deepening, transposition table, fallback |
| `tests/` | `test_rules.cpp`, `test_search.cpp`, `test_protocol.cpp` |
| `tools/tune.cpp` | self-play weight tuning |

---

## 8. Course rules

| Rule | Where |
|---|---|
| At least one move, own groups only, enough creatures, one step, on the board | `generateTurns()`, `optionsForGroup()` |
| No cell both source and target | `legal()` in `moves.cpp` |
| Conversions, 1.5× kills, random battle probabilities | `resolveArrival()`, `winProbability()` in `rules.cpp` |
| One byte per number in the protocol | `client.cpp` |
| 2 s per turn | 1.2 s search limit |
| A new game after `END` | `main.cpp` |
| IP and port are the last two arguments | `main.cpp` |
| Not a reflex agent | alpha-beta searches the opponent's replies |
| No AI, tree or graph library | only the standard library and sockets |
