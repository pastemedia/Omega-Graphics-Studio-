// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/color/color_manager.hpp"

#include <lcms2.h>
#include <algorithm>
#include <array>
#include <memory>
#include <span>

namespace omega::prepress::detail {

// The bytes used to create the transform must also be the bytes embedded in the PDF.
class PressProfile {
    using Profile = std::unique_ptr<void, decltype(&cmsCloseProfile)>;
    Profile output_{nullptr, cmsCloseProfile};
    std::unique_ptr<void, decltype(&cmsDeleteTransform)> transform_{nullptr, cmsDeleteTransform};

public:
    static constexpr size_t max_size = 32U * 1024U * 1024U;

    bool open(std::span<const uint8_t> bytes) {
        if (bytes.size() < 132 || bytes.size() > max_size) return false;
        const auto size = (uint32_t(bytes[0]) << 24) | (uint32_t(bytes[1]) << 16) |
                          (uint32_t(bytes[2]) << 8) | bytes[3];
        if (size != bytes.size()) return false;
        output_.reset(cmsOpenProfileFromMem(bytes.data(), size));
        if (!output_ || cmsGetDeviceClass(output_.get()) != cmsSigOutputClass ||
            cmsGetColorSpace(output_.get()) != cmsSigCmykData ||
            !cmsIsIntentSupported(output_.get(), INTENT_RELATIVE_COLORIMETRIC, LCMS_USED_AS_OUTPUT))
            return false;
        Profile rgb(cmsCreate_sRGBProfile(), cmsCloseProfile);
        if (!rgb) return false;
        transform_.reset(cmsCreateTransform(rgb.get(), TYPE_RGB_8, output_.get(), TYPE_CMYK_8,
                                             INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_BLACKPOINTCOMPENSATION));
        return bool(transform_);
    }

    std::string description() const {
        char name[256]{};
        cmsGetProfileInfoASCII(output_.get(), cmsInfoDescription, "en", "US", name, sizeof(name));
        name[sizeof(name)-1] = 0;
        return name[0] ? name : "Custom CMYK output";
    }

    void convert(const uint8_t* rgb, uint8_t* cmyk, uint32_t count) const {
        cmsDoTransform(transform_.get(), rgb, cmyk, count);
    }

    color::CmykColor convert(doc::ColorRgba pixel) const {
        auto channel = [](float x) { return static_cast<uint8_t>(std::clamp(x, 0.f, 1.f) * 255.f + 0.5f); };
        uint8_t rgb[]{channel(pixel.r), channel(pixel.g), channel(pixel.b)};
        uint8_t ink[4]{};
        convert(rgb, ink, 1);
        return {ink[0]/255., ink[1]/255., ink[2]/255., ink[3]/255.};
    }
};
} // namespace omega::prepress::detail
