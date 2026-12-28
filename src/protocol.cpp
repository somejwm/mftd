#include "protocol.hpp"
#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace mftd {
namespace {
void append(Bytes& data, Ip value) {
    for (int shift : {24, 16, 8, 0}) data.push_back(static_cast<unsigned char>(value >> shift));
}
#if WITH_DHCP
Ip read32(Packet p, size_t at) {
    return (Ip(p[at]) << 24) | (Ip(p[at + 1]) << 16) | (Ip(p[at + 2]) << 8) | p[at + 3];
}
#endif
} // namespace

#if WITH_FDNS
Bytes dnsAnswer(Packet query, Ip address) {
    // A single uncompressed Internet question. Strip EDNS before building the answer.
    if (query.size() < 17 || (query[2] & 0xfa) || query[4] || query[5] != 1) return {};
    size_t i = 12;
    while (i < query.size() && query[i]) {
        if (query[i] > 63) return {};
        i += 1 + query[i];
    }
    if (i > 266 || i + 5 > query.size() || query[i + 3] || query[i + 4] != 1) return {};
    bool a = query[i + 1] == 0 && query[i + 2] == 1;
    Bytes response{query[0], query[1], static_cast<unsigned char>(0x84 | (query[2] & 1)),
                   0, 0, 1, 0, static_cast<unsigned char>(a), 0, 0, 0, 0};
    response.insert(response.end(), query.data() + 12, query.data() + i + 5);
    if (a) {
        response.insert(response.end(), {0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4});
        append(response, address);
    }
    return response;
}
#endif

#if WITH_DHCP
Leases::Leases(const Config& c, fs::path file) : config(c), path(std::move(file)) {
    if (path.empty()) return;
    if (!fs::exists(path)) {
        save();
        return;
    }
    std::ifstream input(path);
    auto badState = [] { throw std::runtime_error("Invalid DHCP lease file"); };
    if (!input || fs::file_size(path) > 128 * 1024) badState();
    while (input >> std::ws && !input.eof()) {
        Ip ip{};
        Lease lease{{}, 0, true};
        if (!(input >> ip >> lease.until)) badState();
        for (auto& octet : lease.owner) {
            unsigned value{};
            if (!(input >> value) || value > 255) badState();
            octet = static_cast<unsigned char>(value);
        }
        if (ip >= c.first && ip <= c.last && !leases.emplace(ip, lease).second) badState();
    }
    if (input.bad()) badState();
}

void Leases::save() const {
    if (path.empty()) return;
    auto tmp = path;
    tmp += L".new";
    std::ofstream out(tmp);
    for (const auto& [ip, lease] : leases) {
        if (!lease.committed) continue;
        out << ip << ' ' << lease.until;
        for (auto part : lease.owner) out << ' ' << unsigned(part);
        out << '\n';
    }
    out.close();
    if (!out || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Could not persist DHCP leases");
}

std::size_t Leases::active(std::int64_t now) const {
    return std::count_if(leases.begin(), leases.end(), [&](const auto& pair) {
        const auto& entry = pair.second;
        return entry.committed && entry.until > now && entry.owner != Mac{};
    });
}

Bytes Leases::reply(Packet p, std::int64_t now) {
    // Direct Ethernet clients only. Never relay DHCP between interfaces.
    if (p.size() < 244 || p[0] != 1 || p[1] != 1 || p[2] != 6 || p[3] ||
        read32(p, 24) || read32(p, 236) != 0x63825363) return {};
    Mac client{};
    std::copy_n(p.data() + 28, 6, client.begin());
    if (client == Mac{} || (client[0] & 1)) return {};
    unsigned type = 0;
    Ip requested = 0, server = 0;
    bool end = false;
    for (size_t i = 240; i < p.size();) {
        const auto code = p[i++];
        if (code == 0) continue;
        if (code == 255) { end = true; break; }
        if (i == p.size()) return {};
        const auto count = p[i++];
        if (i + count > p.size()) return {};
        if (code == 53) {
            if (count != 1 || type) return {};
            type = p[i];
        } else if (code == 50 || code == 54) {
            auto& dest = code == 50 ? requested : server;
            if (count != 4 || dest) return {};
            dest = read32(p, i);
        }
        i += count;
    }
    if (!end || (server && server != config.address)) return {};
    std::erase_if(leases, [now](const auto& pair) { return pair.second.until <= now; });
    const Ip ci = read32(p, 12);
    if (type == 7 || type == 4) { // Release or decline only the client's own address.
        auto it = leases.find(type == 7 ? ci : requested);
        if (it != leases.end() && it->second.owner == client && server == config.address) {
            if (type == 7) leases.erase(it);
            else it->second = {{}, now + 600, true};
            save();
        }
        return {};
    }
    if (type != 1 && type != 3) return {};

    Ip existing = 0;
    for (const auto& [ip, value] : leases) if (value.owner == client) existing = ip;
    auto free = [&](Ip ip) {
        return ip >= config.first && ip <= config.last && !leases.contains(ip);
    };
    Ip offer = existing;
    if (type == 1) {
        if (!offer && free(requested)) offer = requested;
        for (Ip ip = config.first; !offer && ip <= config.last; ++ip)
            if (free(ip)) offer = ip;
        if (!offer) return {};
        if (!existing || !leases.at(offer).committed)
            leases[offer] = {client, now + 30, false};
    } else {
        const Ip target = requested ? requested : ci;
        if (!target || (target != existing && (existing || !free(target)))) return {};
        offer = target;
        leases[offer] = {client, now + config.leaseSeconds, true};
        save(); // Do not acknowledge a lease that could be lost on restart.
    }

    Bytes reply(240, 0);
    reply[0] = 2;
    reply[1] = 1;
    reply[2] = 6;
    std::copy_n(p.data() + 4, 4, reply.begin() + 4);
    std::copy_n(p.data() + 10, 6, reply.begin() + 10);
    std::copy(client.begin(), client.end(), reply.begin() + 28);
    std::copy_n(p.data() + 236, 4, reply.begin() + 236);
    for (int i = 0; i < 4; ++i) reply[16 + i] = static_cast<unsigned char>(offer >> (24 - i * 8));
    reply.insert(reply.end(), {53, 1, static_cast<unsigned char>(type == 1 ? 2 : 5)});
    auto option = [&](unsigned char code, Ip data) {
        reply.push_back(code);
        reply.push_back(4);
        append(reply, data);
    };
    option(54, config.address);
    option(51, config.leaseSeconds);
    option(1, config.mask);
    if (config.router) option(3, config.router);
    if (config.dns) option(6, config.dns);
    reply.push_back(255);
    reply.resize(300);
    return reply;
}
#endif
} // namespace mftd
