cmake_minimum_required(VERSION 3.20)
project(agent_gwd LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(agent_gwd_lib STATIC
    policy_engine.cpp
    tool_broker.cpp
    audit_logger.cpp
    decision_bridge.cpp
)
target_include_directories(agent_gwd_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(agent_gwd_lib PRIVATE _QNX_SOURCE)
    target_link_libraries(agent_gwd_lib PUBLIC socket)
endif()

add_executable(agent-gwd
    main.cpp
)
target_link_libraries(agent-gwd PRIVATE agent_gwd_lib)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(agent-gwd PRIVATE _QNX_SOURCE)
    target_link_libraries(agent-gwd PRIVATE socket)
endif()
