#include "net/udp_socket.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace edgecase::net {

namespace {

#if defined(_WIN32)
std::atomic<int> g_winsock_refs{0};

bool ensure_winsock_init() noexcept {
    if (g_winsock_refs.fetch_add(1, std::memory_order_acq_rel) == 0) {
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            g_winsock_refs.fetch_sub(1, std::memory_order_acq_rel);
            return false;
        }
    }
    return true;
}

void release_winsock() noexcept {
    if (g_winsock_refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        WSACleanup();
    }
}

using NativeSocket = SOCKET;
constexpr NativeSocket kNativeInvalid = INVALID_SOCKET;
#else
bool ensure_winsock_init() noexcept { return true; }
void release_winsock() noexcept {}
using NativeSocket = int;
constexpr NativeSocket kNativeInvalid = -1;
#endif

[[nodiscard]] NativeSocket to_native(uintptr_t h) noexcept {
    return static_cast<NativeSocket>(h);
}

[[nodiscard]] uintptr_t from_native(NativeSocket s) noexcept {
    return static_cast<uintptr_t>(s);
}

void close_native(NativeSocket s) noexcept {
#if defined(_WIN32)
    closesocket(s);
#else
    ::close(s);
#endif
}

[[nodiscard]] std::string trim_ascii(std::string_view sv) {
    std::size_t b = 0u;
    std::size_t e = sv.size();
    while (b < e && (sv[b] == ' ' || sv[b] == '\t' || sv[b] == '\r' || sv[b] == '\n')) {
        ++b;
    }
    while (e > b && (sv[e - 1u] == ' ' || sv[e - 1u] == '\t' || sv[e - 1u] == '\r' || sv[e - 1u] == '\n')) {
        --e;
    }
    return std::string(sv.substr(b, e - b));
}

}  // namespace

std::string NetAddress::to_string() const {
    char buf[32]{};
    std::snprintf(
        buf, sizeof(buf), "%u.%u.%u.%u:%u",
        static_cast<unsigned>((ipv4_host >> 24u) & 0xFFu),
        static_cast<unsigned>((ipv4_host >> 16u) & 0xFFu),
        static_cast<unsigned>((ipv4_host >> 8u) & 0xFFu),
        static_cast<unsigned>(ipv4_host & 0xFFu),
        static_cast<unsigned>(port));
    return std::string(buf);
}

bool parse_host_port(
    std::string_view text,
    std::string& out_host,
    uint16_t& out_port,
    uint16_t default_port) {
    const std::string trimmed = trim_ascii(text);
    if (trimmed.empty()) {
        return false;
    }
    const std::size_t colon = trimmed.rfind(':');
    if (colon == std::string::npos) {
        out_host = trimmed;
        out_port = default_port;
        return out_port != 0u;
    }

    const std::string host_part = trim_ascii(std::string_view(trimmed).substr(0u, colon));
    const std::string port_part = trim_ascii(std::string_view(trimmed).substr(colon + 1u));
    if (host_part.empty() || port_part.empty() || port_part.size() > 5u) {
        return false;
    }
    uint32_t parsed = 0u;
    for (char ch : port_part) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        parsed = parsed * 10u + static_cast<uint32_t>(ch - '0');
    }
    if (parsed == 0u || parsed > 65535u) {
        return false;
    }
    out_host = host_part;
    out_port = static_cast<uint16_t>(parsed);
    return true;
}

bool resolve_ipv4(std::string_view host, uint16_t port, NetAddress& out_addr) {
    if (host.empty() || port == 0u) {
        return false;
    }
    if (!ensure_winsock_init()) {
        return false;
    }

    const std::string host_str(host);
    struct addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;

    struct addrinfo* res = nullptr;
    const int rc = ::getaddrinfo(host_str.c_str(), nullptr, &hints, &res);
    bool ok = false;
    if (rc == 0 && res != nullptr) {
        const auto* sin = reinterpret_cast<const sockaddr_in*>(res->ai_addr);
        out_addr.ipv4_host = ntohl(sin->sin_addr.s_addr);
        out_addr.port = port;
        ok = true;
    }
    if (res != nullptr) {
        ::freeaddrinfo(res);
    }
    release_winsock();
    return ok;
}

uint64_t steady_now_ms() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

UdpSocket::UdpSocket() noexcept = default;

UdpSocket::~UdpSocket() {
    close();
}

UdpSocket::UdpSocket(UdpSocket&& other) noexcept
    : handle_(other.handle_), local_port_(other.local_port_) {
    other.handle_ = kInvalidHandle;
    other.local_port_ = 0u;
}

UdpSocket& UdpSocket::operator=(UdpSocket&& other) noexcept {
    if (this != &other) {
        close();
        handle_ = other.handle_;
        local_port_ = other.local_port_;
        other.handle_ = kInvalidHandle;
        other.local_port_ = 0u;
    }
    return *this;
}

