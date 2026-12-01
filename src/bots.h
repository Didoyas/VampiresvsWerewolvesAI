// bots.h - A simple player used for testing
//
//  * random_turn : plays a random legal turn. Used to test the protocol and
//                  as a weak sparring partner

#pragma once

#include <random>

#include "game.h"

// Random legal turn: each of our groups (the first one always, the others
// with probability 1/2) moves some or all of its creatures to random
// neighbouring cells
Turn random_turn(const State& s, std::mt19937& rng);
