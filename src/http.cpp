#include "runtime.hpp"
#include <algorithm>
#include <sstream>

namespace mftd {
namespace {
auto uptime(const Stats& s) {
    return std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - s.started).count();
}

std::string json(const Config& c, const Stats& s) {
    std::ostringstream out;
    out << std::boolalpha << R"({"version":")" MFTD_VERSION R"(","uptime":)" << uptime(s)
        << R"(,"monitor":)" << c.monitor << R"(,"adapter":)" << s.adapter
        << R"(,"peerCached":)" << s.peer << R"(,"tunnel":)" << c.tunnel
        << R"(,"connected":)" << s.connected << R"(,"sessions":)" << s.sessions
        << R"(,"sent":)" << s.sent << R"(,"received":)" << s.received
        << R"(,"failures":)" << s.failures << R"(,"fdns":)" << c.fdns
        << R"(,"answers":)" << s.answers << R"(,"dhcp":)" << c.dhcp
        << R"(,"leases":)" << s.leases << "}\n";
    return out.str();
}

std::string page(const Config& c, const Stats& s) {
    std::ostringstream out;
    out << R"HTML(<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>MFTD · Local status</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#10171e;color:#f4f7fa;font:16px/1.55 'Segoe UI',sans-serif}
main{margin:auto;max-width:800px;padding:6vh 5vw}header,footer,.row,section{display:flex;align-items:center;justify-content:space-between;gap:14px}
header,footer{color:#a5b7c6;font:14px Consolas,monospace}header{padding-bottom:24px;border-bottom:1px solid #34434f}
b{font-size:20px;letter-spacing:.08em;color:white}svg{vertical-align:middle;margin-right:10px}
h1{font-size:clamp(30px,5vw,46px);font-weight:600;line-height:1.1;margin:44px 0 12px;letter-spacing:-.035em}
p{margin:0;color:#a5b7c6}section{margin:32px 0 24px;padding:22px;background:#1b2834;flex-wrap:wrap;border-radius:8px}
strong{display:block;font:26px Consolas,monospace;color:#90ebcd}small{font-size:14px;color:#b4c6d6}
.row{border-bottom:1px solid #34434f;padding:16px 0}em{font:14px Consolas,monospace;color:#a5b7c6}.on{color:#90ebcd}
footer{margin:28px 0;flex-wrap:wrap}a{color:#90ebcd;text-underline-offset:4px}a:hover{color:white}
</style><main><header><b><svg width="34" height="24" aria-hidden="true"><path d="M0 14H7L12 4L19 21L24 10L27 14H34" fill="none" stroke="#90ebcd" stroke-width="3"/></svg>MFTD</b>
<span>v)HTML" << MFTD_VERSION << R"HTML(</span></header>
<h1>Local status</h1><p>Running for )HTML" << uptime(s) << " seconds &middot; "
        << (c.tunnel || c.fdns || c.dhcp ? "Network services enabled" : "Monitoring only")
        << "</p><section><div><small>Relay sessions</small><strong>" << s.sessions
        << "</strong></div><div><small>Bytes sent</small><strong>" << s.sent
        << "</strong></div><div><small>Bytes received</small><strong>" << s.received << "</strong></div></section>";
    auto row = [&](const char* label, bool enabled, const std::string& detail, const char* state) {
        out << "<div class=row><div>" << label;
        if (enabled) out << "<p>" << detail << "</p>";
        out << "</div>" << (enabled ? "<em class=on>" : "<em>") << (enabled ? state : "Off") << "</em></div>";
    };
    row("Adapter monitor", c.monitor, dotted(c.address) +
        (c.peer ? (s.peer ? " · Peer cached" : " · Peer absent from cache") : ""),
        s.adapter ? "Up" : "Unavailable");
    row("TCP relay", c.tunnel, "Port " + std::to_string(c.localPort) + " · " +
        std::to_string(s.failures) + " failed sessions", s.connected ? "Connected" : "Listening");
    row("Fixed DNS", c.fdns, std::to_string(s.answers) + " replies", "Listening");
    row("DHCP", c.dhcp, std::to_string(s.leases) + " active leases", "Listening");
    out << R"HTML(<footer><span>Local snapshot</span><a href="/">Refresh</a>
<a href="/status.json">View JSON</a></footer></main></html>)HTML";
    return out.str();
}

std::string respond(const std::string& request, const Config& c, const Stats& s) {
    std::string code = "200 OK", type = "text/plain", body;
    std::istringstream line(request.substr(0, request.find("\r\n")));
    std::string method, path, protocol;
    line >> method >> path >> protocol;
    if (protocol != "HTTP/1.1" && protocol != "HTTP/1.0") code = "400 Bad Request";
    else if (method != "GET") code = "405 Method Not Allowed";
    else if (path == "/") { body = page(c, s); type = "text/html"; }
    else if (path == "/status.json") { body = json(c, s); type = "application/json"; }
    else code = "404 Not Found";
    return "HTTP/1.1 " + code + "\r\nConnection: close\r\nCache-Control: no-store\r\n"
           "Allow: GET\r\nX-Content-Type-Options: nosniff\r\n"
           "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'\r\n"
           "Content-Type: " + type + "; charset=utf-8\r\nContent-Length: " + std::to_string(body.size()) +
           "\r\n\r\n" + body;
}
} // namespace

void Http::watch(Poll& p) {
    if (clients.size() < 12) p.read(listener);
    for (auto& client : clients) {
        if (client.response.empty()) p.read(client.socket);
        else p.write(client.socket);
    }
}

void Http::step(Poll& p, const Config& c, const Stats& s) {
    if (p.readable(listener)) {
        auto socket = listener.acceptOne();
        if (socket.valid()) clients.push_back({std::move(socket), {}, {}});
    }
    std::erase_if(clients, [&](Client& client) {
        if (Clock::now() >= client.deadline) return true;
        if (p.readable(client.socket)) {
            char data[2048];
            auto n = recv(client.socket.get(), data, sizeof(data), 0);
            if (n <= 0) return n == 0 || WSAGetLastError() != WSAEWOULDBLOCK;
            client.request.append(data, n);
            if (client.request.size() > 8192) return true;
            if (client.request.find("\r\n\r\n") != std::string::npos)
                client.response = respond(client.request, c, s);
        } else if (p.writable(client.socket)) {
            auto n = send(client.socket.get(), client.response.data(), static_cast<int>(client.response.size()), 0);
            if (n <= 0) return n == 0 || WSAGetLastError() != WSAEWOULDBLOCK;
            client.response.erase(0, n);
            if (client.response.empty()) return true;
        }
        return false;
    });
}
} // namespace mftd
