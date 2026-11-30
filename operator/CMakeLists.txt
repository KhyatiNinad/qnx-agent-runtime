cmake_minimum_required(VERSION 3.20)
project(operator_cli LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(agentctl
    agentctl.cpp
    tui.cpp
)

target_include_directories(agentctl PRIVATE
    ${CMAKE_SOURCE_DIR}/agent-gwd
    ${CMAKE_SOURCE_DIR}/telemetry
)
target_link_libraries(agentctl PRIVATE runtime_assurance)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(agentctl PRIVATE _QNX_SOURCE)
endif()
