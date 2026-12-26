// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/omega_c.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace omega::sdk {

class Document {
public:
    Document() = default;
    ~Document() { reset(); }

    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;

    Document(Document&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
    Document& operator=(Document&& other) noexcept {
        if (this != &other) {
            reset();
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }

    void reset() noexcept {
        if (handle_) {
            omega_doc_destroy(handle_);
            handle_ = nullptr;
        }
    }

    [[nodiscard]] static std::optional<Document> create(const std::string& title, int64_t w,
                                                        int64_t h, double dpi = 300.0) {
        omega_doc_create_info_t info{};
        info.struct_size = static_cast<uint32_t>(sizeof(info));
        info.title = title.c_str();
        info.width_px = w;
        info.height_px = h;
        info.dpi_x = dpi;
        info.dpi_y = dpi;
        omega_doc_t* hnd = nullptr;
        if (omega_doc_create(&info, &hnd) != OMEGA_STATUS_OK || !hnd) {
            return std::nullopt;
        }
        Document d;
        d.handle_ = hnd;
        return d;
    }

    [[nodiscard]] static std::optional<Document> open_ogd(const std::string& path) {
        omega_doc_t* hnd = nullptr;
        if (omega_doc_open_ogd(path.c_str(), &hnd) != OMEGA_STATUS_OK || !hnd) {
            return std::nullopt;
        }
        Document d;
        d.handle_ = hnd;
        return d;
    }

    [[nodiscard]] bool valid() const noexcept { return handle_ != nullptr; }
    [[nodiscard]] std::size_t layer_count() const noexcept { return omega_doc_layer_count(handle_); }

    bool add_fill_layer(const std::string& name, float r, float g, float b, float a = 1.0f) {
        return omega_doc_add_fill_layer(handle_, name.c_str(), r, g, b, a) == OMEGA_STATUS_OK;
    }

    bool add_raster_rect(const std::string& name, int32_t x, int32_t y, int32_t w, int32_t h,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
        return omega_doc_add_raster_rect(handle_, name.c_str(), x, y, w, h, r, g, b, a) ==
               OMEGA_STATUS_OK;
    }

    bool save_ogd(const std::string& path) const {
        return omega_doc_save_ogd(handle_, path.c_str()) == OMEGA_STATUS_OK;
    }

    bool export_to(const std::string& format, const std::string& path) const {
        return omega_doc_export(handle_, format.c_str(), path.c_str()) == OMEGA_STATUS_OK;
    }

    bool export_to(const std::string& format, const std::string& path, const std::string& profile) const {
        return omega_doc_export_profiled(handle_, format.c_str(), path.c_str(), profile.c_str()) == OMEGA_STATUS_OK;
    }

    [[nodiscard]] std::string preflight_json() const {
        std::size_t len = 0;
        (void)omega_doc_preflight_json(handle_, nullptr, 0, &len);
        std::string buf(len + 1U, '\0');
        (void)omega_doc_preflight_json(handle_, buf.data(), buf.size(), &len);
        buf.resize(len);
        return buf;
    }

private:
    omega_doc_t* handle_ = nullptr;
};

} // namespace omega::sdk
