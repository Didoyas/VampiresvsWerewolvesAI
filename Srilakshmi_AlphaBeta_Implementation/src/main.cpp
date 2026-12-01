// main.cpp
// Connects to the server, sends our name, then answers each message until BYE.
#include "twilight.h"

#include <iostream>
#include <string>

namespace {
const char*  BOT_NAME   = "AlphaBeta";
const double TIME_LIMIT = 1.2;  // seconds per move; the limit is 2 s, the rest is margin
}

int main(int argc, char** argv) {
    // The launcher may add its own arguments first, so the IP and the port
    // are always the last two.
    std::string ip = argc >= 3 ? argv[argc - 2] : "127.0.0.1";
    int port = 5555;
    try {
        if (argc >= 3) port = std::stoi(argv[argc - 1]);
    } catch (...) {
        std::cerr << "Port must be a number, using 5555\n";
    }

    Client client;
    if (!client.connectTo(ip, port)) {
        std::cerr << "Cannot connect to " << ip << ":" << port << "\n";
        return 1;
    }
    client.sendName(BOT_NAME);

    State state;
    Species me = Species::None;
    int homeX = -1, homeY = -1;

    while (true) {
        Message m = client.receive();
        if (m.code.empty() || m.code == "BYE") break;

        if (m.code == "END") {
            // Another game may follow on the same grid: keep rows and cols.
            state.groups.clear();
            me = Species::None;
        } else if (m.code == "SET" && m.header.size() == 2) {
            state.rows = m.header[0];
            state.cols = m.header[1];
        } else if (m.code == "HME" && m.header.size() == 2) {
            homeX = m.header[0];
            homeY = m.header[1];
        } else if (m.code == "MAP") {
            applyMap(state, m.cells);
            for (const Group& g : state.groups)
                if (g.x == homeX && g.y == homeY) me = g.species;
            std::cerr << "[main] new game, we are "
                      << (me == Species::Vampire ? "vampires" : me == Species::Werewolf ? "werewolves" : "unknown")
                      << "\n";
        } else if (m.code == "UPD") {
            applyUpdate(state, m.cells);
            client.sendTurn(findBestTurn(state, me, TIME_LIMIT));
        }
    }
    return 0;
}
