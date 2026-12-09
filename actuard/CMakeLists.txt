cmake_minimum_required(VERSION 3.20)
project(actuard LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Threads REQUIRED)

add_library(actuard_lib STATIC
    checker.cpp
    mode_machine.cpp
    watchdog.cpp
)
add_library(qnx_agent_runtime::actuard ALIAS actuard_lib)
target_include_directories(actuard_lib PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/actuard>
)
target_link_libraries(actuard_lib PUBLIC Threads::Threads)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(actuard_lib PRIVATE _QNX_SOURCE)
endif()

add_executable(actuard
    main.cpp
)
target_include_directories(actuard PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/agent-gwd
)
target_link_libraries(actuard PRIVATE actuard_lib Threads::Threads)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(actuard PRIVATE _QNX_SOURCE)
endif()
