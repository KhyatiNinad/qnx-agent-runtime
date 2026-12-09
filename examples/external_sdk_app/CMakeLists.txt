cmake_minimum_required(VERSION 3.20)
project(external_sdk_app LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(qnx_agent_runtime REQUIRED)

add_executable(external_sdk_app main.cpp)
target_link_libraries(external_sdk_app PRIVATE qnx_agent_runtime::sdk)
