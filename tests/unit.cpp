#include "protocol.hpp"

#include <chrono>
#include <iostream>
#include <stdexcept>

using namespace mftd;
namespace {
unsigned checks = 0;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}

void reject(std::string_view input) {
    try { parseConfig(input); }
    catch (const std::runtime_error&) { ++checks; return; }
    throw std::runtime_error("Unexpectedly accepted invalid configuration");
}

void configuration() {
    auto c = parseConfig("\xef\xbb\xbf[Services]\r\nHTTP=1 ; test\r\n");
    check(c.http && c.httpPort == 6789 && !c.tunnel && !c.fdns && !c.dhcp, "defaults");
    reject("");
    reject("[Services]\nMonitor=0");
    reject("[Services]\nHTTP=1\nhttp=0");
    reject("[Services]\nHTTP=true");
    reject("[Services]\nHTTP=1\n[HTTP]\nServer=0.0.0.0:6789");
    reject("[Services]\nHTTP=1\n[HTTP]\nServer=localhost:0");
    reject("[Services]\nHTTP=1\n[HTTP]\nServer=localhost:65536");
    reject("[Services]\nHTTP=1\n[Adapter]\nmode=static");
    reject("[Services]\nMonitor=1\n[Adapter]\nip=invalid");
    reject("[Services]\nMonitor=1\n[Adapter]\nbindonly=0");
    reject("[Services]\nMonitor=1\n[Monitor]\nurl=reserved");
    reject("[Services]\nTunnel=1\n[Tunnel]\nlport=80\nrport=80\nhost=localhost");
    reject("[Services]\nTunnel=1\n[Tunnel]\nhost=localhost");
    reject("[Services]\nDHCP=1\n[RANGE_SET]\nDHCPRange=192.168.0.1-192.168.0.4\nSubNetMask=255.255.255.0");
    reject("[Services]\nDHCP=1\n[Adapter]\nip=192.168.0.3\n[RANGE_SET]\nDHCPRange=192.168.0.1-192.168.0.4\nSubNetMask=255.255.255.0");
    reject("[Services]\nDHCP=1\n[Adapter]\nip=192.168.0.1\n[RANGE_SET]\nDHCPRange=192.168.0.2-192.168.0.4\nSubNetMask=255.0.255.0");
}

void dns() {
    Bytes query{42, 123, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 'a', 4, 't', 'e', 's', 't', 0, 0, 1, 0, 1};
    for (size_t n = 0; n < query.size(); ++n)
        check(dnsAnswer(Packet(query).first(n), loopback).empty(), "truncated question");
    auto answer = dnsAnswer(query, loopback);
    check(answer.size() == query.size() + 16 && answer[0] == 42 && answer[1] == 123 &&
        answer[7] == 1 && answer[36] == 127 && answer.back() == 1, "A record");
    check(dnsAnswer(answer, loopback).empty(), "ignore responses");
    query[21] = 28;
    answer = dnsAnswer(query, loopback);
    check(answer.size() == query.size() && !answer[7], "empty AAAA response");
    query[12] = 0xc0;
    check(dnsAnswer(query, loopback).empty(), "reject pointer");
}

Bytes request(unsigned char type, unsigned char client, unsigned char address = 0) {
    Bytes p(236);
    p[0] = p[1] = 1;
    p[2] = 6;
    p[7] = 42;
    p[28] = 2;
    p[33] = client;
    p.insert(p.end(), {99, 130, 83, 99, 53, 1, type});
    if (address) p.insert(p.end(), {50, 4, 192, 168, 200, address, 54, 4, 192, 168, 200, 1});
    p.push_back(255);
    return p;
}

void dhcp() {
    const auto c = parseConfig("[Services]\nDHCP=1\n[Adapter]\nip=192.168.200.1\n[RANGE_SET]\n"
        "DHCPRange=192.168.200.2-192.168.200.3\nSubNetMask=255.255.255.0\nAddressTime=60");
    auto path = fs::temp_directory_path() / ("mftd-test-" + std::to_string(GetCurrentProcessId()) + ".leases");
    check(!fs::exists(path), "lease test file already exists");
    Leases pool(c, path);
    auto discover = request(1, 1);
    for (size_t n = 0; n < discover.size(); ++n)
        check(pool.reply(Packet(discover).first(n), 1).empty(), "truncated DHCP packet");
    auto offer = pool.reply(discover, 1);
    check(offer.size() == 300 && offer[7] == 42 && offer[19] == 2 && offer[242] == 2, "offer");
    check(pool.active(1) == 0, "offer is temporary");
    auto ack = pool.reply(request(3, 1, 2), 2);
    check(ack.size() == 300 && ack[242] == 5 && pool.active(2) == 1, "ack");
    check(pool.reply(request(3, 2, 2), 3).empty(), "no duplicate lease");
    Leases restarted(c, path);
    check(restarted.active(3) == 1, "reload");
    auto second = restarted.reply(request(1, 2), 3);
    check(second.size() == 300 && second[19] == 3, "second client");
    check(restarted.reply(request(1, 3), 3).empty(), "pool exhaustion");
    auto wrongServer = request(3, 2, 3);
    wrongServer[254] = 99;
    check(restarted.reply(wrongServer, 4).empty(), "wrong server");
    check(restarted.active(63) == 0, "lease expiry");
    check(!restarted.reply(request(1, 3), 64).empty(), "pool reuse");
    fs::remove(path);
}
} // namespace

int main() {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data)) return 1;
    try {
        configuration();
        dns();
        dhcp();
        std::cout << checks << " checks passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    WSACleanup();
}
