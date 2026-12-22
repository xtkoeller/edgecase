#include "net/crypto.hpp"

#include <algorithm>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace edgecase::net {

namespace {

constexpr uint32_t kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

[[nodiscard]] constexpr uint32_t rotr32(uint32_t x, uint32_t n) noexcept {
    return (x >> n) | (x << (32u - n));
}

struct Sha256Ctx {
    uint32_t state[8]{};
    uint64_t total_bits{0u};
    uint8_t block[64]{};
    std::size_t block_len{0u};

    void init() noexcept {
        state[0] = 0x6a09e667u;
        state[1] = 0xbb67ae85u;
        state[2] = 0x3c6ef372u;
        state[3] = 0xa54ff53au;
        state[4] = 0x510e527fu;
        state[5] = 0x9b05688cu;
        state[6] = 0x1f83d9abu;
        state[7] = 0x5be0cd19u;
        total_bits = 0u;
        block_len = 0u;
    }

    void compress(const uint8_t blk[64]) noexcept {
        uint32_t w[64]{};
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(blk[i * 4 + 0]) << 24) |
                   (static_cast<uint32_t>(blk[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(blk[i * 4 + 2]) << 8) |
                   (static_cast<uint32_t>(blk[i * 4 + 3]));
        }
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr32(w[i - 15], 7u) ^ rotr32(w[i - 15], 18u) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr32(w[i - 2], 17u) ^ rotr32(w[i - 2], 19u) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        uint32_t a = state[0];
        uint32_t b = state[1];
        uint32_t c = state[2];
        uint32_t d = state[3];
        uint32_t e = state[4];
        uint32_t f = state[5];
        uint32_t g = state[6];
        uint32_t h = state[7];

        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr32(e, 6u) ^ rotr32(e, 11u) ^ rotr32(e, 25u);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t temp1 = h + S1 + ch + kSha256K[i] + w[i];
            const uint32_t S0 = rotr32(a, 2u) ^ rotr32(a, 13u) ^ rotr32(a, 22u);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t temp2 = S0 + maj;

            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
        state[5] += f;
        state[6] += g;
        state[7] += h;
    }

    void update(const uint8_t* data, std::size_t len) noexcept {
        if (len == 0u || data == nullptr) {
            return;
        }
        total_bits += static_cast<uint64_t>(len) * 8u;
        std::size_t off = 0u;
        if (block_len > 0u) {
            const std::size_t take = std::min(64u - block_len, len);
            std::memcpy(block + block_len, data, take);
            block_len += take;
            off += take;
            if (block_len == 64u) {
                compress(block);
                block_len = 0u;
            }
        }
        while (off + 64u <= len) {
            compress(data + off);
            off += 64u;
        }
        if (off < len) {
            block_len = len - off;
            std::memcpy(block, data + off, block_len);
        }
    }

    [[nodiscard]] Bytes32 finish() noexcept {
        block[block_len++] = 0x80u;
        if (block_len > 56u) {
            std::memset(block + block_len, 0, 64u - block_len);
            compress(block);
            block_len = 0u;
        }
        std::memset(block + block_len, 0, 56u - block_len);
        for (int i = 0; i < 8; ++i) {
            block[56 + i] = static_cast<uint8_t>((total_bits >> (56 - i * 8)) & 0xFFu);
        }
        compress(block);

        Bytes32 out{};
        for (int i = 0; i < 8; ++i) {
            out[static_cast<std::size_t>(i * 4 + 0)] = static_cast<uint8_t>((state[i] >> 24) & 0xFFu);
            out[static_cast<std::size_t>(i * 4 + 1)] = static_cast<uint8_t>((state[i] >> 16) & 0xFFu);
            out[static_cast<std::size_t>(i * 4 + 2)] = static_cast<uint8_t>((state[i] >> 8) & 0xFFu);
            out[static_cast<std::size_t>(i * 4 + 3)] = static_cast<uint8_t>(state[i] & 0xFFu);
        }
        return out;
    }
};

struct HmacKeyState {
    Sha256Ctx inner_base{};
    Sha256Ctx outer_base{};

    void init(const uint8_t* key, std::size_t key_len) noexcept {
        uint8_t k_block[64]{};
        if (key_len > 64u) {
            const Bytes32 hk = sha256(key, key_len);
            std::memcpy(k_block, hk.data(), hk.size());
        } else if (key_len > 0u && key != nullptr) {
            std::memcpy(k_block, key, key_len);
        }

        uint8_t ipad[64]{};
        uint8_t opad[64]{};
        for (std::size_t i = 0; i < 64u; ++i) {
            ipad[i] = static_cast<uint8_t>(k_block[i] ^ 0x36u);
            opad[i] = static_cast<uint8_t>(k_block[i] ^ 0x5cu);
        }
        inner_base.init();
        inner_base.update(ipad, 64u);
        outer_base.init();
        outer_base.update(opad, 64u);
    }

