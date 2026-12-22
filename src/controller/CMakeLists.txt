add_library(zenith_controller STATIC kinematics/controller.c kinematics.cpp
    config.cpp damiao_protocol.cpp can_bus.cpp service.cpp)
target_include_directories(zenith_controller PUBLIC include)
set_target_properties(zenith_controller PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_compile_options(zenith_controller PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>")
target_link_libraries(zenith_controller PUBLIC zenith_core Threads::Threads PRIVATE m)
if(ZT_PLATFORM STREQUAL "rk3566")
    target_compile_definitions(zenith_controller PRIVATE ZT_RK3566_CONTROLLER)
endif()
