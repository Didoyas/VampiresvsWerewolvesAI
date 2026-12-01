// network.cpp - see network.h

#include "network.h"

#include <stdexcept>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #ifdef _MSC_VER
    #pragma comment(lib, "ws2_32.lib")  // MinGW links with -lws2_32 instead
    #endif
    using socket_t = SOCKET;
    using io_len_t = int;        // length type of send()/recv()
    using addr_len_t = int;      // length type of connect()
    static const socket_t kInvalidSocket = INVALID_SOCKET;
    // Closes a socket (Windows call)
    static void close_socket(socket_t s) { closesocket(s); }
#else
    #include <netdb.h>
    #include <netinet/in.h>
    #include <netinet/tcp.h>
    #include <sys/socket.h>
    #include <sys/types.h>
    #include <unistd.h>
    using socket_t = int;
    using io_len_t = std::size_t;
    using addr_len_t = socklen_t;
    static const socket_t kInvalidSocket = -1;
    // Closes a socket (POSIX call)
    static void close_socket(socket_t s) { close(s); }
#endif

// Converts the stored handle back to the OS socket type
static socket_t to_sock(std::intptr_t h) { return static_cast<socket_t>(h); }

// Construction / connection

// Starts Winsock on Windows (nothing to do elsewhere)
Connection::Connection() {
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
        throw std::runtime_error("WSAStartup failed");
#endif
}

// Closes the socket and, on Windows, stops Winsock
Connection::~Connection() {
    if (sock_ != -1) close_socket(to_sock(sock_));
#ifdef _WIN32
    WSACleanup();
#endif
}

// Resolves 'host', connects over TCP and disables Nagle's algorithm; throws on failure
void Connection::connect_to(const std::string& host, int port) {
    addrinfo hints{};
    hints.ai_family = AF_INET;        // IPv4 (the server is given as an IPv4)
    hints.ai_socktype = SOCK_STREAM;  // TCP
    addrinfo* result = nullptr;
    std::string port_str = std::to_string(port);
    if (getaddrinfo(host.c_str(), port_str.c_str(), &hints, &result) != 0 || !result)
        throw std::runtime_error("cannot resolve address " + host);

    socket_t s = socket(result->ai_family, result->ai_socktype, result->ai_protocol);
    if (s == kInvalidSocket) {
        freeaddrinfo(result);
        throw std::runtime_error("cannot create socket");
    }
    if (connect(s, result->ai_addr, static_cast<addr_len_t>(result->ai_addrlen)) != 0) {
        freeaddrinfo(result);
        close_socket(s);
        throw std::runtime_error("cannot connect to " + host + ":" + port_str);
    }
    freeaddrinfo(result);

    // Disable Nagle's algorithm, packets are tiny and must leave right away
    int flag = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY,
               reinterpret_cast<const char*>(&flag), sizeof(flag));

    sock_ = static_cast<std::intptr_t>(s);
}

// Low-level I/O

// Reads exactly 'length' bytes: recv() may return fewer bytes than asked
// (TCP is a stream, a message can arrive in pieces), so we loop
// Throws if the server closes the connection
void Connection::recv_exact(std::uint8_t* buffer, std::size_t length) {
    std::size_t received = 0;
    while (received < length) {
        auto n = recv(to_sock(sock_), reinterpret_cast<char*>(buffer + received),
                      static_cast<io_len_t>(length - received), 0);
        if (n <= 0) throw std::runtime_error("connection closed by the server");
        received += static_cast<std::size_t>(n);
    }
}

// Reads one byte (0-255) from the socket, throws if the connection closes
int Connection::read_byte() {
    std::uint8_t b = 0;
    recv_exact(&b, 1);
    return b;
}

// Sends every byte of 'data': send() may write only part of the buffer,
// so we loop until everything is sent
void Connection::send_all(const std::vector<std::uint8_t>& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        auto n = send(to_sock(sock_), reinterpret_cast<const char*>(data.data() + sent),
                      static_cast<io_len_t>(data.size() - sent), 0);
        if (n <= 0) throw std::runtime_error("cannot send data to the server");
        sent += static_cast<std::size_t>(n);
    }
}

// Protocol

// Reads one server message: the 3-letter command, then its fields (see network.h)
Message Connection::read_message() {
    std::uint8_t cmd_bytes[3];
    recv_exact(cmd_bytes, 3);
    std::string cmd(reinterpret_cast<char*>(cmd_bytes), 3);

    Message msg;
    if (cmd == "SET") {
        msg.type = MsgType::SET;
        msg.rows = read_byte();  // n
        msg.cols = read_byte();  // m
    } else if (cmd == "HUM") {
        msg.type = MsgType::HUM;
        int n = read_byte();
        for (int i = 0; i < n; ++i) {
            int x = read_byte();
            int y = read_byte();
            msg.houses.push_back({x, y});
        }
    } else if (cmd == "HME") {
        msg.type = MsgType::HME;
        msg.x = read_byte();
        msg.y = read_byte();
    } else if (cmd == "MAP" || cmd == "UPD") {
        msg.type = (cmd == "MAP") ? MsgType::MAP : MsgType::UPD;
        int n = read_byte();
        for (int i = 0; i < n; ++i) {
            RawCell c;
            c.x = read_byte();
            c.y = read_byte();
            c.humans = read_byte();
            c.vampires = read_byte();
            c.werewolves = read_byte();
            msg.cells.push_back(c);
        }
    } else if (cmd == "END") {
        msg.type = MsgType::END;
    } else if (cmd == "BYE") {
        msg.type = MsgType::BYE;
    } else {
        throw std::runtime_error("unknown command from server: '" + cmd + "'");
    }
    return msg;
}

// Sends NME: the command, the name length, then the name (at most 255 bytes)
void Connection::send_name(const std::string& name) {
    std::string n = name.substr(0, 255);
    std::vector<std::uint8_t> data = {'N', 'M', 'E', static_cast<std::uint8_t>(n.size())};
    for (char ch : n) data.push_back(static_cast<std::uint8_t>(ch));
    send_all(data);
}

// Sends MOV: the command, the number of moves, then 5 bytes per move
void Connection::send_turn(const Turn& turn) {
    std::vector<std::uint8_t> data = {'M', 'O', 'V', static_cast<std::uint8_t>(turn.size())};
    for (const Move& m : turn) {
        data.push_back(static_cast<std::uint8_t>(m.sx));
        data.push_back(static_cast<std::uint8_t>(m.sy));
        data.push_back(static_cast<std::uint8_t>(m.count));
        data.push_back(static_cast<std::uint8_t>(m.tx));
        data.push_back(static_cast<std::uint8_t>(m.ty));
    }
    send_all(data);
}
