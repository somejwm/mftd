#pragma once
#include "config.hpp"
#include <array>
#include <map>
#include <span>
#include <vector>

namespace mftd {
using Bytes = std::vector<unsigned char>;
using Packet = std::span<const unsigned char>;
#if WITH_FDNS
Bytes dnsAnswer(Packet query, Ip address);
#endif
#if WITH_DHCP
class Leases {
    using Mac = std::array<unsigned char, 6>;
    struct Lease {
        Mac owner;
        std::int64_t until;
        bool committed;
    };
    const Config config;
    fs::path path;
    std::map<Ip, Lease> leases;
    void save() const;
public:
    explicit Leases(const Config& c, fs::path file = {});
    std::size_t active(std::int64_t now) const;
    Bytes reply(Packet request, std::int64_t now);
};
#endif
} // namespace mftd
