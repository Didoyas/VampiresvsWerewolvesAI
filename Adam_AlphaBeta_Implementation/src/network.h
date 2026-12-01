// network.h - TCP connection to the game server, binary protocol
//
// Depends on the OS
//
// Protocol:
//   server -> us : SET, HUM, HME, MAP, UPD, END, BYE
//   us -> server : NME, MOV

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "game.h"

enum class MsgType { SET, HUM, HME, MAP, UPD, END, BYE };

// One 5-tuple of MAP/UPD, exactly as sent by the server
// The counts are absolute (new content of the cell), not differences
struct RawCell {
    int x = 0, y = 0;
    int humans = 0, vampires = 0, werewolves = 0;
};

struct Message {
    MsgType type = MsgType::BYE;
    int rows = 0, cols = 0;                    // SET (n rows, m columns)
    std::vector<std::pair<int, int>> houses;   // HUM (x, y)
    int x = 0, y = 0;                          // HME
    std::vector<RawCell> cells;                // MAP, UPD
};

class Connection {
public:
    // Starts the socket library (Windows only); throws on failure
    Connection();
    // Closes the socket
    ~Connection();
    // Not copyable: one object owns the socket
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    // Throws std::runtime_error on failure
    void connect_to(const std::string& host, int port);

    // Blocks until a full message has been received
    // Throws std::runtime_error if the connection is lost or the command
    // is unknown
    Message read_message();

    // Sends NME with our name (cut at 255 bytes)
    void send_name(const std::string& name);
    // Sends MOV with the moves of 'turn'
    void send_turn(const Turn& turn);  // the turn must already be validated

private:
    std::intptr_t sock_ = -1;  // OS socket handle, stored in a portable type

    // One byte from the socket
    int  read_byte();
    // Exactly 'length' bytes, looping over recv()
    void recv_exact(std::uint8_t* buffer, std::size_t length);
    // Every byte of 'data', looping over send()
    void send_all(const std::vector<std::uint8_t>& data);
};
