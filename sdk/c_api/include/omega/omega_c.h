/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OMEGA_C_H
#define OMEGA_C_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
  #if defined(OMEGA_SDK_BUILD_SHARED)
    #define OMEGA_C_API __declspec(dllexport)
  #else
    #define OMEGA_C_API __declspec(dllimport)
  #endif
#else
  #define OMEGA_C_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define OMEGA_C_API_VERSION 1u

typedef enum omega_status_t {
    OMEGA_STATUS_OK = 0,
    OMEGA_STATUS_INVALID_ARGUMENT = 1,
    OMEGA_STATUS_IO_ERROR = 2,
    OMEGA_STATUS_PARSE_ERROR = 3,
    OMEGA_STATUS_SECURITY_VIOLATION = 4,
    OMEGA_STATUS_UNSUPPORTED = 5,
    OMEGA_STATUS_INTERNAL_ERROR = 6
} omega_status_t;

typedef struct omega_doc_t omega_doc_t;

typedef struct omega_doc_create_info_t {
    uint32_t struct_size;
    const char* title;
    int64_t width_px;
    int64_t height_px;
    double dpi_x;
    double dpi_y;
} omega_doc_create_info_t;

OMEGA_C_API uint32_t omega_c_api_version(void);
OMEGA_C_API const char* omega_c_last_error(void);

OMEGA_C_API omega_status_t omega_doc_create(const omega_doc_create_info_t* info,
                                            omega_doc_t** out_doc);
OMEGA_C_API omega_status_t omega_doc_open_ogd(const char* path_utf8, omega_doc_t** out_doc);
OMEGA_C_API omega_status_t omega_doc_save_ogd(const omega_doc_t* doc, const char* path_utf8);
OMEGA_C_API void omega_doc_destroy(omega_doc_t* doc);

OMEGA_C_API size_t omega_doc_layer_count(const omega_doc_t* doc);
OMEGA_C_API omega_status_t omega_doc_add_fill_layer(omega_doc_t* doc, const char* name,
                                                    float r, float g, float b, float a);
OMEGA_C_API omega_status_t omega_doc_add_raster_rect(omega_doc_t* doc, const char* name,
                                                     int32_t x, int32_t y, int32_t w, int32_t h,
                                                     uint8_t r, uint8_t g, uint8_t b, uint8_t a);

OMEGA_C_API omega_status_t omega_doc_export(const omega_doc_t* doc, const char* format_name,
                                            const char* path_utf8);
OMEGA_C_API omega_status_t omega_doc_export_profiled(const omega_doc_t* doc, const char* format_name,
                                                     const char* path_utf8, const char* profile_utf8);
OMEGA_C_API omega_status_t omega_doc_preflight_json(const omega_doc_t* doc, char* out_buf,
                                                    size_t out_cap, size_t* out_len);

#ifdef __cplusplus
}
#endif

#endif /* OMEGA_C_H */
