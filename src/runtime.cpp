#include "runtime.hpp"
#include "protocol.hpp"

#include <iphlpapi.h>
#include <netioapi.h>
#include <mswsock.h>
#include <cstring>
#include <shlobj.h>
#include <ctime>
#include <fstream>
#include <iostream>
#include <optional>

namespace mftd {
using namespace std::chrono_literals;

Socket::Socket(SOCKET raw) : value(raw) {
    if (!valid()) fail("Open socket", WSAGetLastError());
    u_long nonblocking = 1;
    if (ioctlsocket(value, FIONBIO, &nonblocking)) {
        auto code = WSAGetLastError();
        reset();
        fail("Set non-blocking mode", code);
    }
}

Socket Socket::acceptOne() const {
    auto s = accept(value, nullptr, nullptr);
    return s == INVALID_SOCKET ? Socket{} : Socket(s);
}

void Socket::option(int level, int name, DWORD data) {
    if (setsockopt(value, level, name, reinterpret_cast<const char*>(&data), sizeof(data)))
        fail("Set socket option", WSAGetLastError());
}

void Socket::listenOn(Ip ip, unsigned short port, int type) {
    if (!valid()) *this = Socket(socket(AF_INET, type, 0));
    option(SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(ip);
    addr.sin_port = htons(port);
    if (bind(value, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)))
        throw std::runtime_error("Cannot bind " + dotted(ip) + ":" + std::to_string(port) +
                                 " (Winsock " + std::to_string(WSAGetLastError()) + ")");
    if (type == SOCK_STREAM && listen(value, 8)) fail("Listen", WSAGetLastError());
}

void Poll::wait() {
    if (!reads.fd_count && !writes.fd_count) {
        Sleep(200);
        return;
    }
    timeval tv{0, 200000};
    if (select(0, &reads, &writes, &errors, &tv) == SOCKET_ERROR) fail("Poll", WSAGetLastError());
}

namespace {
fs::path stateFolder() {
    PWSTR value = nullptr;
    auto hr = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &value);
    if (FAILED(hr)) fail("Find LocalAppData", hr);
    fs::path dir(value);
    CoTaskMemFree(value);
    dir /= "MFTD";
    fs::create_directories(dir);
    return dir;
}

#if WITH_MONITOR || WITH_DHCP
struct Link {
    NET_IFINDEX index{};
    Ip mask{};
    bool peer{};
};

Link inspect(const Config& c) {
    MIB_UNICASTIPADDRESS_TABLE* table = nullptr;
    auto status = GetUnicastIpAddressTable(AF_INET, &table);
    if (status) fail("Inspect IPv4 interfaces", status);
    Link link;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto& row = table->Table[i];
        if (ntohl(row.Address.Ipv4.sin_addr.s_addr) != c.address ||
            row.DadState != IpDadStatePreferred) continue;
        MIB_IF_ROW2 iface{};
        iface.InterfaceIndex = row.InterfaceIndex;
        if (GetIfEntry2(&iface) || iface.OperStatus != IfOperStatusUp) continue;
        link.index = row.InterfaceIndex;
        if (row.OnLinkPrefixLength > 0 && row.OnLinkPrefixLength <= 32)
            link.mask = 0xffffffffu << (32 - row.OnLinkPrefixLength);
        break;
    }
    FreeMibTable(table);
#if WITH_MONITOR
    if (c.monitor && c.peer && link.index) {
        MIB_IPNET_ROW2 neighbor{};
        neighbor.InterfaceIndex = link.index;
        neighbor.Address.Ipv4.sin_family = AF_INET;
        neighbor.Address.Ipv4.sin_addr.s_addr = htonl(c.peer);
        link.peer = GetIpNetEntry2(&neighbor) == NO_ERROR && neighbor.State >= NlnsProbe;
    }
#endif
    return link;
}
#endif

#if WITH_DHCP
void serveDhcp(const Socket& server, Leases& leases, const Config& c, NET_IFINDEX index) {
    sockaddr_in from{};
    int length = sizeof(from);
    unsigned char data[1500];
    int n = recvfrom(server.get(), reinterpret_cast<char*>(data), sizeof(data), 0,
                     reinterpret_cast<sockaddr*>(&from), &length);
    if (n <= 0 || ntohs(from.sin_port) != 68) return;
    auto link = inspect(c);
    if (link.index != index || link.mask != c.mask) return;
    auto response = leases.reply(Packet(data, static_cast<size_t>(n)), std::time(nullptr));
    if (response.empty()) return;

    // Supply the outgoing link and source explicitly, including for a broadcast.
    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(68);
    dest.sin_addr.s_addr = INADDR_BROADCAST;
    if (from.sin_addr.s_addr && !(data[10] & 0x80) &&
        std::memcmp(data + 12, &from.sin_addr.s_addr, 4) == 0 &&
        std::memcmp(data + 12, response.data() + 16, 4) == 0)
        dest.sin_addr = from.sin_addr;
    WSABUF buffer{static_cast<ULONG>(response.size()), reinterpret_cast<char*>(response.data())};
    alignas(WSACMSGHDR) char control[WSA_CMSG_SPACE(sizeof(IN_PKTINFO))]{};
    WSAMSG msg{};
    msg.name = reinterpret_cast<sockaddr*>(&dest);
    msg.namelen = sizeof(dest);
    msg.lpBuffers = &buffer;
    msg.dwBufferCount = 1;
    msg.Control = {sizeof(control), control};
    auto header = WSA_CMSG_FIRSTHDR(&msg);
    header->cmsg_level = IPPROTO_IP;
    header->cmsg_type = IP_PKTINFO;
    header->cmsg_len = WSA_CMSG_LEN(sizeof(IN_PKTINFO));
    IN_PKTINFO pkt{};
    pkt.ipi_addr.s_addr = htonl(c.address);
    pkt.ipi_ifindex = index;
    std::memcpy(WSA_CMSG_DATA(header), &pkt, sizeof(pkt));
    DWORD sent{};
    if (WSASendMsg(server.get(), &msg, 0, &sent, nullptr, nullptr)) fail("Send DHCP reply", WSAGetLastError());
}
#endif

