// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/formats/zip_container.hpp"

#include "omega/foundation/hash.hpp"
#include "omega/foundation/uuid.hpp"

#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <fstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace omega::formats {

namespace {

constexpr uint32_t kSigLocalHeader = 0x04034B50U;
constexpr uint32_t kSigCentralDir = 0x02014B50U;
constexpr uint32_t kSigEndCentralDir = 0x06054B50U;

void put_u16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFU));
    buf.push_back(static_cast<uint8_t>((v >> 8U) & 0xFFU));
}

void put_u32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFU));
    buf.push_back(static_cast<uint8_t>((v >> 8U) & 0xFFU));
    buf.push_back(static_cast<uint8_t>((v >> 16U) & 0xFFU));
    buf.push_back(static_cast<uint8_t>((v >> 24U) & 0xFFU));
}

uint16_t get_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | static_cast<uint16_t>(p[1] << 8U);
}

uint32_t get_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8U) |
           (static_cast<uint32_t>(p[2]) << 16U) | (static_cast<uint32_t>(p[3]) << 24U);
}

Result<std::vector<uint8_t>> deflate_raw(std::span<const uint8_t> input) {
    z_stream zs{};
    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8,
                     Z_DEFAULT_STRATEGY) != Z_OK) {
        return Error{ErrorCode::WorkerFailure, "zlib deflateInit2 failed"};
    }
    std::vector<uint8_t> out(deflateBound(&zs, static_cast<uLong>(input.size())) + 16);
    zs.next_in = const_cast<Bytef*>(input.data());
    zs.avail_in = static_cast<uInt>(input.size());
    zs.next_out = out.data();
    zs.avail_out = static_cast<uInt>(out.size());
    const int ret = deflate(&zs, Z_FINISH);
    deflateEnd(&zs);
    if (ret != Z_STREAM_END) {
        return Error{ErrorCode::WorkerFailure, "zlib deflate failed"};
    }
    out.resize(zs.total_out);
    return out;
}

Result<std::vector<uint8_t>> inflate_raw_bounded(std::span<const uint8_t> input,
                                                 uint64_t expected_size, uint64_t max_bytes) {
    if (expected_size > max_bytes) {
        return Error{ErrorCode::ResourceLimit, "ZIP entry exceeds uncompressed size limit"};
    }
    z_stream zs{};
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
        return Error{ErrorCode::WorkerFailure, "zlib inflateInit2 failed"};
    }
    std::vector<uint8_t> out;
    out.reserve(static_cast<std::size_t>(std::min<uint64_t>(expected_size, 1024U * 1024U)));

    zs.next_in = const_cast<Bytef*>(input.data());
    zs.avail_in = static_cast<uInt>(input.size());

    uint8_t chunk[16384];
    int ret = Z_OK;
    while (ret == Z_OK) {
        zs.next_out = chunk;
        zs.avail_out = sizeof(chunk);
        ret = inflate(&zs, Z_NO_FLUSH);
        const std::size_t produced = sizeof(chunk) - zs.avail_out;
        if (out.size() + produced > max_bytes) {
            inflateEnd(&zs);
            return Error{ErrorCode::ResourceLimit,
                         "ZIP bomb protection triggered: decompressed stream exceeded limit"};
        }
        out.insert(out.end(), chunk, chunk + produced);
    }
    inflateEnd(&zs);
    if (ret != Z_STREAM_END) {
        return Error{ErrorCode::ParseError, "Corrupted deflate stream in ZIP archive"};
    }
    return out;
}

} // namespace

bool is_safe_archive_path(std::string_view entry_name) noexcept {
    if (entry_name.empty()) {
        return false;
    }
    if (entry_name.front() == '/' || entry_name.front() == '\\') {
        return false;
    }
    if (entry_name.size() >= 2 && std::isalpha(static_cast<unsigned char>(entry_name[0])) &&
        entry_name[1] == ':') {
        return false; // Windows drive prefix
    }
    for (char c : entry_name) {
        if (c == '\0' || c == '\\') {
            return false;
        }
    }
    // Check each path segment for "." or ".."
    std::size_t start = 0;
    while (start <= entry_name.size()) {
        const std::size_t slash = entry_name.find('/', start);
        const std::string_view seg =
            (slash == std::string_view::npos) ? entry_name.substr(start)
                                              : entry_name.substr(start, slash - start);
        if (seg == ".." || seg == "." || seg.empty()) {
            return false;
        }
        if (slash == std::string_view::npos) {
            break;
        }
        start = slash + 1;
    }
    return true;
}

