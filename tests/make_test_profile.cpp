// SPDX-License-Identifier: GPL-3.0-or-later
// Test-only Lab -> CMYK lookup table. Never distributed as a production profile.
#include <lcms2.h>

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    auto profile = cmsCreateProfilePlaceholder(nullptr);
    cmsSetProfileVersion(profile, 2.4);
    cmsSetDeviceClass(profile, cmsSigOutputClass);
    cmsSetColorSpace(profile, cmsSigCmykData);
    cmsSetPCS(profile, cmsSigLabData);
    auto pipeline = cmsPipelineAlloc(nullptr, 3, 4);
    auto lut = cmsStageAllocCLut16bit(nullptr, 3, 3, 4, nullptr);
    cmsStageSampleCLut16bit(lut, [](const cmsUInt16Number in[], cmsUInt16Number out[], void*) -> int {
        out[0] = in[1];
        out[1] = in[2];
        out[2] = 0;
        out[3] = static_cast<cmsUInt16Number>(65535 - in[0]);
        return 1;
    }, nullptr, 0);
    cmsPipelineInsertStage(pipeline, cmsAT_END, lut);
    auto name = cmsMLUalloc(nullptr, 1);
    cmsMLUsetASCII(name, "en", "US", "TEST ONLY");
    const bool ok = cmsWriteTag(profile, cmsSigProfileDescriptionTag, name) &&
                    cmsWriteTag(profile, cmsSigMediaWhitePointTag, cmsD50_XYZ()) &&
                    cmsWriteTag(profile, cmsSigBToA0Tag, pipeline) &&
                    cmsLinkTag(profile, cmsSigBToA1Tag, cmsSigBToA0Tag) &&
                    cmsSaveProfileToFile(profile, argv[1]);
    cmsMLUfree(name);
    cmsPipelineFree(pipeline);
    cmsCloseProfile(profile);
    return ok ? 0 : 1;
}
