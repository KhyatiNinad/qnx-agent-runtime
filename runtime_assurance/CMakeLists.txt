cmake_minimum_required(VERSION 3.20)
project(runtime_assurance LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Threads REQUIRED)

add_library(runtime_assurance STATIC
    mode_ladder.cpp
    monitors.cpp
    ood_detector.cpp
    kill_switch.cpp
    circuit_breakers.cpp
)
add_library(qnx_agent_runtime::runtime_assurance ALIAS runtime_assurance)

target_include_directories(runtime_assurance PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/runtime_assurance>
)
target_link_libraries(runtime_assurance PUBLIC Threads::Threads)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(runtime_assurance PRIVATE _QNX_SOURCE)
endif()
