cmake_minimum_required(VERSION 3.24)

option(ZT_ENABLE_VIDEO_TRANSPORT "Build the BUAA UDP adapter without requiring a decoder" OFF)
set(ZT_VIDEO_BACKEND "none" CACHE STRING "Decoder backend: none, vaapi (native), or mpp (RK3566)")
set_property(CACHE ZT_VIDEO_BACKEND PROPERTY STRINGS none vaapi mpp)
if(NOT ZT_VIDEO_BACKEND MATCHES "^(none|vaapi|mpp)$")
    message(FATAL_ERROR "ZT_VIDEO_BACKEND must be none, vaapi or mpp")
endif()
option(ZT_ENABLE_PREVIEW "Build desktop SDL writeback preview (native only)" OFF)
option(ZT_ENABLE_DRM "Build DRM capability library and probe (requires platform libdrm)" OFF)
if(ZT_VIDEO_BACKEND STREQUAL "vaapi" AND (CMAKE_TOOLCHAIN_FILE OR NOT ZT_ENABLE_DRM))
    message(FATAL_ERROR "VAAPI video requires a native build with ZT_ENABLE_DRM=ON")
endif()
if(ZT_ENABLE_PREVIEW AND (NOT ZT_ENABLE_DRM OR CMAKE_TOOLCHAIN_FILE))
    message(FATAL_ERROR "ZT_ENABLE_PREVIEW requires ZT_ENABLE_DRM and a native build")
endif()
option(ZT_SUPERBUILD "Build pinned dependencies before configuring the application" ON)
set(ZT_PLATFORM native CACHE STRING "Application platform")
if(ZT_SUPERBUILD)
    project(ZenithTerminalSuperbuild LANGUAGES NONE)
    include(cmake/superbuild/Dependencies.cmake)
    return()
endif()

project(ZenithTerminal VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(cmake/Dependencies.cmake)
find_package(Threads REQUIRED)

set(_generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${_generated}")
add_custom_command(
    OUTPUT "${_generated}/smoke.pb.cc" "${_generated}/smoke.pb.h"
    COMMAND "${ZT_HOST_PROTOC}" --proto_path=${CMAKE_CURRENT_SOURCE_DIR}/proto
            --cpp_out=${_generated} "${CMAKE_CURRENT_SOURCE_DIR}/proto/smoke.proto"
    DEPENDS proto/smoke.proto "${ZT_HOST_PROTOC}"
    VERBATIM)
add_executable(zenith_terminal main.cpp "${_generated}/smoke.pb.cc")
set_target_properties(zenith_terminal PROPERTIES OUTPUT_NAME ZenithTerminal)
# When the binary lives in the build root, its filename already provides the
# Ninja compatibility entry. A same-name phony target would collide with it.
if(ZT_OUTPUT_DIR)
    add_custom_target(ZenithTerminal DEPENDS zenith_terminal)
endif()
target_include_directories(zenith_terminal PRIVATE "${_generated}")
target_link_libraries(zenith_terminal PRIVATE Threads::Threads protobuf::libprotobuf
    PahoMqttCpp::paho-mqttpp3 SDL3::SDL3-static)
target_compile_definitions(zenith_terminal PRIVATE ZT_PLATFORM="${ZT_PLATFORM}")
if(ZT_OUTPUT_DIR)
    set_target_properties(zenith_terminal PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${ZT_OUTPUT_DIR}")
endif()
install(TARGETS zenith_terminal RUNTIME DESTINATION bin)
include(CTest)
if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_test(NAME platform-smoke COMMAND zenith_terminal --self-check)
    set_tests_properties(platform-smoke PROPERTIES TIMEOUT 15 PASS_REGULAR_EXPRESSION "SELF-CHECK PASS")
endif()

add_subdirectory(src/video)
if(ZT_ENABLE_VIDEO_TRANSPORT OR NOT ZT_VIDEO_BACKEND STREQUAL "none")
    add_subdirectory(src/backend)
endif()

if(ZT_VIDEO_BACKEND STREQUAL "vaapi")
    add_subdirectory(src/decoder/vaapi)
endif()

if(ZT_ENABLE_DRM)
    add_subdirectory(src/core)
    add_subdirectory(src/ui)
    add_subdirectory(src/display/drm)
endif()

if(ZT_VIDEO_BACKEND STREQUAL "mpp" OR (ZT_ENABLE_PREVIEW AND ZT_VIDEO_BACKEND STREQUAL "vaapi"))
    set(_upstream_proto "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/BUAABackend/proto")
    add_library(zenith_telemetry STATIC src/app/telemetry.cpp)
    target_include_directories(zenith_telemetry PUBLIC "${_generated}" src/app)
    target_link_libraries(zenith_telemetry PUBLIC zenith_core protobuf::libprotobuf)
    foreach(direction up down)
        set(proto rm2027_client_${direction})
        add_custom_command(
            OUTPUT "${_generated}/${proto}.pb.cc" "${_generated}/${proto}.pb.h"
            COMMAND "${ZT_HOST_PROTOC}" --proto_path=${_upstream_proto} --cpp_out=${_generated}
                    "${_upstream_proto}/${proto}.proto"
            DEPENDS "${ZT_HOST_PROTOC}" "${_upstream_proto}/${proto}.proto"
            VERBATIM)
        target_sources(zenith_telemetry PRIVATE "${_generated}/${proto}.pb.cc")
    endforeach()
    add_library(zenith_pilot STATIC src/app/sim_pilot.cpp)
    target_link_libraries(zenith_pilot PUBLIC zenith_telemetry zenith_ui SDL3::SDL3-static PahoMqttCpp::paho-mqttpp3)
endif()

if(ZT_VIDEO_BACKEND STREQUAL "mpp")
    if(NOT ZT_PLATFORM STREQUAL "rk3566" OR NOT ZT_ENABLE_DRM)
        message(FATAL_ERROR "MPP requires the RK3566 SDK and ZT_ENABLE_DRM=ON")
    endif()
    add_subdirectory(src/decoder/mpp)
endif()

if(ZT_ENABLE_PREVIEW AND ZT_VIDEO_BACKEND STREQUAL "vaapi")
    add_subdirectory(src/preview)
    target_sources(zenith_terminal PRIVATE src/app/desktop_receiver.cpp
        src/app/video_player.cpp)
    if(BUILD_TESTING)
        add_executable(connection_tests tests/connection_tests.cpp)
        target_link_libraries(connection_tests PRIVATE zenith_ui SDL3::SDL3-static)
        add_test(NAME connection-ui COMMAND connection_tests)
        add_executable(telemetry_tests tests/telemetry_tests.cpp)
        target_link_libraries(telemetry_tests PRIVATE zenith_telemetry)
        add_test(NAME telemetry-unit COMMAND telemetry_tests)
    endif()
    target_compile_definitions(zenith_terminal PRIVATE ZT_DESKTOP_RECEIVER=1)
    target_link_libraries(zenith_terminal PRIVATE zenith_pilot zenith_decoder_vaapi zenith_backend
        zenith_display_drm zenith_preview zenith_ui)
endif()
