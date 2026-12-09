# Shared code. Compiled once; the simulator, tests (and later the feed handler) link it.
add_library(common
    common/itch_file_reader.cpp
    common/clock.cpp
    common/latency_recorder.cpp
    common/cpu_utils.cpp
    common/udp_socket.cpp
)
target_include_directories(common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
find_package(Threads REQUIRED)
target_link_libraries(common PUBLIC Threads::Threads)
set_warnings(common)

# Save the git commit in the binary, so every result can be traced to its code.
execute_process(
    COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE GIT_COMMIT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(NOT GIT_COMMIT)
    set(GIT_COMMIT "unknown")
endif()
set_source_files_properties(common/cpu_utils.cpp PROPERTIES
    COMPILE_DEFINITIONS GIT_COMMIT="${GIT_COMMIT}")

# MoldUDP64 packet encode/decode. Uses the byte-order helpers from common.
add_library(moldudp
    moldudp/moldudp64.cpp
    moldudp/packet_builder.cpp
    moldudp/request.cpp
)
target_include_directories(moldudp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(moldudp PUBLIC common)
set_warnings(moldudp)

# Unit tests
add_executable(libs_tests
    tests/test_byte_order.cpp
    tests/test_itch_file_reader.cpp
    tests/test_moldudp64.cpp
    tests/test_clock.cpp
    tests/test_latency_recorder.cpp
    tests/test_packet_builder.cpp
    tests/test_request.cpp
    tests/test_udp_socket.cpp
    tests/test_spsc_ring.cpp
)

target_link_libraries(libs_tests PRIVATE moldudp GTest::gtest_main)  # moldudp brings common
target_compile_options(libs_tests PRIVATE -Wall -Wextra -Wpedantic)

include(GoogleTest)
gtest_discover_tests(libs_tests)