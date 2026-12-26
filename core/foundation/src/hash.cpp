// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/foundation/hash.hpp"
#include <zlib.h>
#include <limits>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#elif defined(OMEGA_USE_EVP)
#include <openssl/evp.h>
#endif

#include <cstring>

namespace omega {

namespace {

inline uint32_t rotr(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32U - n));
}

constexpr uint32_t kSha256K[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U,
    0xab1c5ed5U, 0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU,
    0x9bdc06a7U, 0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU,
    0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U, 0xa2bfe8a1U, 0xa81a664bU,
    0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U,
    0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U,
    0xc67178f2U};

class Sha256 {
public:
    void update(const uint8_t* data, std::size_t len) {
        for (std::size_t i = 0; i < len; ++i) {
            buffer_[buf_len_++] = data[i];
            if (buf_len_ == 64) {
                compress(buffer_);
                bit_len_ += 512;
                buf_len_ = 0;
            }
        }
    }

    std::array<uint8_t, 32> finish() {
        uint64_t total_bits = bit_len_ + static_cast<uint64_t>(buf_len_) * 8ULL;
        buffer_[buf_len_++] = 0x80U;
        if (buf_len_ > 56) {
            while (buf_len_ < 64) {
                buffer_[buf_len_++] = 0;
            }
            compress(buffer_);
            buf_len_ = 0;
        }
        while (buf_len_ < 56) {
            buffer_[buf_len_++] = 0;
        }
        for (int i = 7; i >= 0; --i) {
            buffer_[buf_len_++] = static_cast<uint8_t>((total_bits >> (i * 8)) & 0xFFU);
        }
        compress(buffer_);

        std::array<uint8_t, 32> digest{};
        for (std::size_t i = 0; i < 8; ++i) {
            digest[i * 4 + 0] = static_cast<uint8_t>((state_[i] >> 24U) & 0xFFU);
            digest[i * 4 + 1] = static_cast<uint8_t>((state_[i] >> 16U) & 0xFFU);
            digest[i * 4 + 2] = static_cast<uint8_t>((state_[i] >> 8U) & 0xFFU);
            digest[i * 4 + 3] = static_cast<uint8_t>(state_[i] & 0xFFU);
        }
        return digest;
    }

private:
    void compress(const uint8_t block[64]) {
        uint32_t w[64]{};
        for (std::size_t i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4 + 0]) << 24U) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16U) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8U) |
                   static_cast<uint32_t>(block[i * 4 + 3]);
        }
        for (std::size_t i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3U);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10U);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = state_[0];
        uint32_t b = state_[1];
        uint32_t c = state_[2];
        uint32_t d = state_[3];
        uint32_t e = state_[4];
        uint32_t f = state_[5];
        uint32_t g = state_[6];
        uint32_t h = state_[7];

        for (std::size_t i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t temp1 = h + S1 + ch + kSha256K[i] + w[i];
            const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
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

        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
    }

    uint32_t state_[8] = {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
                          0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
    uint8_t buffer_[64]{};
    std::size_t buf_len_ = 0;
    uint64_t bit_len_ = 0;
};

} // namespace

std::array<uint8_t, 32> sha256_bytes(std::span<const uint8_t> data) {
    // Keep the portable implementation for small inputs and unavailable providers.
    if (data.size() >= 4096) {
#if defined(_WIN32)
        if (data.size() <= (std::numeric_limits<ULONG>::max)()) {
            BCRYPT_ALG_HANDLE algorithm = nullptr;
            if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
                std::array<uint8_t, 32> digest{};
                const auto status = BCryptHash(algorithm, nullptr, 0, const_cast<PUCHAR>(data.data()),
                    static_cast<ULONG>(data.size()), digest.data(), static_cast<ULONG>(digest.size()));
                BCryptCloseAlgorithmProvider(algorithm, 0);
                if (status == 0) return digest;
            }
        }
#elif defined(OMEGA_USE_EVP)
        std::array<uint8_t, 32> digest{};
        unsigned int size = 0;
        if (EVP_Digest(data.data(), data.size(), digest.data(), &size, EVP_sha256(), nullptr) == 1 &&
            size == digest.size()) return digest;
#endif
    }
    Sha256 hasher;
    hasher.update(data.data(), data.size());
    return hasher.finish();
}

std::string sha256_hex(std::span<const uint8_t> data) {
    static constexpr char kHex[] = "0123456789abcdef";
    const auto digest = sha256_bytes(data);
    std::string out;
    out.reserve(64);
    for (uint8_t b : digest) {
        out.push_back(kHex[(b >> 4U) & 0x0FU]);
        out.push_back(kHex[b & 0x0FU]);
    }
    return out;
}

std::string sha256_hex(std::string_view text) {
    return sha256_hex(
        std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
}

uint32_t crc32(std::span<const uint8_t> data, uint32_t initial) {
    if (data.empty()) return initial;
    return static_cast<uint32_t>(::crc32_z(initial, data.data(), data.size()));
}

} // namespace omega
