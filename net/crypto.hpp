#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace edgecase::net {

using Bytes16 = std::array<uint8_t, 16>;
using Bytes32 = std::array<uint8_t, 32>;

inline constexpr uint32_t kPbkdf2Iterations = 10000u;

class Sha256Hasher {
public:
    Sha256Hasher() noexcept;

    void reset() noexcept;
    void update(const uint8_t* data, std::size_t len) noexcept;
    [[nodiscard]] Bytes32 finalize() noexcept;

private:
    void compress(const uint8_t blk[64]) noexcept;

    uint32_t state_[8]{};
    uint64_t total_bits_{0u};
    uint8_t block_[64]{};
    std::size_t block_len_{0u};
};

[[nodiscard]] Bytes32 sha256(const uint8_t* data, std::size_t len) noexcept;

[[nodiscard]] Bytes32 hmac_sha256(
    const uint8_t* key,
    std::size_t key_len,
    const uint8_t* msg,
    std::size_t msg_len) noexcept;

[[nodiscard]] Bytes32 pbkdf2_hmac_sha256(
    std::string_view password,
    const uint8_t* salt,
    std::size_t salt_len,
    uint32_t iterations = kPbkdf2Iterations) noexcept;

[[nodiscard]] Bytes32 pbkdf2_hmac_sha256(
    std::string_view password,
    const Bytes16& salt,
    uint32_t iterations = kPbkdf2Iterations) noexcept;

[[nodiscard]] bool ct_equal_32(const Bytes32& a, const Bytes32& b) noexcept;

[[nodiscard]] bool random_bytes(uint8_t* dst, std::size_t len) noexcept;

[[nodiscard]] std::string to_hex(const uint8_t* data, std::size_t len);
[[nodiscard]] bool from_hex(std::string_view hex, uint8_t* dst, std::size_t len) noexcept;

[[nodiscard]] bool is_valid_username(std::string_view name) noexcept;
[[nodiscard]] std::string lowercase_ascii(std::string_view s);

void secure_wipe(std::string& s) noexcept;

}  // namespace edgecase::net
