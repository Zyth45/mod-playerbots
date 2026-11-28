/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// IA MIND+: one plain HTTP/1.1 request to the player's Ollama, with a deadline. Blocking: it runs ONLY on the CoaMind
// worker thread, never on a map or world thread. http:// only (a local or LAN address); no TLS, no proxy, no redirect.

#ifndef PLAYERBOTS_COAMINDHTTP_H
#define PLAYERBOTS_COAMINDHTTP_H

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace CoaMind
{
struct Url
{
    std::string host, port = "80", path = "/";
    bool ok = false;
};

// "http://host[:port][/path]" -> parts. Anything else (https, user:pass@) is refused.
inline Url ParseUrl(std::string const& url)
{
    Url u;
    std::string const scheme = "http://";
    if (url.compare(0, scheme.size(), scheme) != 0)
        return u;
    std::string rest = url.substr(scheme.size());
    size_t const slash = rest.find('/');
    std::string hostport = rest.substr(0, slash);
    u.path = slash == std::string::npos ? "/" : rest.substr(slash);
    if (hostport.empty() || hostport.find('@') != std::string::npos)
        return u;
    size_t const colon = hostport.rfind(':');
    if (colon != std::string::npos && hostport.find(']') == std::string::npos)
    {
        u.port = hostport.substr(colon + 1);
        hostport = hostport.substr(0, colon);
        if (u.port.empty() || u.port.find_first_not_of("0123456789") != std::string::npos)
            return u;
    }
    u.host = hostport;
    u.ok = !u.host.empty();
    return u;
}

struct HttpResult
{
    int status = 0;  // 0 = no answer (refused, unreachable, deadline)
    std::string body;
    std::string error;
    uint32_t ms = 0;
};

namespace detail
{
#ifdef _WIN32
using Sock = SOCKET;
inline bool Bad(Sock s) { return s == INVALID_SOCKET; }
inline void Close(Sock s) { closesocket(s); }
inline void NonBlocking(Sock s, bool on)
{
    u_long m = on ? 1 : 0;
    ioctlsocket(s, FIONBIO, &m);
}
inline int Poll(Sock s, short events, int ms)
{
    WSAPOLLFD p{s, events, 0};
    return WSAPoll(&p, 1, ms);
}
inline bool InProgress() { return WSAGetLastError() == WSAEWOULDBLOCK; }
struct WsaInit
{
    WsaInit()
    {
        WSADATA d;
        WSAStartup(MAKEWORD(2, 2), &d);
    }
};
inline void Startup() { static WsaInit once; }
#else
using Sock = int;
inline bool Bad(Sock s) { return s < 0; }
inline void Close(Sock s) { ::close(s); }
inline void NonBlocking(Sock s, bool on)
{
    int const f = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, on ? (f | O_NONBLOCK) : (f & ~O_NONBLOCK));
}
inline int Poll(Sock s, short events, int ms)
{
    pollfd p{s, events, 0};
    return ::poll(&p, 1, ms);
}
inline bool InProgress() { return errno == EINPROGRESS; }
inline void Startup() {}
#endif
}  // namespace detail

// GET (body empty) or POST (JSON body). The whole exchange, connect included, must end before `timeoutMs`.
inline HttpResult Request(std::string const& url, std::string const& body, uint32_t timeoutMs)
{
    using namespace detail;
    using Clock = std::chrono::steady_clock;
    HttpResult r;
    auto const start = Clock::now();
    auto left = [&]() {
        long long const used = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
        return used >= timeoutMs ? 0 : int(timeoutMs - used);
    };
    auto done = [&](char const* error) {
        r.error = error;
        r.ms = uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
        return r;
    };
    Url const u = ParseUrl(url);
    if (!u.ok)
        return done("bad url");
    Startup();
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(u.host.c_str(), u.port.c_str(), &hints, &res) != 0 || !res)
        return done("resolve");
    Sock s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (Bad(s))
    {
        freeaddrinfo(res);
        return done("socket");
    }
    NonBlocking(s, true);
    int const c = connect(s, res->ai_addr, int(res->ai_addrlen));
    freeaddrinfo(res);
    if (c != 0 && !InProgress())
    {
        Close(s);
        return done("connect");
    }
    if (c != 0)
    {
        if (Poll(s, POLLOUT, left()) <= 0)
        {
            Close(s);
            return done("connect timeout");
        }
        int err = 0;
        socklen_t len = sizeof(err);
        getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len);
        if (err != 0)
        {
            Close(s);
            return done("refused");
        }
    }
    std::string req = (body.empty() ? "GET " : "POST ") + u.path + " HTTP/1.1\r\nHost: " + u.host + ":" + u.port +
                      "\r\nConnection: close\r\nAccept: application/json\r\n";
    if (!body.empty())
        req += "Content-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
    req += "\r\n" + body;
    for (size_t sent = 0; sent < req.size();)
    {
        if (Poll(s, POLLOUT, left()) <= 0)
        {
            Close(s);
            return done("send timeout");
        }
        int const n = int(send(s, req.data() + sent, int(req.size() - sent), 0));
        if (n <= 0)
        {
            Close(s);
            return done("send");
        }
        sent += size_t(n);
    }
    std::string raw;
    char buf[8192];
    for (;;)
    {
        int const wait = left();
        if (wait <= 0)
        {
            Close(s);
            return done("timeout");
        }
        int const p = Poll(s, POLLIN, wait);
        if (p <= 0)
        {
            Close(s);
            return done("timeout");
        }
        int const n = int(recv(s, buf, sizeof(buf), 0));
        if (n < 0)
        {
            Close(s);
            return done("recv");
        }
        if (n == 0)
            break;
        raw.append(buf, size_t(n));
        if (raw.size() > (4u << 20))
        {
            Close(s);
            return done("too big");
        }
    }
    Close(s);
    size_t const head = raw.find("\r\n\r\n");
    if (raw.compare(0, 5, "HTTP/") != 0 || head == std::string::npos)
        return done("bad answer");
    size_t const sp = raw.find(' ');
    r.status = std::atoi(raw.c_str() + sp + 1);
    std::string headers = raw.substr(0, head);
    for (char& ch : headers)
        if (ch >= 'A' && ch <= 'Z')
            ch = char(ch - 'A' + 'a');
    std::string payload = raw.substr(head + 4);
    if (headers.find("transfer-encoding: chunked") != std::string::npos)
    {
        std::string out;
        size_t i = 0;
        while (i < payload.size())
        {
            size_t const eol = payload.find("\r\n", i);
            if (eol == std::string::npos)
                break;
            size_t const n = std::strtoul(payload.substr(i, eol - i).c_str(), nullptr, 16);
            if (n == 0)
                break;
            out += payload.substr(eol + 2, n);
            i = eol + 2 + n + 2;
        }
        payload = out;
    }
    r.body = std::move(payload);
    return done("");
}
}  // namespace CoaMind

#endif
