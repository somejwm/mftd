#include "config.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <fstream>
#include <map>
#include <stdexcept>

namespace mftd {
namespace {
using Settings = std::map<std::string, std::string>;

void require(bool valid, const std::string& message) {
    if (!valid) throw std::runtime_error(message);
}

std::string trim(std::string_view value) {
    const auto start = value.find_first_not_of(" \r\t");
    if (start == value.npos) return {};
    return std::string(value.substr(start, value.find_last_not_of(" \r\t") - start + 1));
}

std::string lower(std::string s) {
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

Settings readIni(std::string_view text) {
    require(text.size() <= 65536 && text.find('\0') == text.npos, "Expected a UTF-8 INI up to 64 KiB");
    if (text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
    Settings settings;
    std::string section;
    int lineNumber = 0;
    while (!text.empty()) {
        ++lineNumber;
        const auto end = text.find('\n');
        auto line = text.substr(0, end);
        text.remove_prefix(end == text.npos ? text.size() : end + 1);
        const auto s = trim(line.substr(0, line.find_first_of(";#")));
        if (s.empty()) continue;
        if (s.front() == '[' && s.back() == ']') {
            section = lower(trim(std::string_view(s).substr(1, s.size() - 2)));
            require(!section.empty(), "Empty INI section");
            continue;
        }
        const auto eq = s.find('=');
        require(!section.empty() && eq != s.npos && eq > 0,
                "Bad INI syntax on line " + std::to_string(lineNumber));
        auto key = section + "." + lower(trim(s.substr(0, eq)));
        auto value = trim(s.substr(eq + 1));
        require(!value.empty(), "Missing value for " + key);
        require(settings.emplace(key, value).second, "Duplicate setting " + key);
    }
    return settings;
}

unsigned number(const std::string& s, unsigned low, unsigned high, const char* label) {
    unsigned value{};
    auto end = s.data() + s.size();
    auto result = std::from_chars(s.data(), end, value);
    require(result.ec == std::errc{} && result.ptr == end && value >= low && value <= high,
            std::string("Invalid ") + label);
    return value;
}

unsigned short port(const std::string& s) {
    return static_cast<unsigned short>(number(s, 1, 65535, "port (expected 1 to 65535)"));
}

bool privateIp(Ip ip) {
    return (ip >> 24) == 10 || (ip >> 20) == 0xac1 || (ip >> 16) == 0xc0a8;
}
} // namespace

Ip ipv4(const std::string& value) {
    in_addr address{};
    require(inet_pton(AF_INET, value.c_str(), &address) == 1, "Expected a dotted IPv4 address");
    auto ip = ntohl(address.s_addr);
    require((ip >> 24) > 0 && (ip >> 24) < 224, "Expected a unicast address");
    return ip;
}

std::string dotted(Ip ip) {
    in_addr address{};
    address.s_addr = htonl(ip);
    char text[INET_ADDRSTRLEN]{};
    if (!inet_ntop(AF_INET, &address, text, sizeof(text))) throw std::runtime_error("Invalid address");
    return text;
}

Config parseConfig(std::string_view text) {
    auto values = readIni(text);
    auto get = [&](const char* key, std::string fallback = {}) {
        auto item = values.extract(key);
        return item.empty() ? fallback : item.mapped();
    };
    auto enabled = [&](const char* name, bool included) {
        bool on = number(get(name, "0"), 0, 1, name) == 1;
        require(!on || included, std::string(name) + " is absent from this build");
        return on;
    };
    Config c;
    c.monitor = enabled("services.monitor", WITH_MONITOR);
    c.http = enabled("services.http", WITH_HTTP);
    c.fdns = enabled("services.fdns", WITH_FDNS);
    c.tunnel = enabled("services.tunnel", WITH_TUNNEL);
    c.dhcp = enabled("services.dhcp", WITH_DHCP);
    require(c.monitor || c.http || c.tunnel || c.fdns || c.dhcp, "Enable at least one service");
    const auto log = lower(get("logging.loglevel", "none"));
    if (log != "none") c.logging = static_cast<int>(number(log, 0, 3, "LogLevel"));

    require(lower(get("adapter.mode", "observe")) == "observe",
            "Set the adapter IP in Windows first and use mode=observe. See docs/CONFIGURATION.md");
    require(get("adapter.bindonly", "1") == "1", "Only bindonly=1 is supported");
    c.address = ipv4(get("adapter.ip", "127.0.0.1"));
    require(c.address == loopback || privateIp(c.address), "Use loopback or a private adapter IPv4 address");
    const auto peer = get("monitor.ip");
    if (!peer.empty()) c.peer = ipv4(peer);
    auto server = lower(get("http.server", "127.0.0.1:6789"));
    require(server.starts_with("127.0.0.1:") || server.starts_with("localhost:"),
            "HTTP must use 127.0.0.1:port");
    c.httpPort = port(server.substr(server.find(':') + 1));
    c.answer = ipv4(get("fdns.ip", "127.0.0.1"));
    c.dnsPort = port(get("fdns.port", "53"));
    require(!c.fdns || c.dnsPort != 67, "FDNS cannot use the DHCP server port");
    c.host = lower(get("tunnel.host"));
    auto local = get("tunnel.lport"), remote = get("tunnel.rport");
    if (!local.empty()) c.localPort = port(local);
    if (!remote.empty()) c.remotePort = port(remote);
    if (c.tunnel) {
        require(!c.host.empty() && c.host.size() <= 253 && c.localPort && c.remotePort,
                "Tunnel requires host, lport and rport");
        require(c.host.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyz.-") == c.host.npos,
                "Invalid tunnel host");
        require(!c.http || c.address != loopback || c.httpPort != c.localPort, "TCP port conflict");
        require(c.remotePort != c.localPort ||
                (c.host != dotted(c.address) && !(c.address == loopback && c.host == "localhost")),
                "Tunnel cannot forward to itself");
    }

    auto range = get("range_set.dhcprange"), mask = get("range_set.subnetmask");
    auto router = get("range_set.router"), dns = get("range_set.domainserver");
    c.leaseSeconds = number(get("range_set.addresstime", "300"), 60, 86400, "lease time");
    if (!router.empty()) c.router = ipv4(router);
    if (!dns.empty()) c.dns = ipv4(dns);
    if (c.dhcp || !range.empty() || !mask.empty()) {
        auto dash = range.find('-');
        require(dash != range.npos, "DHCPRange must be first-last");
        c.first = ipv4(trim(range.substr(0, dash)));
        c.last = ipv4(trim(range.substr(dash + 1)));
        in_addr address{};
        require(inet_pton(AF_INET, mask.c_str(), &address) == 1, "Invalid SubNetMask");
        c.mask = ntohl(address.s_addr);
        auto hosts = ~c.mask;
        require(hosts >= 3 && hosts <= 65535 && !(hosts & (hosts + 1)), "Use a /16 to /30 mask");
        const auto network = c.first & c.mask;
        auto usable = [&](Ip ip) { return ip > network && ip < (network | hosts); };
        require(privateIp(c.first) && usable(c.first) && usable(c.last) && c.first <= c.last &&
                c.last - c.first < 1024, "Use up to 1024 private addresses within one subnet");
        if (c.dhcp) {
            auto inPool = [&](Ip ip) { return ip >= c.first && ip <= c.last; };
            require(usable(c.address) && !inPool(c.address), "Select a private adapter IP outside the DHCP pool on the same subnet");
            require(!c.router || (usable(c.router) && !inPool(c.router)), "Invalid router for pool");
            require(!inPool(c.dns), "DNS server is inside the pool");
        }
    }
    if (!values.empty()) throw std::runtime_error("Unsupported setting " + values.begin()->first +
                                                   ". See docs/CONFIGURATION.md");
    return c;
}

Config loadConfig(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    require(input.good(), "Cannot open mftd.ini. Use --config PATH or check the etc folder");
    std::string data(65537, '\0');
    input.read(data.data(), static_cast<std::streamsize>(data.size()));
    require(!input.bad(), "Could not read configuration");
    data.resize(static_cast<size_t>(input.gcount()));
    return parseConfig(data);
}
} // namespace mftd
