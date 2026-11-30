cmake_minimum_required(VERSION 3.20)
project(agentd LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

add_executable(agentd
    main.cpp
    session.cpp
    context.cpp
    heartbeat.cpp
    safe_stop.cpp
    tool_registry.cpp
    llm_client.cpp
)
target_include_directories(agentd PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/agent-gwd
)
target_link_libraries(agentd PRIVATE Threads::Threads)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(agentd PRIVATE _QNX_SOURCE)
    target_link_libraries(agentd PRIVATE socket)
endif()
