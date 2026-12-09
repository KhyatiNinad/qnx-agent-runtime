cmake_minimum_required(VERSION 3.20)
project(decided LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(decided_lib STATIC
    scorer.cpp
    calibration.cpp
    golden_check.cpp
)
add_library(qnx_agent_runtime::decided ALIAS decided_lib)
target_include_directories(decided_lib PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/decided>
)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(decided_lib PRIVATE _QNX_SOURCE)
endif()

add_executable(decided
    main.cpp
)
target_link_libraries(decided PRIVATE decided_lib)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(decided PRIVATE _QNX_SOURCE)
endif()
