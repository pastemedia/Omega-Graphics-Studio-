// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/history/recovery_journal.hpp"

#include "omega/foundation/hash.hpp"
#include "omega/foundation/json.hpp"

#include <fstream>
#include <span>

namespace omega::history {

namespace {
constexpr uint32_t kWalMagic = 0x4F4D574CU; // "OMWL"

void write_u32_le(std::ostream& os, uint32_t v) {
    const uint8_t b[4] = {static_cast<uint8_t>(v & 0xFFU),
                          static_cast<uint8_t>((v >> 8U) & 0xFFU),
                          static_cast<uint8_t>((v >> 16U) & 0xFFU),
                          static_cast<uint8_t>((v >> 24U) & 0xFFU)};
    os.write(reinterpret_cast<const char*>(b), 4);
}

bool read_u32_le(std::istream& is, uint32_t& out) {
    uint8_t b[4]{};
    if (!is.read(reinterpret_cast<char*>(b), 4)) {
        return false;
    }
    out = static_cast<uint32_t>(b[0]) | (static_cast<uint32_t>(b[1]) << 8U) |
          (static_cast<uint32_t>(b[2]) << 16U) | (static_cast<uint32_t>(b[3]) << 24U);
    return true;
}
} // namespace

RecoveryJournal::RecoveryJournal(std::filesystem::path wal_path) : path_(std::move(wal_path)) {}

Result<void> RecoveryJournal::append(const WalRecord& record) {
    if (path_.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(path_.parent_path(), ec);
    }

    JsonValue obj = JsonValue::make_object();
    obj["revision"] = record.revision;
    obj["command"] = record.command_name;
    obj["payload"] = record.payload_json;
    const std::string encoded = obj.dump();
    const uint32_t checksum =
        crc32(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(encoded.data()),
                                       encoded.size()));

    std::ofstream out(path_, std::ios::binary | std::ios::app);
    if (!out) {
        return Error{ErrorCode::IoError, "Failed to open WAL file for append"};
    }
    write_u32_le(out, kWalMagic);
    write_u32_le(out, static_cast<uint32_t>(encoded.size()));
    write_u32_le(out, checksum);
    out.write(encoded.data(), static_cast<std::streamsize>(encoded.size()));
    out.flush();
    if (!out) {
        return Error{ErrorCode::IoError, "Failed to flush WAL record"};
    }
    return {};
}

Result<std::vector<WalRecord>> RecoveryJournal::read_valid_records() const {
    std::vector<WalRecord> records;
    std::ifstream in(path_, std::ios::binary);
    if (!in) {
        return records;
    }

    while (true) {
        uint32_t magic = 0;
        uint32_t len = 0;
        uint32_t expected_crc = 0;
        if (!read_u32_le(in, magic)) {
            break; // clean EOF or partial header from crash
        }
        if (magic != kWalMagic || !read_u32_le(in, len) || !read_u32_le(in, expected_crc)) {
            break; // stop at first corrupted/truncated tail record
        }
        if (len > 64U * 1024U * 1024U) {
            break;
        }
        std::string payload(len, '\0');
        if (!in.read(payload.data(), static_cast<std::streamsize>(len))) {
            break;
        }
        const uint32_t actual_crc =
            crc32(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(payload.data()), len));
        if (actual_crc != expected_crc) {
            break;
        }
        auto parsed = JsonValue::parse(payload);
        if (!parsed || !parsed.value().is_object()) {
            break;
        }
        WalRecord rec;
        if (const auto* r = parsed.value().find("revision")) {
            rec.revision = r->as_uint64();
        }
        if (const auto* c = parsed.value().find("command"); c && c->is_string()) {
            rec.command_name = c->as_string();
        }
        if (const auto* p = parsed.value().find("payload"); p && p->is_string()) {
            rec.payload_json = p->as_string();
        }
        records.push_back(std::move(rec));
    }
    return records;
}

Result<void> RecoveryJournal::checkpoint_and_truncate() {
    std::error_code ec;
    std::filesystem::remove(path_, ec);
    if(ec)return Error{ErrorCode::IoError,"Could not clear the recovery journal"};
    return {};
}

} // namespace omega::history
