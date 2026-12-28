#include "runtime.hpp"
#include <memory>

namespace mftd {
using namespace std::chrono_literals;

void Tunnel::start(const Config& c) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* addresses{};
    auto result = getaddrinfo(c.host.c_str(), nullptr, &hints, &addresses);
    if (result) fail("Resolve tunnel destination", result);
    std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> guard(addresses, freeaddrinfo);
    target = *reinterpret_cast<sockaddr_in*>(addresses->ai_addr);
    target.sin_port = htons(c.remotePort);
    if (target.sin_addr.s_addr == htonl(c.address) && c.localPort == c.remotePort)
        throw std::runtime_error("Tunnel destination resolves to this listener");
    listener.listenOn(c.address, c.localPort);
}

void Tunnel::Direction::watch(Poll& p, const Socket& from, const Socket& to) {
    if (done) return;
    if (end == offset) p.read(from);
    else p.write(to);
}

// Back pressure is independent in each direction. A half-close still permits a reply.
bool Tunnel::Direction::pump(Poll& p, const Socket& from, const Socket& to, std::uint64_t& bytes) {
    if (done) return true;
    if (end == offset && p.readable(from)) {
        auto n = recv(from.get(), data.data(), static_cast<int>(data.size()), 0);
        if (n < 0) return WSAGetLastError() == WSAEWOULDBLOCK;
        if (n == 0) {
            shutdown(to.get(), SD_SEND);
            done = true;
        }
        offset = 0;
        end = n;
    }
    if (end > offset && p.writable(to)) {
        auto n = send(to.get(), data.data() + offset, end - offset, 0);
        if (n < 0) return WSAGetLastError() == WSAEWOULDBLOCK;
        offset += n;
        bytes += n;
    }
    return true;
}

void Tunnel::watch(Poll& p) {
    if (!client.valid()) p.read(listener);
    else if (connecting) p.write(upstream);
    else {
        up.watch(p, client, upstream);
        down.watch(p, upstream, client);
    }
}

void Tunnel::finish(Stats& stats, bool failure) {
    client.reset();
    upstream.reset();
    connecting = stats.connected = false;
    if (failure) ++stats.failures;
}

void Tunnel::step(Poll& p, Stats& stats) {
    if (!client.valid()) {
        if (!p.readable(listener)) return;
        client = listener.acceptOne();
        if (!client.valid()) return;
        upstream = Socket(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        up = {};
        down = {};
        deadline = Clock::now() + 10s;
        connecting = true;
        if (connect(upstream.get(), reinterpret_cast<sockaddr*>(&target), sizeof(target)) &&
            WSAGetLastError() != WSAEWOULDBLOCK) finish(stats, true);
        return;
    }
    if (Clock::now() > deadline) return finish(stats, true);
    if (connecting) {
        if (!p.writable(upstream)) return;
        int error = 0, size = sizeof(error);
        if (getsockopt(upstream.get(), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size) || error)
            return finish(stats, true);
        connecting = false;
        stats.connected = true;
        ++stats.sessions;
        deadline = Clock::now() + 5min;
        return;
    }
    const auto prior = stats.sent + stats.received;
    if (!up.pump(p, client, upstream, stats.sent) || !down.pump(p, upstream, client, stats.received))
        return finish(stats, true);
    if (stats.sent + stats.received != prior) deadline = Clock::now() + 5min;
    if (up.done && down.done) finish(stats, false);
}
} // namespace mftd
