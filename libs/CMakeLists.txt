# Header-only library: nothing to compile, it only provides the include path.
add_library(common INTERFACE)
target_include_directories(common INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

# Unit tests for the shared code.
add_executable(libs_tests
    tests/test_byte_order.cpp)
target_link_libraries(libs_tests PRIVATE common GTest::gtest_main)
target_compile_options(libs_tests PRIVATE -Wall -Wextra -Wpedantic)
gtest_discover_tests(libs_tests)