#if WITH_FDNS
void serveDns(const Socket& dns, const Config& c, Stats& stats) {
    sockaddr_in peer{};
    int length = sizeof(peer);
    unsigned char data[4096];
    auto n = recvfrom(dns.get(), reinterpret_cast<char*>(data), sizeof(data), 0,
                      reinterpret_cast<sockaddr*>(&peer), &length);
    if (n <= 0) return;
    auto answer = dnsAnswer(Packet(data, static_cast<size_t>(n)), c.answer);
    if (!answer.empty() && sendto(dns.get(), reinterpret_cast<char*>(answer.data()),
        static_cast<int>(answer.size()), 0, reinterpret_cast<sockaddr*>(&peer), length) > 0) ++stats.answers;
}
#endif
} // namespace

void run(const Config& c, HANDLE stop, const std::function<void()>& ready, unsigned seconds) {
    Stats stats;
    fs::path dir;
    if (c.logging || c.dhcp) dir = stateFolder();
    auto log = [&](int level, const std::string& message) {
        if (level <= c.logging) {
            std::ofstream file(dir / "mftd.log", std::ios::app);
            if (!(file << std::time(nullptr) << " " << message << '\n'))
                throw std::runtime_error("Cannot write mftd.log");
        }
        if (level == 1 || level <= c.logging) std::cout << message << std::endl;
    };

#if WITH_HTTP
    Http http;
    if (c.http) http.start(c);
#endif
#if WITH_TUNNEL
    Tunnel tunnel;
    if (c.tunnel) tunnel.start(c);
#endif
#if WITH_FDNS
    Socket dns;
    if (c.fdns) dns.listenOn(c.address, c.dnsPort, SOCK_DGRAM);
#endif
#if WITH_DHCP
    Socket dhcp;
    std::optional<Leases> leases;
    NET_IFINDEX index{};
    if (c.dhcp) {
        auto link = inspect(c);
        if (!link.index || link.mask != c.mask)
            throw std::runtime_error("DHCP requires an active interface matching the configured address and mask");
        index = link.index;
        dhcp = Socket(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
        dhcp.option(SOL_SOCKET, SO_BROADCAST, 1);
        dhcp.option(IPPROTO_IP, IP_IFLIST, 1);
        dhcp.option(IPPROTO_IP, IP_ADD_IFLIST, index);
        dhcp.listenOn(INADDR_ANY, 67, SOCK_DGRAM);
        leases.emplace(c, dir / (dotted(c.address) + ".leases"));
    }
#endif
    log(1, "MFTD " MFTD_VERSION " running");
    if (c.http) log(1, "Status http://127.0.0.1:" + std::to_string(c.httpPort) + "/");
    ready();
    auto next = Clock::now();
    auto previous = stats;
    while (WaitForSingleObject(stop, 0) == WAIT_TIMEOUT) {
        if (seconds && Clock::now() - stats.started >= std::chrono::seconds(seconds)) break;
        if (Clock::now() >= next) {
#if WITH_MONITOR
            if (c.monitor) {
                auto link = inspect(c);
                stats.adapter = link.index != 0;
                stats.peer = link.peer;
                if (stats.adapter != previous.adapter || stats.peer != previous.peer)
                    log(2, std::string(stats.adapter ? "Adapter up" : "Adapter unavailable") +
                           (stats.peer ? ", peer cached" : ""));
            }
#endif
#if WITH_DHCP
            if (leases) stats.leases = leases->active(std::time(nullptr));
#endif
            if (stats.sessions != previous.sessions || stats.failures != previous.failures)
                log(2, "Relay sessions " + std::to_string(stats.sessions) + ", failures " + std::to_string(stats.failures));
            if (stats.answers != previous.answers || stats.leases != previous.leases)
                log(3, "DNS replies " + std::to_string(stats.answers) + ", leases " + std::to_string(stats.leases));
            previous = stats;
            next = Clock::now() + 2s;
        }
        Poll poll;
#if WITH_HTTP
        if (c.http) http.watch(poll);
#endif
#if WITH_TUNNEL
        if (c.tunnel) tunnel.watch(poll);
#endif
#if WITH_FDNS
        if (c.fdns) poll.read(dns);
#endif
#if WITH_DHCP
        if (c.dhcp) poll.read(dhcp);
#endif
        poll.wait();
#if WITH_HTTP
        if (c.http) http.step(poll, c, stats);
#endif
#if WITH_TUNNEL
        if (c.tunnel) tunnel.step(poll, stats);
#endif
#if WITH_FDNS
        if (c.fdns && poll.readable(dns)) serveDns(dns, c, stats);
#endif
#if WITH_DHCP
        if (c.dhcp && poll.readable(dhcp)) serveDhcp(dhcp, *leases, c, index);
#endif
    }
    log(1, "MFTD stopped");
}
} // namespace mftd
