find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(_font_dir "${PROJECT_SOURCE_DIR}/assets/fonts")
set(_font "${_font_dir}/fusion-pixel-12px-monospaced-zh_hans.bdf")
set(_font_gen "${PROJECT_SOURCE_DIR}/tools/ui/embed-hud-font.py")
set(_hud "${CMAKE_CURRENT_SOURCE_DIR}/infantry_hud.cpp")
set(_setup "${CMAKE_CURRENT_SOURCE_DIR}/connection_page.cpp")
set(_overlay "${CMAKE_CURRENT_SOURCE_DIR}/controller_overlay.cpp")
set(_glyphs "${CMAKE_CURRENT_BINARY_DIR}/hud_glyphs.hpp")
add_custom_command(OUTPUT "${_glyphs}"
    COMMAND "${Python3_EXECUTABLE}" "${_font_gen}" "${_font}" "${_glyphs}" "${_hud}" "${_setup}" "${_overlay}" "${CMAKE_CURRENT_SOURCE_DIR}/video_status.cpp"
    DEPENDS "${_font_gen}" "${_font}" "${_hud}" "${_setup}" "${_overlay}" "${CMAKE_CURRENT_SOURCE_DIR}/video_status.cpp"
    VERBATIM)
add_library(zenith_ui STATIC ui.cpp video_status.cpp "${_hud}" "${_setup}" "${_overlay}" "${_glyphs}")
target_include_directories(zenith_ui PUBLIC include)
target_include_directories(zenith_ui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(zenith_ui PUBLIC zenith_core PRIVATE SDL3::SDL3-static)
target_compile_options(zenith_ui PRIVATE -Wall -Wextra -Wpedantic)
install(FILES "${_font_dir}/OFL.txt" DESTINATION share/doc/ZenithTerminal/fonts)
install(DIRECTORY "${_font_dir}/LICENSES/" DESTINATION share/doc/ZenithTerminal/fonts/LICENSES)
