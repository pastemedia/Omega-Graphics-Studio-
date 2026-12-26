# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.25)

project(OmegaGraphicsStudio
    VERSION 1.0.0
    DESCRIPTION "Offline-first desktop raster-vector graphics editor"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(WIN32)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

option(OMEGA_BUILD_TESTS "Build Omega Graphics Studio unit, integration, and benchmark tests" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
include(CompilerWarnings)
include(Dependencies)
find_package(qpdf CONFIG REQUIRED)
find_package(EXPAT REQUIRED)
if(NOT OMEGA_HAS_LCMS2)
    message(FATAL_ERROR "LittleCMS 2 is required for press profile validation and conversion")
endif()
include(RustBridge)

# 1. Foundation (zero GUI dependencies)
add_library(omega_foundation STATIC
    core/foundation/src/uuid.cpp
    core/foundation/src/geometry.cpp
    core/foundation/src/hash.cpp
    core/foundation/src/json.cpp
)
target_include_directories(omega_foundation PUBLIC core/foundation/include)
omega_apply_warnings(omega_foundation)
target_link_libraries(omega_foundation PRIVATE ZLIB::ZLIB)
if(WIN32)
    target_link_libraries(omega_foundation PRIVATE bcrypt)
elseif(UNIX)
    find_package(OpenSSL QUIET COMPONENTS Crypto)
    if(TARGET OpenSSL::Crypto)
        target_compile_definitions(omega_foundation PRIVATE OMEGA_USE_EVP)
        target_link_libraries(omega_foundation PRIVATE OpenSSL::Crypto)
    endif()
endif()

# 2. Document Core
add_library(omega_document STATIC
    core/document/src/tile_buffer.cpp
    core/document/src/tile_cache.cpp
    core/document/src/document.cpp
)
target_include_directories(omega_document PUBLIC core/document/include)
target_link_libraries(omega_document PUBLIC omega_foundation ZLIB::ZLIB)
omega_apply_warnings(omega_document)

# 3. Color Management (LittleCMS 2 or CIE XYZ D65 fallback)
add_library(omega_color STATIC
    color-management/src/color_manager.cpp
)
target_include_directories(omega_color
    PUBLIC color-management/include
    PRIVATE engines/render_api/include typography/include
)
target_link_libraries(omega_color PUBLIC omega_foundation omega_document)
if(OMEGA_HAS_LCMS2)
    target_compile_definitions(omega_color PUBLIC OMEGA_HAS_LCMS2=1)
    if(TARGET PkgConfig::LCMS2)
        target_link_libraries(omega_color PUBLIC PkgConfig::LCMS2)
    elseif(TARGET lcms2::lcms2)
        target_link_libraries(omega_color PUBLIC lcms2::lcms2)
    elseif(TARGET LCMS2::LCMS2)
        target_link_libraries(omega_color PUBLIC LCMS2::LCMS2)
    else()
        target_link_libraries(omega_color PUBLIC lcms2)
    endif()
endif()
omega_apply_warnings(omega_color)

# 4. Commands & History / WAL Recovery
add_library(omega_commands STATIC
    core/commands/src/commands.cpp
)
target_include_directories(omega_commands PUBLIC core/commands/include)
target_link_libraries(omega_commands PUBLIC omega_document)
omega_apply_warnings(omega_commands)

add_library(omega_history STATIC
    core/history/src/undo_stack.cpp
    core/history/src/recovery_journal.cpp
)
target_include_directories(omega_history PUBLIC core/history/include)
target_link_libraries(omega_history PUBLIC omega_commands)
omega_apply_warnings(omega_history)

# 4b. Typography (FreeType + optional HarfBuzz/ICU + layout & fallback)
set(font_dir "${CMAKE_CURRENT_SOURCE_DIR}/typography/fonts")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_fonts.cpp"
    COMMAND ${CMAKE_COMMAND} "-DDIR=${font_dir}" "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/bundled_fonts.cpp"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleFonts.cmake"
    DEPENDS cmake/BundleFonts.cmake typography/fonts/OFL.txt
        typography/fonts/NotoSansMeeteiMayek-Regular.ttf
        typography/fonts/NotoSansBengali-Regular.ttf
        typography/fonts/NotoSansDevanagari-Regular.ttf
    VERBATIM)
add_library(omega_typography STATIC
    "${CMAKE_CURRENT_BINARY_DIR}/bundled_fonts.cpp"
    typography/src/text_shaper.cpp
    typography/src/font_fallback.cpp
    typography/src/text_layout.cpp
)
target_include_directories(omega_typography PUBLIC typography/include)
target_link_libraries(omega_typography PUBLIC omega_foundation omega_document omega_commands omega_history Freetype::Freetype)
if(OMEGA_HAS_HARFBUZZ)
    target_compile_definitions(omega_typography PUBLIC OMEGA_HAS_HARFBUZZ=1)
    if(TARGET PkgConfig::HARFBUZZ)
        target_link_libraries(omega_typography PRIVATE PkgConfig::HARFBUZZ)
    elseif(TARGET harfbuzz::harfbuzz)
        target_link_libraries(omega_typography PRIVATE harfbuzz::harfbuzz)
    else()
        target_link_libraries(omega_typography PRIVATE harfbuzz)
    endif()
endif()
if(OMEGA_HAS_ICU)
    target_compile_definitions(omega_typography PUBLIC OMEGA_HAS_ICU=1)
    target_link_libraries(omega_typography PRIVATE ICU::uc)
endif()
omega_apply_warnings(omega_typography)

# 5. Canvas Viewport Controller & Snapping
add_library(omega_canvas STATIC
    core/canvas/src/viewport.cpp
    core/canvas/src/snapping.cpp
)
target_include_directories(omega_canvas PUBLIC core/canvas/include)
target_link_libraries(omega_canvas PUBLIC omega_document)
omega_apply_warnings(omega_canvas)

# 5b. Transform & Crop Tools
add_library(omega_tools_transform STATIC
    tools/transform/src/transform_tool.cpp
    tools/transform/src/crop_tool.cpp
    tools/transform/src/smart_object_and_warp.cpp
)
target_include_directories(omega_tools_transform PUBLIC tools/transform/include)
target_link_libraries(omega_tools_transform PUBLIC omega_document omega_commands omega_history omega_canvas)
omega_apply_warnings(omega_tools_transform)

# 5b2. Selection & Raster Brush Engines
add_library(omega_tools_selection STATIC
    tools/selection/src/selection_engine.cpp
)
target_include_directories(omega_tools_selection PUBLIC tools/selection/include)
target_link_libraries(omega_tools_selection PUBLIC omega_document)
omega_apply_warnings(omega_tools_selection)

add_library(omega_tools_raster STATIC
    tools/raster/src/brush_engine.cpp
    tools/raster/src/retouch_engine.cpp
)
target_include_directories(omega_tools_raster PUBLIC tools/raster/include)
target_link_libraries(omega_tools_raster PUBLIC omega_document omega_commands omega_history omega_tools_selection)
omega_apply_warnings(omega_tools_raster)

add_library(omega_tools_vector STATIC
    tools/vector/src/vector_shapes.cpp
    tools/vector/src/pen_node_editor.cpp
    tools/vector/src/vector_arrange.cpp
    tools/vector/src/boolean_ops.cpp
)
target_include_directories(omega_tools_vector PUBLIC tools/vector/include)
target_link_libraries(omega_tools_vector PUBLIC omega_document omega_commands omega_history)
omega_apply_warnings(omega_tools_vector)

# 5c. SQLite Settings Store
add_library(omega_settings STATIC
    core/settings/src/settings_store.cpp
)
target_include_directories(omega_settings PUBLIC core/settings/include)
target_link_libraries(omega_settings PUBLIC omega_foundation SQLite::SQLite3)
omega_apply_warnings(omega_settings)

# 6. Render Abstraction & Backends
add_library(omega_render_api INTERFACE)
target_include_directories(omega_render_api INTERFACE engines/render_api/include)
target_link_libraries(omega_render_api INTERFACE omega_document omega_typography)

add_library(omega_render_software STATIC
    engines/software/src/software_backend.cpp
)
target_include_directories(omega_render_software PUBLIC engines/software/include)
target_link_libraries(omega_render_software PUBLIC omega_render_api)
omega_apply_warnings(omega_render_software)

if(OMEGA_HAS_QT6_GUI)
    add_library(omega_render_qpainter STATIC
        engines/qpainter/src/qpainter_backend.cpp
    )
    target_include_directories(omega_render_qpainter PUBLIC engines/qpainter/include)
    target_link_libraries(omega_render_qpainter PUBLIC omega_render_api Qt6::Gui)
    omega_apply_warnings(omega_render_qpainter)
endif()

if(OMEGA_HAS_SKIA)
    add_library(omega_render_skia STATIC
        engines/skia/src/skia_backend.cpp
    )
    target_include_directories(omega_render_skia PUBLIC engines/skia/include)
    if(TARGET unofficial::skia::skia)
        target_link_libraries(omega_render_skia PUBLIC omega_render_api unofficial::skia::skia)
    else()
        target_link_libraries(omega_render_skia PUBLIC omega_render_api skia)
    endif()
    omega_apply_warnings(omega_render_skia)
endif()

# 7. Tiled Compositor
add_library(omega_compositor STATIC
    core/compositor/src/tile_pyramid.cpp
    core/compositor/src/adjustments.cpp
    core/compositor/src/develop_pipeline.cpp
    core/compositor/src/compositor.cpp
)
target_include_directories(omega_compositor PUBLIC core/compositor/include)
target_link_libraries(omega_compositor PUBLIC omega_document omega_canvas omega_color omega_render_api omega_render_software omega_typography)
omega_apply_warnings(omega_compositor)

# 7b. Prepress (Print Presets, Preflight Engine, Native PDF/X-4 Writer)
add_library(omega_prepress STATIC
    prepress/src/print_presets.cpp
    prepress/src/preflight.cpp
    prepress/src/cmyk_separations.cpp
    prepress/src/pdf_writer.cpp
    prepress/src/pdf_validation.cpp
)
target_include_directories(omega_prepress PUBLIC prepress/include)
target_link_libraries(omega_prepress PUBLIC omega_foundation omega_document omega_color omega_typography omega_compositor omega_render_software ZLIB::ZLIB)
target_link_libraries(omega_prepress PRIVATE qpdf::libqpdf EXPAT::EXPAT)
omega_apply_warnings(omega_prepress)

# 8. Formats (.ogd ZIP container, PNG/BMP/TIFF codecs, SVG sanitizer, PSD/ORA interop, unified exporter)
add_library(omega_formats STATIC
    formats/src/png_codec.cpp
    formats/src/bmp_codec.cpp
    formats/src/tiff_codec.cpp
    formats/src/jpeg_webp_codec.cpp
    formats/src/zip_container.cpp
    formats/src/svg_sanitizer.cpp
    formats/src/ogd_format.cpp
    formats/src/psd_format.cpp
    formats/src/ora_format.cpp
    formats/src/document_exporter.cpp
)
target_include_directories(omega_formats PUBLIC formats/include)
target_compile_definitions(omega_formats PRIVATE OMEGA_APP_VERSION="${PROJECT_VERSION}")
target_link_libraries(omega_formats PUBLIC omega_document omega_color omega_compositor omega_prepress omega_render_software PNG::PNG ZLIB::ZLIB)
if(OMEGA_HAS_JPEG)
    target_compile_definitions(omega_formats PUBLIC OMEGA_HAS_JPEG=1)
    target_link_libraries(omega_formats PRIVATE JPEG::JPEG)
endif()
if(OMEGA_HAS_WEBP)
    target_compile_definitions(omega_formats PUBLIC OMEGA_HAS_WEBP=1)
    if(TARGET PkgConfig::WEBP)
        target_link_libraries(omega_formats PRIVATE PkgConfig::WEBP)
    elseif(TARGET WebP::webp)
        target_link_libraries(omega_formats PRIVATE WebP::webp)
    else()
        target_link_libraries(omega_formats PRIVATE webp)
    endif()
endif()
omega_apply_warnings(omega_formats)

# 8b. Session Recovery Manager (WAL + checkpoint .ogd)
add_library(omega_recovery STATIC
    core/recovery/src/session_recovery.cpp
)
target_include_directories(omega_recovery PUBLIC core/recovery/include)
target_link_libraries(omega_recovery PUBLIC omega_history omega_formats)
omega_apply_warnings(omega_recovery)

# 9. Worker Protocol & Engine Adapters
add_library(omega_workers STATIC
    engines/protocol/src/worker_protocol.cpp
    engines/protocol/src/process_runner.cpp
    engines/vtracer/src/vtracer_adapter.cpp
    engines/vtracer/src/trace_studio.cpp
    engines/gegl/src/gegl_gimp_adapter.cpp
    engines/inkscape/src/inkscape_adapter.cpp
)
target_include_directories(omega_workers PUBLIC
    engines/protocol/include
    engines/vtracer/include
    engines/gegl/include
    engines/inkscape/include
)
target_link_libraries(omega_workers PUBLIC
    omega_foundation
    omega_document
    omega_commands
    omega_history
    omega_formats
    omega_tools_vector
    omega_vtracer_rs
)
if(OMEGA_HAS_GEGL)
    target_compile_definitions(omega_workers PUBLIC OMEGA_HAS_GEGL=1)
    target_link_libraries(omega_workers PRIVATE PkgConfig::GEGL)
endif()
omega_apply_warnings(omega_workers)

# 9b. Isolated Plugin Host & Optional Offline AI Model Manager
add_library(omega_plugins STATIC
    plugins/src/plugin_host.cpp
)
target_include_directories(omega_plugins PUBLIC plugins/include)
target_link_libraries(omega_plugins PUBLIC omega_foundation omega_document omega_workers)
omega_apply_warnings(omega_plugins)

add_library(omega_ai STATIC
    ai/src/model_manager.cpp
)
target_include_directories(omega_ai PUBLIC ai/include)
target_link_libraries(omega_ai PUBLIC omega_foundation omega_document)
omega_apply_warnings(omega_ai)

# 9c. Omega Graphics SDK (Stabilized C99 Shared Library + C++20 RAII Facade)
add_library(omega_sdk_c SHARED
    sdk/c_api/src/omega_c.cpp
)
target_include_directories(omega_sdk_c PUBLIC sdk/c_api/include)
target_compile_definitions(omega_sdk_c PRIVATE OMEGA_SDK_BUILD_SHARED=1)
target_link_libraries(omega_sdk_c PRIVATE
    omega_foundation
    omega_document
    omega_commands
    omega_history
    omega_compositor
    omega_prepress
    omega_formats
)
omega_apply_warnings(omega_sdk_c)

add_library(omega_sdk_cpp INTERFACE)
target_include_directories(omega_sdk_cpp INTERFACE sdk/cpp/include)
target_link_libraries(omega_sdk_cpp INTERFACE omega_sdk_c)

# 10. Headless CLI
add_executable(omega-cli sdk/cli/main.cpp)
target_link_libraries(omega-cli PRIVATE
    omega_history
    omega_compositor
    omega_render_software
    omega_formats
    omega_workers
    omega_tools_transform
    omega_settings
    omega_recovery
)
omega_apply_warnings(omega-cli)

# 11. Desktop Shell (Qt 6 Widgets, built when available)
if(OMEGA_HAS_QT6_WIDGETS)
    set(CMAKE_AUTOMOC ON)
    add_executable(omega-desktop
        apps/desktop/main.cpp
        apps/desktop/src/theme_manager.cpp
        apps/desktop/src/studio_icons.cpp
        apps/desktop/src/studio_widgets.cpp
        apps/desktop/src/studio_art.cpp
        apps/desktop/src/creative_library.cpp
        apps/desktop/src/script_input.cpp
        apps/desktop/src/typing_engine.cpp
        apps/desktop/src/canvas_viewport_widget.cpp
        apps/desktop/src/main_window.cpp
        apps/desktop/src/workspace.cpp
        apps/desktop/src/objects.cpp
        apps/desktop/src/production.cpp
        apps/desktop/src/studio_dialogs.cpp
        apps/desktop/src/books.cpp
        apps/desktop/src/publication.cpp
        apps/desktop/src/inspector.cpp
        apps/desktop/src/asset_browser.cpp
        apps/desktop/src/creative_suite.cpp
        apps/desktop/src/versions.cpp
        apps/desktop/src/clipboard.cpp
        apps/desktop/src/precision.cpp
        apps/desktop/src/pixel_tools.cpp
    )
    target_include_directories(omega-desktop PRIVATE apps/desktop/src)
    target_link_libraries(omega-desktop PRIVATE
        Qt6::Widgets qpdf::libqpdf
        omega_render_qpainter
        omega_history
        omega_compositor
        omega_formats
        omega_workers
        omega_tools_transform
        omega_tools_raster
        omega_tools_selection
        omega_tools_vector
        omega_settings
        omega_recovery
    )
    omega_apply_warnings(omega-desktop)
endif()

# Tests
if(OMEGA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