Result<std::vector<uint8_t>> build_zip_bytes(
    const std::map<std::string, std::vector<uint8_t>>& entries) {
    struct CdRecord {
        std::string name;
        uint32_t crc = 0;
        uint32_t comp_size = 0;
        uint32_t uncomp_size = 0;
        uint32_t local_offset = 0;
        uint16_t method = 8;
    };

    std::vector<uint8_t> archive;
    // This writer emits classic ZIP records. Refuse values that require
    // ZIP64 instead of truncating a length, offset or file count.
    if(entries.size()>65535)return Error{ErrorCode::ResourceLimit,"Too many files for ZIP"};
    uint64_t directory_size=22;
    std::vector<CdRecord> cd;
    cd.reserve(entries.size());

    for (const auto& [name, data] : entries) {
        if (!is_safe_archive_path(name)) {
            return Error{ErrorCode::SecurityViolation, "Unsafe archive entry path: " + name};
        }
        if(name.size()>65535||data.size()>UINT32_MAX)
            return Error{ErrorCode::ResourceLimit,"ZIP member exceeds format limits"};
        const uint32_t crc = crc32(data);
        auto compressed = deflate_raw(data);
        if (!compressed) {
            return compressed.error();
        }
        const uint16_t method =
            (compressed.value().size() < data.size()) ? static_cast<uint16_t>(8) : static_cast<uint16_t>(0);
        const std::vector<uint8_t>& payload =
            (method == 8) ? compressed.value() : data;

        directory_size+=46+name.size();
        if(directory_size+archive.size()+30+name.size()+payload.size()>UINT32_MAX)
            return Error{ErrorCode::ResourceLimit,"Archive requires ZIP64"};
        const uint32_t offset = static_cast<uint32_t>(archive.size());
        put_u32(archive, kSigLocalHeader);
        put_u16(archive, 20); // version needed
        put_u16(archive, 0);  // flags
        put_u16(archive, method);
        put_u16(archive, 0);  // mod time
        put_u16(archive, 0);  // mod date
        put_u32(archive, crc);
        put_u32(archive, static_cast<uint32_t>(payload.size()));
        put_u32(archive, static_cast<uint32_t>(data.size()));
        put_u16(archive, static_cast<uint16_t>(name.size()));
        put_u16(archive, 0); // extra len
        archive.insert(archive.end(), name.begin(), name.end());
        archive.insert(archive.end(), payload.begin(), payload.end());

        cd.push_back(CdRecord{name, crc, static_cast<uint32_t>(payload.size()),
                              static_cast<uint32_t>(data.size()), offset, method});
    }

    const uint32_t cd_offset = static_cast<uint32_t>(archive.size());
    for (const auto& r : cd) {
        put_u32(archive, kSigCentralDir);
        put_u16(archive, 20); // version made by
        put_u16(archive, 20); // version needed
        put_u16(archive, 0);  // flags
        put_u16(archive, r.method);
        put_u16(archive, 0);  // time
        put_u16(archive, 0);  // date
        put_u32(archive, r.crc);
        put_u32(archive, r.comp_size);
        put_u32(archive, r.uncomp_size);
        put_u16(archive, static_cast<uint16_t>(r.name.size()));
        put_u16(archive, 0); // extra len
        put_u16(archive, 0); // comment len
        put_u16(archive, 0); // disk start
        put_u16(archive, 0); // internal attr
        put_u32(archive, 0); // external attr
        put_u32(archive, r.local_offset);
        archive.insert(archive.end(), r.name.begin(), r.name.end());
    }

    const uint32_t cd_size = static_cast<uint32_t>(archive.size()) - cd_offset;
    put_u32(archive, kSigEndCentralDir);
    put_u16(archive, 0);
    put_u16(archive, 0);
    put_u16(archive, static_cast<uint16_t>(cd.size()));
    put_u16(archive, static_cast<uint16_t>(cd.size()));
    put_u32(archive, cd_size);
    put_u32(archive, cd_offset);
    put_u16(archive, 0);

    return archive;
}

