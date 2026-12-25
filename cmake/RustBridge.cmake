# SPDX-License-Identifier: GPL-3.0-or-later

find_program(CARGO_EXECUTABLE cargo REQUIRED)

set(OMEGA_CARGO_MANIFEST "${CMAKE_SOURCE_DIR}/Cargo.toml")
set(OMEGA_CARGO_TARGET_DIR "${CMAKE_BINARY_DIR}/cargo-target")

if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
    set(OMEGA_CARGO_PROFILE_FLAG "--release")
    set(OMEGA_CARGO_PROFILE_DIR "release")
else()
    set(OMEGA_CARGO_PROFILE_FLAG "")
    set(OMEGA_CARGO_PROFILE_DIR "debug")
endif()

if(MSVC)
    set(OMEGA_VTRACER_LIB_FILE "${OMEGA_CARGO_TARGET_DIR}/${OMEGA_CARGO_PROFILE_DIR}/omega_vtracer.lib")
    set(OMEGA_VTRACER_WORKER_BIN "${OMEGA_CARGO_TARGET_DIR}/${OMEGA_CARGO_PROFILE_DIR}/omega-vtracer-worker.exe")
else()
    set(OMEGA_VTRACER_LIB_FILE "${OMEGA_CARGO_TARGET_DIR}/${OMEGA_CARGO_PROFILE_DIR}/libomega_vtracer.a")
    set(OMEGA_VTRACER_WORKER_BIN "${OMEGA_CARGO_TARGET_DIR}/${OMEGA_CARGO_PROFILE_DIR}/omega-vtracer-worker")
endif()

set(OMEGA_VTRACER_SOURCES
    "${CMAKE_SOURCE_DIR}/Cargo.toml"
    "${CMAKE_SOURCE_DIR}/engines/vtracer/Cargo.toml"
    "${CMAKE_SOURCE_DIR}/engines/vtracer/src/lib.rs"
    "${CMAKE_SOURCE_DIR}/engines/vtracer/src/main.rs"
)

add_custom_command(
    OUTPUT "${OMEGA_VTRACER_LIB_FILE}" "${OMEGA_VTRACER_WORKER_BIN}"
    COMMAND "${CMAKE_COMMAND}" -E env "CARGO_TARGET_DIR=${OMEGA_CARGO_TARGET_DIR}"
        "${CARGO_EXECUTABLE}" build --offline --manifest-path "${OMEGA_CARGO_MANIFEST}"
        ${OMEGA_CARGO_PROFILE_FLAG} --workspace
    DEPENDS ${OMEGA_VTRACER_SOURCES}
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Building Rust workspace (omega_vtracer + omega-vtracer-worker)"
    VERBATIM
)

add_custom_target(omega_vtracer_cargo ALL
    DEPENDS "${OMEGA_VTRACER_LIB_FILE}" "${OMEGA_VTRACER_WORKER_BIN}"
)

add_library(omega_vtracer_rs STATIC IMPORTED GLOBAL)
add_dependencies(omega_vtracer_rs omega_vtracer_cargo)
set_target_properties(omega_vtracer_rs PROPERTIES
    IMPORTED_LOCATION "${OMEGA_VTRACER_LIB_FILE}"
    INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/engines/vtracer/include"
)

if(WIN32)
    target_link_libraries(omega_vtracer_rs INTERFACE ws2_32 bcrypt userenv ntdll advapi32 synchronization)
else()
    target_link_libraries(omega_vtracer_rs INTERFACE pthread dl m)
endif()
