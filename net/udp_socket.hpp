#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace edgecase::net {

inline constexpr uint16_t kDefaultServerPort = 7777u;

struct NetAddress {
    uint32_t ipv4_host{0u};
    uint16_t port{0u};

    [[nodiscard]] bool is_valid() const noexcept { return port != 0u; }
    [[nodiscard]] std::string to_string() const;

    [[nodiscard]] constexpr bool operator==(const NetAddress&) const noexcept = default;
};

[[nodiscard]] bool parse_host_port(
    std::string_view text,
    std::string& out_host,
    uint16_t& out_port,
    uint16_t default_port = kDefaultServerPort);

[[nodiscard]] bool resolve_ipv4(
    std::string_view host,
    uint16_t port,
    NetAddress& out_addr);

[[nodiscard]] uint64_t steady_now_ms() noexcept;

class UdpSocket {
public:
    UdpSocket() noexcept;
    ~UdpSocket();

    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    UdpSocket(UdpSocket&& other) noexcept;
    UdpSocket& operator=(UdpSocket&& other) noexcept;

    [[nodiscard]] bool bind(uint16_t port, std::string_view bind_host = "");
    void close() noexcept;

    [[nodiscard]] bool is_open() const noexcept { return handle_ != kInvalidHandle; }
    [[nodiscard]] uint16_t local_port() const noexcept { return local_port_; }

    [[nodiscard]] bool send_to(const NetAddress& dst, const uint8_t* data, std::size_t len);
    [[nodiscard]] bool recv_from(
        NetAddress& out_src,
        uint8_t* buf,
        std::size_t cap,
        std::size_t& out_len);

private:
    static constexpr uintptr_t kInvalidHandle = ~static_cast<uintptr_t>(0u);

    uintptr_t handle_{kInvalidHandle};
    uint16_t local_port_{0u};
};

}  // namespace edgecase::net
