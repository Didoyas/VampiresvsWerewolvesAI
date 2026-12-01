@echo off
REM Build on Windows with MinGW-w64 g++ (C++17). See README.md for installation.
REM Produces vvw.exe (the AI) and the unit tests test_game.exe test_rules.exe test_movegen.exe test_eval.exe test_search.exe test_tools.exe, and the tools selfplay.exe audit.exe inspect.exe.
cd /d "%~dp0"
set FLAGS=-std=c++17 -O2 -Wall -Wextra -static
g++ %FLAGS% -o vvw.exe src\main.cpp src\game.cpp src\rules.cpp src\movegen.cpp src\eval.cpp src\search.cpp src\network.cpp src\bots.cpp -lws2_32
if errorlevel 1 goto :error
g++ %FLAGS% -o test_game.exe tests\test_game.cpp src\game.cpp src\bots.cpp
if errorlevel 1 goto :error
g++ %FLAGS% -o test_rules.exe tests\test_rules.cpp src\game.cpp src\rules.cpp src\bots.cpp
if errorlevel 1 goto :error
g++ %FLAGS% -o test_movegen.exe tests\test_movegen.cpp src\game.cpp src\rules.cpp src\movegen.cpp src\bots.cpp
if errorlevel 1 goto :error
g++ %FLAGS% -o test_eval.exe tests\test_eval.cpp src\game.cpp src\rules.cpp src\movegen.cpp src\eval.cpp src\search.cpp src\bots.cpp
if errorlevel 1 goto :error
g++ %FLAGS% -o test_search.exe tests\test_search.cpp src\game.cpp src\rules.cpp src\movegen.cpp src\eval.cpp src\search.cpp src\bots.cpp
if errorlevel 1 goto :error
g++ %FLAGS% -o test_tools.exe tests\test_tools.cpp tools\maps.cpp src\game.cpp src\rules.cpp
if errorlevel 1 goto :error
g++ %FLAGS% -pthread -o selfplay.exe tools\selfplay.cpp tools\maps.cpp src\game.cpp src\rules.cpp src\movegen.cpp src\eval.cpp src\search.cpp src\bots.cpp
if errorlevel 1 goto :error
g++ %FLAGS% -pthread -o audit.exe tools\audit.cpp tools\maps.cpp src\game.cpp src\rules.cpp src\movegen.cpp src\eval.cpp src\search.cpp src\bots.cpp
if errorlevel 1 goto :error
g++ %FLAGS% -o inspect.exe tools\inspect.cpp tools\maps.cpp src\game.cpp src\rules.cpp src\movegen.cpp src\eval.cpp src\search.cpp src\bots.cpp
if errorlevel 1 goto :error
echo Build OK: vvw.exe, test_game.exe, test_rules.exe, test_movegen.exe, test_eval.exe, test_search.exe, test_tools.exe, selfplay.exe, audit.exe, inspect.exe
exit /b 0
:error
echo BUILD FAILED
exit /b 1
