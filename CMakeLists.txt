cmake_minimum_required(VERSION 3.20)
project(qnx_agent_runtime VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
enable_testing()
find_package(Threads REQUIRED)

# Sub-components
add_subdirectory(runtime_assurance)
add_subdirectory(agentd)
add_subdirectory(agent-gwd)
add_subdirectory(actuard)
add_subdirectory(decided)
add_subdirectory(operator)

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

configure_file(cmake/qnx_agent_runtime.pc.in "${CMAKE_CURRENT_BINARY_DIR}/qnx_agent_runtime.pc" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/qnx_agent_runtime.pc"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig")
install(FILES actuard/checker.h actuard/mode_machine.h actuard/watchdog.h
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/actuard")
install(FILES agent-gwd/approval_token.h agent-gwd/runtime_ipc.h
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/qnx_agent_runtime/agent-gwd")
