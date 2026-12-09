cmake_minimum_required(VERSION 3.20)
project(agentd LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

add_library(agentd_lib STATIC
    session.cpp
    context.cpp
    heartbeat.cpp
    safe_stop.cpp
    tool_registry.cpp
    llm_client.cpp
    agent_config.cpp
    agent_runner.cpp
)
add_library(qnx_agent_runtime::agentd ALIAS agentd_lib)
target_include_directories(agentd_lib PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/agentd>
)
target_link_libraries(agentd_lib PUBLIC agent_gwd_lib Threads::Threads)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(agentd_lib PRIVATE _QNX_SOURCE)
    target_link_libraries(agentd_lib PUBLIC socket)
endif()

add_executable(agentd
    main.cpp
)
target_link_libraries(agentd PRIVATE agentd_lib)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(agentd PRIVATE _QNX_SOURCE)
    target_link_libraries(agentd PRIVATE socket)
endif()
