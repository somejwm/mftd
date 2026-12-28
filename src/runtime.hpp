#pragma once

#include "config.hpp"
#include <array>
#include <chrono>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace mftd {
using Clock = std::chrono::steady_clock;

[[noreturn]] inline void fail(const char* action, DWORD code) {
    throw std::runtime_error(std::string(action) + " failed (Windows error " + std::to_string(code) + ")");
}

struct Stats {
    Clock::time_point started = Clock::now();
    bool adapter{}, peer{}, connected{};
    std::uint64_t sessions{}, sent{}, received{}, failures{}, answers{}, leases{};
};

class Socket {
    SOCKET value = INVALID_SOCKET;
public:
    Socket() = default;
    explicit Socket(SOCKET raw);
    ~Socket() { reset(); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&& other) noexcept : value(std::exchange(other.value, INVALID_SOCKET)) {}
    Socket& operator=(Socket&& other) noexcept {
        reset();
        value = std::exchange(other.value, INVALID_SOCKET);
        return *this;
    }
    void reset() {
        if (valid()) closesocket(std::exchange(value, INVALID_SOCKET));
    }
    bool valid() const { return value != INVALID_SOCKET; }
    SOCKET get() const { return value; }
    Socket acceptOne() const;
    void option(int level, int name, DWORD data);
    void listenOn(Ip ip, unsigned short port, int type = SOCK_STREAM);
};

struct Poll {
    fd_set reads{}, writes{}, errors{};
    void read(const Socket& s) { FD_SET(s.get(), &reads); }
    void write(const Socket& s) { FD_SET(s.get(), &writes); FD_SET(s.get(), &errors); }
    bool readable(const Socket& s) { return FD_ISSET(s.get(), &reads) != 0; }
    bool writable(const Socket& s) { return FD_ISSET(s.get(), &writes) || FD_ISSET(s.get(), &errors); }
    void wait();
};

#if WITH_TUNNEL
class Tunnel {
    struct Direction {
        std::array<char, 16384> data{};
        int offset{}, end{};
        bool done{};
        void watch(Poll& poll, const Socket& from, const Socket& to);
        bool pump(Poll& poll, const Socket& from, const Socket& to, std::uint64_t& bytes);
    };
    Socket listener, client, upstream;
    sockaddr_in target{};
    Direction up, down;
    bool connecting{};
    Clock::time_point deadline{};
    void finish(Stats& stats, bool failure);
public:
    void start(const Config& config);
    void watch(Poll& poll);
    void step(Poll& poll, Stats& stats);
};
#endif

#if WITH_HTTP
class Http {
    struct Client {
        Socket socket;
        std::string request, response;
        Clock::time_point deadline = Clock::now() + std::chrono::seconds(3);
    };
    Socket listener;
    std::vector<Client> clients;
public:
    void start(const Config& config) { listener.listenOn(loopback, config.httpPort); }
    void watch(Poll& poll);
    void step(Poll& poll, const Config& config, const Stats& stats);
};
#endif

void run(const Config& c, HANDLE stop, const std::function<void()>& ready, unsigned seconds);
} // namespace mftd