Result<std::map<std::string, std::vector<uint8_t>>> extract_zip_bytes(
    std::span<const uint8_t> archive_bytes, const ZipSecurityLimits& limits) {
    if (archive_bytes.size() < 22) {
        return Error{ErrorCode::ParseError, "ZIP archive too small"};
    }
    // Locate EOCD record (scan backwards up to 65557 bytes)
    std::size_t eocd = std::string::npos;
    const std::size_t min_pos =
        archive_bytes.size() > 65557 ? archive_bytes.size() - 65557 : 0;
    for (std::size_t i = archive_bytes.size() - 22 + 1; i-- > min_pos;) {
        if (get_u32(archive_bytes.data() + i) == kSigEndCentralDir) {
            eocd = i;
            break;
        }
    }
    if (eocd == std::string::npos) {
        return Error{ErrorCode::ParseError, "ZIP End-of-Central-Directory record not found"};
    }

    const uint16_t total_entries = get_u16(archive_bytes.data() + eocd + 10);
    const uint32_t cd_size = get_u32(archive_bytes.data() + eocd + 12);
    const uint32_t cd_offset = get_u32(archive_bytes.data() + eocd + 16);

    if (total_entries > limits.max_entries) {
        return Error{ErrorCode::ResourceLimit, "ZIP exceeds maximum entry count"};
    }
    if (static_cast<uint64_t>(cd_offset) + cd_size > archive_bytes.size()) {
        return Error{ErrorCode::ParseError, "ZIP Central Directory out of bounds"};
    }

    std::map<std::string, std::vector<uint8_t>> result;
    std::size_t pos = cd_offset;
    uint64_t total_uncompressed = 0;

    for (uint16_t i = 0; i < total_entries; ++i) {
        if (pos + 46 > archive_bytes.size() ||
            get_u32(archive_bytes.data() + pos) != kSigCentralDir) {
            return Error{ErrorCode::ParseError, "Invalid ZIP Central Directory entry"};
        }
        const uint16_t method = get_u16(archive_bytes.data() + pos + 10);
        const uint32_t expected_crc = get_u32(archive_bytes.data() + pos + 16);
        const uint32_t comp_size = get_u32(archive_bytes.data() + pos + 20);
        const uint32_t uncomp_size = get_u32(archive_bytes.data() + pos + 24);
        const uint16_t name_len = get_u16(archive_bytes.data() + pos + 28);
        const uint16_t extra_len = get_u16(archive_bytes.data() + pos + 30);
        const uint16_t comment_len = get_u16(archive_bytes.data() + pos + 32);
        const uint32_t ext_attr = get_u32(archive_bytes.data() + pos + 38);
        const uint32_t local_offset = get_u32(archive_bytes.data() + pos + 42);

        if (pos + 46 + name_len + extra_len + comment_len > archive_bytes.size()) {
            return Error{ErrorCode::ParseError, "Truncated ZIP Central Directory entry"};
        }
        const std::string name(reinterpret_cast<const char*>(archive_bytes.data() + pos + 46),
                               name_len);
        pos += 46U + static_cast<std::size_t>(name_len) + static_cast<std::size_t>(extra_len) +
               static_cast<std::size_t>(comment_len);

        // Reject Unix symlinks (mode 0120000 in upper 16 bits of external attributes)
        const uint32_t unix_mode = (ext_attr >> 16U) & 0xF000U;
        if (unix_mode == 0xA000U) {
            return Error{ErrorCode::SecurityViolation,
                         "Symlink entries are forbidden in ZIP archive: " + name};
        }
        if (!is_safe_archive_path(name)) {
            return Error{ErrorCode::SecurityViolation,
                         "Zip-Slip protection rejected entry path: " + name};
        }
        if (uncomp_size > limits.max_entry_uncompressed_bytes) {
            return Error{ErrorCode::ResourceLimit,
                         "ZIP entry exceeds uncompressed size quota: " + name};
        }

        if (static_cast<uint64_t>(local_offset) + 30 > archive_bytes.size() ||
            get_u32(archive_bytes.data() + local_offset) != kSigLocalHeader) {
            return Error{ErrorCode::ParseError, "Invalid ZIP local header for: " + name};
        }
        const uint16_t l_name_len = get_u16(archive_bytes.data() + local_offset + 26);
        const uint16_t l_extra_len = get_u16(archive_bytes.data() + local_offset + 28);
        const uint64_t data_offset = static_cast<uint64_t>(local_offset) + 30 + l_name_len + l_extra_len;
        if (data_offset + comp_size > archive_bytes.size()) {
            return Error{ErrorCode::ParseError, "Truncated ZIP entry payload: " + name};
        }
        const std::span<const uint8_t> comp_span(archive_bytes.data() + data_offset, comp_size);

        std::vector<uint8_t> payload;
        if (method == 0) {
            if (comp_size > limits.max_entry_uncompressed_bytes) {
                return Error{ErrorCode::ResourceLimit, "ZIP stored entry exceeds quota"};
            }
            payload.assign(comp_span.begin(), comp_span.end());
        } else if (method == 8) {
            const uint64_t remaining = limits.max_total_uncompressed_bytes > total_uncompressed
                                           ? limits.max_total_uncompressed_bytes - total_uncompressed
                                           : 0;
            const uint64_t cap = std::min(limits.max_entry_uncompressed_bytes, remaining);
            auto inflated = inflate_raw_bounded(comp_span, uncomp_size, cap);
            if (!inflated) {
                return inflated.error();
            }
            payload = std::move(inflated.value());
        } else {
            return Error{ErrorCode::Unsupported, "Unsupported ZIP compression method"};
        }

        total_uncompressed += payload.size();
        if (total_uncompressed > limits.max_total_uncompressed_bytes) {
            return Error{ErrorCode::ResourceLimit, "ZIP total uncompressed size limit exceeded"};
        }

        const uint32_t actual_crc = crc32(payload);
        if (actual_crc != expected_crc) {
            return Error{ErrorCode::IntegrityError, "ZIP CRC32 mismatch on entry: " + name};
        }
        result.emplace(name, std::move(payload));
    }

    return result;
}

