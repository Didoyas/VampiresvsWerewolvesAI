# Nighthunters - Vampires vs Werewolves AI (Windows setup)

A C++17 AI for the Vampires vs Werewolves game. It connects to the game server over TCP
and plays with an alpha-beta search (1 second per move by default).
It uses only the C++ standard library: no external library to install.

---

## 1. Requirements

- Windows 10 or 11, 64-bit.
- A C++ compiler: **MinGW-w64 g++, version 9 or newer**. Two easy options, both free and
  installer-free:
  - **WinLibs** — https://winlibs.com: download "UCRT runtime, Win64, zip archive",
    unzip it to `C:\mingw64`, then add `C:\mingw64\bin` to the `PATH`
    (Start → "Edit the system environment variables" → Environment Variables →
    `Path` → New).
  - **w64devkit** — https://github.com/skeeto/w64devkit/releases: unzip it, run
    `w64devkit.exe`; it opens a terminal where `g++` is already available.

Check the compiler in a **new** terminal (cmd, PowerShell or w64devkit):

```
g++ --version
```

> You only need the compiler to **build** the AI. The resulting `vvw.exe` is linked
> statically: it runs on any 64-bit Windows machine without a compiler or DLLs.

---

## 2. Folder layout

```
project/
├── README.md        this file: installation, build, run, troubleshooting
├── build.bat                builds the AI, the unit tests and the tools (Windows)
│
├── src/                     the AI (only this folder is needed to build vvw.exe)
│   ├── main.cpp             entry point: command line, game loop, logs, checks every turn before sending it
│   ├── game.h / .cpp        board state (from our point of view: us / them / humans), moves, legality check, emergency move
│   ├── rules.h / .cpp       the game rules from the project PDF: movements, conversions, kills, random battles
│   ├── movegen.h / .cpp     move generator: a short list of good legal candidate turns (splits included)
│   ├── eval.h / .cpp        evaluation: how good a board is for us, in creatures
│   ├── search.h / .cpp      alpha-beta search with iterative deepening, chance nodes and a transposition table
│   ├── network.h / .cpp     TCP connection and the server's binary protocol (Windows and Linux)
│   └── bots.h / .cpp        a random legal player, for testing
│
├── tests/                   unit tests (one program per part of the AI, no test framework)
│   ├── check.h              the CHECK macro and the "N/M checks passed" summary
│   ├── test_game.cpp        board state, legality check, emergency move
│   ├── test_rules.cpp       rules engine: fights, random battles, long random games
│   ├── test_movegen.cpp     move generator: candidates are legal and sensible, long-range mode
│   ├── test_eval.cpp        evaluation: symmetry, each term, greedy bot matches
│   ├── test_search.cpp      alpha-beta = plain minimax, looks ahead, respects the time budget
│   └── test_tools.cpp       loading the XML maps
│
├── tools/                   local testing tools (not needed to play)
│   ├── selfplay.cpp         tournaments between two AI settings on many maps, using every CPU core
│   ├── audit.cpp            plays games and counts suspicious behaviours (missed conversions, waiting, ...)
│   ├── inspect.cpp          shows the AI's whole decision on one position (candidates, evaluation, search tree)
│   ├── match.h              plays one local game between two bots with real dice, without the server
│   ├── players.h            turns "bot=alphabeta think=50 ..." strings into AI settings for the tools
│   ├── maps.h / .cpp        loads the server's XML map files
│   ├── make_maps.sh         generates new maps with the professor's MapGenerator
│   └── fake_server.py       minimal server to test the protocol without the real one (Python 3)
│
└── maps/                    XML maps, in the server's format
    ├── map1.xml ... map11.xml   the course maps
    ├── generated/           50 generated maps, used to tune the AI
    └── holdout/             50 other generated maps, only used to confirm results
```

---

## 3. Build

Open a terminal **in the project folder**.

### Option A — the AI only (needs only `src/`)

```
g++ -std=c++17 -O2 -static -o vvw.exe src/main.cpp src/game.cpp src/rules.cpp src/movegen.cpp src/eval.cpp src/search.cpp src/network.cpp src/bots.cpp -lws2_32
```

### Option B — the AI, the unit tests and the tools (needs `src/`, `tests/`, `tools/`, `maps/`)

From cmd or PowerShell:

```
build.bat
```

From the w64devkit terminal:

```
cmd /c build.bat
```

It ends with `Build OK: vvw.exe, ...`. Then check that everything works:

```
test_search.exe
```

It must print `62/62 checks passed` (the other tests: `test_game.exe`, `test_rules.exe`,
`test_movegen.exe`, `test_eval.exe`, `test_tools.exe`).

---

## 4. Run

The server's IP address and port must be the **last two arguments**:

```
vvw.exe <server_ip> <server_port>
```

Examples:

```
vvw.exe 127.0.0.1 5555
vvw.exe --name Nighthunters 192.168.1.20 5555
```

The AI plays every game the server starts, until the server sends `BYE`.
Each run writes a log in `logs\vvw_<date>_<time>_<seed>.log` (every message, every move,
search depth and time per move).

### Main options

| Option | Default | Meaning |
|---|---|---|
| `--name NAME` | `Nighthunters` | name sent to the server |
| `--think-time MS` | `1000` | time budget per move, in milliseconds |
| `--turn-time S` | `2.0` | time allowed per turn by the server, in seconds |
| `--bot NAME` | `alphabeta` | `alphabeta` (the AI), `greedy`, `movegen`, `random` (for testing) |
| `--log FILE` | `logs\vvw_...log` | log file |
| `--seed N` | clock | random seed |
| `--help` | | prints all the options |

`--think-time` (plus `--delay`, if used) must stay below 75 % of `--turn-time`:
with the 2-second turns of the rules, at most 1499 ms. The program refuses to start
otherwise, so it can never answer late because of a wrong setting.

---

## 5. Troubleshooting

| Problem | Fix |
|---|---|
| `'g++' is not recognized` / `command not found` | The compiler is not on the `PATH`: re-check step 1 and open a **new** terminal, or use the w64devkit terminal. |
| `undefined reference to __imp_WSAStartup` (or other `WSA...`) | `-lws2_32` is missing at the end of the build command. |
| `cannot connect to ...` | The server is not running, or the IP / port is wrong. On the server machine, `netstat -ano \| findstr :5555` must show a `LISTENING` line. |
| Connection works locally but not to another PC | Allow the server through the Windows firewall on the server machine, and use that machine's IP (`ipconfig`). |
| Server on Windows, AI built in **WSL** | A Linux build inside WSL cannot reach `127.0.0.1` on Windows. Build `vvw.exe` with this guide (or cross-compile it in WSL) and run the `.exe`. |
| Windows SmartScreen / antivirus blocks `vvw.exe` | It is an unsigned program you compiled yourself: choose "More info → Run anyway", or allow it in the antivirus. |
| `WARNING: cannot write the log file` | The folder is read-only: run from a folder you can write to, or pass `--log C:\path\to\file.log`. The AI still plays. |
