cmake_minimum_required(VERSION 3.24)
project(ZenithDesktopSimulator LANGUAGES C CXX)

set(vendor "${CMAKE_CURRENT_SOURCE_DIR}/../../3rdparty")
foreach(lib raylib BUAABackend)
    if(NOT EXISTS "${vendor}/${lib}/CMakeLists.txt")
        message(FATAL_ERROR "Missing ${lib}. Run: git submodule update --init 3rdparty/${lib}")
    endif()
endforeach()

set(RM_BUILD_CLIENT OFF)
set(RM_BUILD_SERVER OFF)
set(RM_BUILD_VIDEO OFF)
add_subdirectory("${vendor}/BUAABackend" buaa EXCLUDE_FROM_ALL)
add_subdirectory("${vendor}/raylib" raylib-build EXCLUDE_FROM_ALL)

add_executable(zenith_simulator main.cpp scene.cpp referee.cpp)
target_compile_features(zenith_simulator PRIVATE cxx_std_20)
target_link_libraries(zenith_simulator PRIVATE raylib rm2027_api_server rm2027_video rm2027_proto)
