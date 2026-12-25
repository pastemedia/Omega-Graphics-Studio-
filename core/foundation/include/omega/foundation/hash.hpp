// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace omega {

std::array<uint8_t, 32> sha256_bytes(std::span<const uint8_t> data);
std::string sha256_hex(std::span<const uint8_t> data);
std::string sha256_hex(std::string_view text);

uint32_t crc32(std::span<const uint8_t> data, uint32_t initial = 0);

} // namespace omega
