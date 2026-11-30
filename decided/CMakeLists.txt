cmake_minimum_required(VERSION 3.20)
project(decided LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(decided
    main.cpp
    scorer.cpp
    calibration.cpp
    golden_check.cpp
)
target_include_directories(decided PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(decided PRIVATE -D_QNX_SOURCE)