bool UdpSocket::bind(uint16_t port, std::string_view bind_host) {
    close();
    if (!ensure_winsock_init()) {
        return false;
    }

    NativeSocket sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == kNativeInvalid) {
        release_winsock();
        return false;
    }

    // Non-blocking mode
#if defined(_WIN32)
    u_long nonblock = 1;
    if (ioctlsocket(sock, FIONBIO, &nonblock) != 0) {
        close_native(sock);
        release_winsock();
        return false;
    }
    // Disable ICMP Port Unreachable WSAECONNRESET errors on UDP sockets
    BOOL new_behavior = FALSE;
    DWORD bytes_ret = 0;
    (void)WSAIoctl(
        sock, SIO_UDP_CONNRESET,
        &new_behavior, sizeof(new_behavior),
        nullptr, 0, &bytes_ret, nullptr, nullptr);
#else
    const int flags = ::fcntl(sock, F_GETFL, 0);
    if (flags < 0 || ::fcntl(sock, F_SETFL, flags | O_NONBLOCK) != 0) {
        close_native(sock);
        release_winsock();
        return false;
    }
#endif

    // Enlarge OS buffers to absorb 6-player bursts cleanly
    const int buf_sz = 256 * 1024;
    (void)::setsockopt(sock, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&buf_sz), sizeof(buf_sz));
    (void)::setsockopt(sock, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&buf_sz), sizeof(buf_sz));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (bind_host.empty() || bind_host == "0.0.0.0") {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else {
        NetAddress resolved{};
        if (!resolve_ipv4(bind_host, port != 0u ? port : 1u, resolved)) {
            close_native(sock);
            release_winsock();
            return false;
        }
        addr.sin_addr.s_addr = htonl(resolved.ipv4_host);
    }

    if (::bind(sock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        close_native(sock);
        release_winsock();
        return false;
    }

    sockaddr_in bound{};
#if defined(_WIN32)
    int bound_len = static_cast<int>(sizeof(bound));
#else
    socklen_t bound_len = static_cast<socklen_t>(sizeof(bound));
#endif
    if (::getsockname(sock, reinterpret_cast<sockaddr*>(&bound), &bound_len) == 0) {
        local_port_ = ntohs(bound.sin_port);
    } else {
        local_port_ = port;
    }

    handle_ = from_native(sock);
    return true;
}

void UdpSocket::close() noexcept {
    if (handle_ != kInvalidHandle) {
        close_native(to_native(handle_));
        handle_ = kInvalidHandle;
        local_port_ = 0u;
        release_winsock();
    }
}

bool UdpSocket::send_to(const NetAddress& dst, const uint8_t* data, std::size_t len) {
    if (handle_ == kInvalidHandle || !dst.is_valid() || data == nullptr || len == 0u) {
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(dst.ipv4_host);
    addr.sin_port = htons(dst.port);
#if defined(_WIN32)
    const int sent = ::sendto(
        to_native(handle_),
        reinterpret_cast<const char*>(data),
        static_cast<int>(len),
        0,
        reinterpret_cast<const sockaddr*>(&addr),
        static_cast<int>(sizeof(addr)));
    return sent == static_cast<int>(len);
#else
    const ssize_t sent = ::sendto(
        to_native(handle_),
        data,
        len,
        0,
        reinterpret_cast<const sockaddr*>(&addr),
        static_cast<socklen_t>(sizeof(addr)));
    return sent == static_cast<ssize_t>(len);
#endif
}

bool UdpSocket::recv_from(
    NetAddress& out_src,
    uint8_t* buf,
    std::size_t cap,
    std::size_t& out_len) {
    out_len = 0u;
    if (handle_ == kInvalidHandle || buf == nullptr || cap == 0u) {
        return false;
    }
    sockaddr_in src{};
#if defined(_WIN32)
    int src_len = static_cast<int>(sizeof(src));
    const int n = ::recvfrom(
        to_native(handle_),
        reinterpret_cast<char*>(buf),
        static_cast<int>(cap),
        0,
        reinterpret_cast<sockaddr*>(&src),
        &src_len);
    if (n <= 0) {
        return false;
    }
    out_src.ipv4_host = ntohl(src.sin_addr.s_addr);
    out_src.port = ntohs(src.sin_port);
    out_len = static_cast<std::size_t>(n);
    return true;
#else
    socklen_t src_len = static_cast<socklen_t>(sizeof(src));
    const ssize_t n = ::recvfrom(
        to_native(handle_),
        buf,
        cap,
        0,
        reinterpret_cast<sockaddr*>(&src),
        &src_len);
    if (n <= 0) {
        return false;
    }
    out_src.ipv4_host = ntohl(src.sin_addr.s_addr);
    out_src.port = ntohs(src.sin_port);
    out_len = static_cast<std::size_t>(n);
    return true;
#endif
}

}  // namespace edgecase::net
