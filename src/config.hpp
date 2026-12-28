#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace mftd {
namespace fs = std::filesystem;
using Ip = std::uint32_t; // Host order throughout, except at socket boundaries.
constexpr Ip loopback = 0x7f000001;
Ip ipv4(const std::string& value);
std::string dotted(Ip address);

struct Config {
    bool monitor{}, http{}, tunnel{}, fdns{}, dhcp{};
    int logging{};
    Ip address{loopback}, peer{}, answer{loopback};
    unsigned short httpPort{6789}, dnsPort{53}, localPort{}, remotePort{};
    std::string host;
    Ip first{}, last{}, mask{}, router{}, dns{};
    unsigned leaseSeconds{300};
};

Config parseConfig(std::string_view text);
Config loadConfig(const fs::path& file);
} // namespace mftd
