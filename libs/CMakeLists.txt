# Shared code. Compiled once; the simulator, tests (and later the feed handler) link it.
add_library(common
    common/itch_file_reader.cpp
    common/clock.cpp
    common/latency_recorder.cpp
)
target_include_directories(common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_warnings(common)

# MoldUDP64 packet encode/decode. Uses the byte-order helpers from common.
add_library(moldudp
    moldudp/moldudp64.cpp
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
)

target_link_libraries(libs_tests PRIVATE moldudp GTest::gtest_main)  # moldudp brings common
target_compile_options(libs_tests PRIVATE -Wall -Wextra -Wpedantic)

include(GoogleTest)
gtest_discover_tests(libs_tests)