// maps.h - Maps for local games (selfplay, tests): loading the server's XML
// map files. Maps are made with the professor's MapGenerator.exe
// (tools/make_maps.sh). Not used by the AI itself (the server sends the map).

#pragma once

#include <string>
#include <utility>
#include <vector>

#include "../src/game.h"

// Loads a map in the server's XML format:
//   <Map Columns="W" Rows="H"> <Humans X= Y= Count=/> ... <Werewolves .../> <Vampires .../> </Map>
// Vampires become `us`, werewolves `them`. Throws std::runtime_error.
State load_map(const std::string& path);

// Loads every map of a list of files and/or directories (in a directory:
// every .xml file), map2 before map10.
std::vector<std::pair<std::string, State>> load_maps(const std::vector<std::string>& paths);

// True if the map is point-symmetric (us <-> them swapped on the mirror cell).
bool is_symmetric(const State& s);
