// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum OmegaTraceMode {
    OMEGA_TRACE_COLOR = 0,
    OMEGA_TRACE_BINARY = 1,
} OmegaTraceMode;

typedef enum OmegaTracePreset {
    OMEGA_PRESET_LOGO = 0,
    OMEGA_PRESET_LINE_ART = 1,
    OMEGA_PRESET_FLAT_ILLUSTRATION = 2,
    OMEGA_PRESET_PHOTO_STYLIZATION = 3,
} OmegaTracePreset;

typedef struct OmegaVTracerConfig {
    uint32_t mode;
    uint32_t preset;
    uint32_t color_precision;      /* 1..8 bits per channel */
    uint32_t speckle_filter_area;  /* min pixel area to retain */
    uint32_t max_node_warning;     /* complexity warning threshold */
} OmegaVTracerConfig;

typedef struct OmegaVTracerResult {
    char* svg_utf8;
    uint32_t path_count;
    uint32_t node_count;
    uint8_t complexity_warning;
    int32_t status_code;           /* 0 = ok, non-zero = error */
} OmegaVTracerResult;

int32_t omega_vtracer_trace_rgba(const uint8_t* rgba,
                                 uint32_t width,
                                 uint32_t height,
                                 const OmegaVTracerConfig* config,
                                 OmegaVTracerResult* out_result);

void omega_vtracer_free_result(OmegaVTracerResult* result);

#ifdef __cplusplus
}
#endif
