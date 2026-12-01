#!/bin/sh
# Build on Linux / WSL / macOS (needs g++ with C++17).
# Produces ./vvw (the AI) and the unit tests ./test_game ./test_rules ./test_movegen ./test_eval ./test_search ./test_tools, and the tools ./selfplay ./audit ./inspect.
set -e
cd "$(dirname "$0")"
FLAGS="-std=c++17 -O2 -Wall -Wextra"
g++ $FLAGS -o vvw src/main.cpp src/game.cpp src/rules.cpp src/movegen.cpp src/eval.cpp src/search.cpp src/network.cpp src/bots.cpp
g++ $FLAGS -o test_game tests/test_game.cpp src/game.cpp src/bots.cpp
g++ $FLAGS -o test_rules tests/test_rules.cpp src/game.cpp src/rules.cpp src/bots.cpp
g++ $FLAGS -o test_movegen tests/test_movegen.cpp src/game.cpp src/rules.cpp src/movegen.cpp src/bots.cpp
g++ $FLAGS -o test_eval tests/test_eval.cpp src/game.cpp src/rules.cpp src/movegen.cpp src/eval.cpp src/search.cpp src/bots.cpp
g++ $FLAGS -o test_search tests/test_search.cpp src/game.cpp src/rules.cpp src/movegen.cpp src/eval.cpp src/search.cpp src/bots.cpp
g++ $FLAGS -o test_tools tests/test_tools.cpp tools/maps.cpp src/game.cpp src/rules.cpp
g++ $FLAGS -pthread -o selfplay tools/selfplay.cpp tools/maps.cpp src/game.cpp src/rules.cpp src/movegen.cpp src/eval.cpp src/search.cpp src/bots.cpp
g++ $FLAGS -pthread -o audit tools/audit.cpp tools/maps.cpp src/game.cpp src/rules.cpp src/movegen.cpp src/eval.cpp src/search.cpp src/bots.cpp
g++ $FLAGS -o inspect tools/inspect.cpp tools/maps.cpp src/game.cpp src/rules.cpp src/movegen.cpp src/eval.cpp src/search.cpp src/bots.cpp
echo "Build OK: ./vvw and the tests ./test_game ./test_rules ./test_movegen ./test_eval ./test_search ./test_tools, and the tools ./selfplay ./audit ./inspect"
