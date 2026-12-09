cmake_minimum_required(VERSION 3.20)
project(qnx_agent_runtime VERSION 0.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Threads REQUIRED)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    option(QNX_AGENT_RUNTIME_BUILD_TESTS "Build qnx-agent-runtime unit/integration tests" ON)
else()
    option(QNX_AGENT_RUNTIME_BUILD_TESTS "Build qnx-agent-runtime unit/integration tests" OFF)
endif()
if(QNX_AGENT_RUNTIME_BUILD_TESTS)
    enable_testing()
endif()

# Sub-components
add_subdirectory(runtime_assurance)
add_subdirectory(agent-gwd)
add_subdirectory(actuard)
add_subdirectory(decided)
add_subdirectory(agentd)
add_subdirectory(operator)

# Umbrella SDK interface target
add_library(qnx_agent_runtime_sdk INTERFACE)
add_library(qnx_agent_runtime::sdk ALIAS qnx_agent_runtime_sdk)
target_include_directories(qnx_agent_runtime_sdk INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime>
)
target_link_libraries(qnx_agent_runtime_sdk INTERFACE
    agentd_lib
    agent_gwd_lib
    actuard_lib
    decided_lib
    runtime_assurance
    Threads::Threads
)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_link_libraries(qnx_agent_runtime_sdk INTERFACE socket)
endif()

set_target_properties(agentd_lib PROPERTIES EXPORT_NAME agentd)
set_target_properties(agent_gwd_lib PROPERTIES EXPORT_NAME agent_gwd)
set_target_properties(actuard_lib PROPERTIES EXPORT_NAME actuard)
set_target_properties(decided_lib PROPERTIES EXPORT_NAME decided)
set_target_properties(qnx_agent_runtime_sdk PROPERTIES EXPORT_NAME sdk)

# Tests
if(QNX_AGENT_RUNTIME_BUILD_TESTS)
add_executable(test_ra tests/unit/test_runtime_assurance.cpp)
target_link_libraries(test_ra PRIVATE runtime_assurance Threads::Threads)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(test_ra PRIVATE _QNX_SOURCE)
endif()
add_test(NAME runtime_assurance_unit_tests COMMAND test_ra)

add_executable(test_fuzz_faults tests/fuzz/test_fuzz_and_faults.cpp)
target_link_libraries(test_fuzz_faults PRIVATE agent_gwd_lib actuard_lib Threads::Threads)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(test_fuzz_faults PRIVATE _QNX_SOURCE)
endif()
add_test(NAME fuzz_and_faults_tests COMMAND test_fuzz_faults)

foreach(_t_name IN ITEMS adversarial fault_injection isolation regression)
    add_executable(test_${_t_name} tests/${_t_name}/test_${_t_name}.cpp)
    target_link_libraries(test_${_t_name} PRIVATE agent_gwd_lib actuard_lib Threads::Threads)
    target_include_directories(test_${_t_name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/tool_executors/examples/flag_anomaly
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
        target_compile_definitions(test_${_t_name} PRIVATE _QNX_SOURCE)
    endif()
    add_test(NAME ${_t_name}_tests COMMAND test_${_t_name})
endforeach()

add_executable(test_sdk_yaml tests/unit/test_sdk_yaml_agents.cpp)
target_link_libraries(test_sdk_yaml PRIVATE qnx_agent_runtime::sdk)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_compile_definitions(test_sdk_yaml PRIVATE _QNX_SOURCE)
endif()
add_test(NAME sdk_yaml_agent_tests COMMAND test_sdk_yaml)
endif()

# SDK Install & CMake Package Export
install(TARGETS
    agentd_lib
    agent_gwd_lib
    actuard_lib
    decided_lib
    runtime_assurance
    qnx_agent_runtime_sdk
    EXPORT qnx_agent_runtimeTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
)

install(EXPORT qnx_agent_runtimeTargets
    FILE qnx_agent_runtimeTargets.cmake
    NAMESPACE qnx_agent_runtime::
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/qnx_agent_runtime"
)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/qnx_agent_runtimeConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/qnx_agent_runtimeConfig.cmake"
    INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/qnx_agent_runtime"
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/qnx_agent_runtimeConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/qnx_agent_runtimeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/qnx_agent_runtimeConfigVersion.cmake"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/qnx_agent_runtime"
)

configure_file(cmake/qnx_agent_runtime.pc.in "${CMAKE_CURRENT_BINARY_DIR}/qnx_agent_runtime.pc" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/qnx_agent_runtime.pc"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig")

install(DIRECTORY agentd/
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/agentd"
    FILES_MATCHING PATTERN "*.h")
install(DIRECTORY agent-gwd/
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/agent-gwd"
    FILES_MATCHING PATTERN "*.h")
install(DIRECTORY actuard/
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/actuard"
    FILES_MATCHING PATTERN "*.h")
install(DIRECTORY decided/
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/decided"
    FILES_MATCHING PATTERN "*.h")
install(DIRECTORY runtime_assurance/
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/runtime_assurance"
    FILES_MATCHING PATTERN "*.h")
install(DIRECTORY telemetry/
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/telemetry"
    FILES_MATCHING PATTERN "*.h")