Result<void> atomic_write_file(const std::filesystem::path& target,
                               std::span<const uint8_t> bytes) {
    if (target.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(target.parent_path(), ec);
    }
    const std::string nonce = uuid_to_string(generate_uuid_v4());
    auto tmp = target;
    tmp += ".tmp." + nonce;

    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return Error{ErrorCode::IoError, "Failed to open temporary file for atomic save"};
        }
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (!out) {
            std::error_code ec;
            std::filesystem::remove(tmp, ec);
            return Error{ErrorCode::IoError, "Failed to write temporary file"};
        }
    }

#ifdef _WIN32
    const std::wstring w_tmp = tmp.wstring();
    const std::wstring w_target = target.wstring();
    HANDLE h = CreateFileW(w_tmp.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    const bool flushed = h != INVALID_HANDLE_VALUE && FlushFileBuffers(h);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    if (!flushed) {
        DeleteFileW(w_tmp.c_str());
        return Error{ErrorCode::IoError, "Could not flush temporary file. Check free space."};
    }
    if (std::filesystem::exists(target)) {
        if (!ReplaceFileW(w_target.c_str(), w_tmp.c_str(), nullptr, 0, nullptr, nullptr)) {
            DeleteFileW(w_tmp.c_str());
            return Error{ErrorCode::IoError, "ReplaceFileW failed during atomic save"};
        }
    } else {
        if (!MoveFileExW(w_tmp.c_str(), w_target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(w_tmp.c_str());
            return Error{ErrorCode::IoError, "MoveFileExW failed during atomic save"};
        }
    }
#else
    const int fd = ::open(tmp.c_str(), O_RDONLY);
    const bool flushed = fd >= 0 && ::fsync(fd) == 0;
    if (fd >= 0) ::close(fd);
    std::error_code ec;
    if (!flushed) {
        std::filesystem::remove(tmp, ec);
        return Error{ErrorCode::IoError, "Could not flush temporary file. Check free space."};
    }
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        const auto reason = ec.message();
        std::filesystem::remove(tmp, ec);
        return Error{ErrorCode::IoError, "Atomic rename failed: " + reason};
    }
#endif
    return {};
}

} // namespace omega::formats