    [[nodiscard]] Bytes32 mac(const uint8_t* msg, std::size_t msg_len) const noexcept {
        Sha256Ctx inner = inner_base;
        inner.update(msg, msg_len);
        const Bytes32 inner_hash = inner.finish();

        Sha256Ctx outer = outer_base;
        outer.update(inner_hash.data(), inner_hash.size());
        return outer.finish();
    }

    [[nodiscard]] Bytes32 mac2(
        const uint8_t* msg1,
        std::size_t len1,
        const uint8_t* msg2,
        std::size_t len2) const noexcept {
        Sha256Ctx inner = inner_base;
        inner.update(msg1, len1);
        inner.update(msg2, len2);
        const Bytes32 inner_hash = inner.finish();

        Sha256Ctx outer = outer_base;
        outer.update(inner_hash.data(), inner_hash.size());
        return outer.finish();
    }
};

[[nodiscard]] int hex_nibble(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

}  // namespace

Bytes32 sha256(const uint8_t* data, std::size_t len) noexcept {
    Sha256Ctx ctx{};
    ctx.init();
    ctx.update(data, len);
    return ctx.finish();
}

Bytes32 hmac_sha256(
    const uint8_t* key,
    std::size_t key_len,
    const uint8_t* msg,
    std::size_t msg_len) noexcept {
    HmacKeyState st{};
    st.init(key, key_len);
    return st.mac(msg, msg_len);
}

Bytes32 pbkdf2_hmac_sha256(
    std::string_view password,
    const uint8_t* salt,
    std::size_t salt_len,
    uint32_t iterations) noexcept {
    Bytes32 dk{};
    if (iterations == 0u) {
        return dk;
    }

    HmacKeyState st{};
    st.init(
        reinterpret_cast<const uint8_t*>(password.data()),
        password.size());

    const uint8_t block_index_be[4] = {0u, 0u, 0u, 1u};
    Bytes32 u = st.mac2(salt, salt_len, block_index_be, 4u);
    dk = u;

    for (uint32_t iter = 1u; iter < iterations; ++iter) {
        u = st.mac(u.data(), u.size());
        for (std::size_t i = 0; i < 32u; ++i) {
            dk[i] ^= u[i];
        }
    }
    return dk;
}

Bytes32 pbkdf2_hmac_sha256(
    std::string_view password,
    const Bytes16& salt,
    uint32_t iterations) noexcept {
    return pbkdf2_hmac_sha256(password, salt.data(), salt.size(), iterations);
}

bool ct_equal_32(const Bytes32& a, const Bytes32& b) noexcept {
    volatile uint8_t diff = 0u;
    for (std::size_t i = 0; i < 32u; ++i) {
        diff = static_cast<uint8_t>(diff | static_cast<uint8_t>(a[i] ^ b[i]));
    }
    return diff == 0u;
}

bool random_bytes(uint8_t* dst, std::size_t len) noexcept {
    if (len == 0u) {
        return true;
    }
    if (dst == nullptr) {
        return false;
    }
#if defined(_WIN32)
    std::size_t off = 0u;
    while (off < len) {
        const std::size_t chunk = std::min<std::size_t>(len - off, 0x7FFFFFFFu);
        const NTSTATUS st = BCryptGenRandom(
            nullptr,
            dst + off,
            static_cast<ULONG>(chunk),
            BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        if (!BCRYPT_SUCCESS(st)) {
            return false;
        }
        off += chunk;
    }
    return true;
#else
    const int fd = ::open("/dev/urandom", O_RDONLY);
    if (fd < 0) {
        return false;
    }
    std::size_t off = 0u;
    while (off < len) {
        const ssize_t n = ::read(fd, dst + off, len - off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            ::close(fd);
            return false;
        }
        if (n == 0) {
            ::close(fd);
            return false;
        }
        off += static_cast<std::size_t>(n);
    }
    ::close(fd);
    return true;
#endif
}

std::string to_hex(const uint8_t* data, std::size_t len) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2u);
    if (data == nullptr) {
        return out;
    }
    for (std::size_t i = 0; i < len; ++i) {
        out.push_back(kHex[(data[i] >> 4) & 0x0Fu]);
        out.push_back(kHex[data[i] & 0x0Fu]);
    }
    return out;
}

bool from_hex(std::string_view hex, uint8_t* dst, std::size_t len) noexcept {
    if (hex.size() != len * 2u) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    if (dst == nullptr) {
        return false;
    }
    for (std::size_t i = 0; i < len; ++i) {
        const int hi = hex_nibble(hex[i * 2u]);
        const int lo = hex_nibble(hex[i * 2u + 1u]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        dst[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

bool is_valid_username(std::string_view name) noexcept {
    if (name.size() < 3u || name.size() > 20u) {
        return false;
    }
    for (char c : name) {
        const bool ok =
            (c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') ||
            c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

std::string lowercase_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            out.push_back(c);
        }
    }
    return out;
}

void secure_wipe(std::string& s) noexcept {
    if (!s.empty()) {
        volatile char* p = s.data();
        for (std::size_t i = 0; i < s.size(); ++i) {
            p[i] = '\0';
        }
    }
    s.clear();
}

}  // namespace edgecase::net
