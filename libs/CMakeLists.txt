# Shared code. Compiled once; the simulator, tests (and later the feed handler) link it.
add_library(common
    common/itch_file_reader.cpp
)
target_include_directories(common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(common PRIVATE -Wall -Wextra -Wpedantic)

# Unit tests
add_executable(libs_tests
    tests/test_byte_order.cpp
    tests/test_itch_file_reader.cpp
)

target_link_libraries(libs_tests PRIVATE common GTest::gtest_main)
target_compile_options(libs_tests PRIVATE -Wall -Wextra -Wpedantic)

include(GoogleTest)
gtest_discover_tests(libs_tests)