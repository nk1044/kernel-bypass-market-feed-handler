# Feed handler: everything specific to the receiver. Depends on libs/ only.

# ITCH parser (header only).
add_library(itch INTERFACE)
target_include_directories(itch INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(itch INTERFACE common)

# Order books: the reference book (ground truth) and the fast book.
add_library(book
    src/book/reference_book.cpp
)
target_include_directories(book PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(book PUBLIC itch)
set_warnings(book)

# Receive paths (PacketSource implementations)
add_library(recv
    src/recv/socket_source.cpp
)
target_include_directories(recv PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(recv PUBLIC common moldudp)
set_warnings(recv)

# AF_XDP receive path: Linux only, needs libxdp-dev, libbpf-dev and clang.
# When found, xdp_source.cpp is added to `recv`, HAVE_XDP is defined, and the
# XDP program is compiled to feed_filter.bpf.o next to the feed_handler binary.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(LIBXDP QUIET IMPORTED_TARGET libxdp)
        pkg_check_modules(LIBBPF QUIET IMPORTED_TARGET libbpf)
    endif()
    find_program(CLANG_BPF NAMES clang)
endif()

if(LIBXDP_FOUND AND LIBBPF_FOUND AND CLANG_BPF)
    message(STATUS "AF_XDP support: ON (libxdp ${LIBXDP_VERSION}, libbpf ${LIBBPF_VERSION})")

    target_sources(recv PRIVATE src/recv/xdp_source.cpp)
    target_link_libraries(recv PUBLIC PkgConfig::LIBXDP PkgConfig::LIBBPF)
    target_compile_definitions(recv PUBLIC HAVE_XDP)

    execute_process(COMMAND uname -m OUTPUT_VARIABLE BPF_ARCH OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(BPF_OBJECT ${CMAKE_CURRENT_BINARY_DIR}/feed_filter.bpf.o)
    add_custom_command(
        OUTPUT ${BPF_OBJECT}
        COMMAND ${CLANG_BPF} -O2 -g -target bpf
                -I/usr/include/${BPF_ARCH}-linux-gnu
                -c ${CMAKE_CURRENT_SOURCE_DIR}/bpf/feed_filter.bpf.c
                -o ${BPF_OBJECT}
        DEPENDS bpf/feed_filter.bpf.c
        COMMENT "Compiling XDP program feed_filter.bpf.o")
    add_custom_target(feed_filter_bpf ALL DEPENDS ${BPF_OBJECT})
else()
    message(STATUS "AF_XDP support: OFF (needs Linux + libxdp-dev + libbpf-dev + clang)")
endif()

# Pipeline pieces shared by the feed_handler program
add_library(pipeline
    src/pipeline/feed_config.cpp
    src/pipeline/retrans_client.cpp
)
target_include_directories(pipeline PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(pipeline PUBLIC book recv)
set_warnings(pipeline)

# Programs
add_executable(itch_count apps/itch_count.cpp)
target_link_libraries(itch_count PRIVATE itch)
set_warnings(itch_count)

add_executable(book_compare apps/book_compare.cpp)
target_link_libraries(book_compare PRIVATE book)
set_warnings(book_compare)

add_executable(feed_handler apps/feed_handler.cpp)
target_link_libraries(feed_handler PRIVATE pipeline)
set_warnings(feed_handler)

add_executable(wire_latency apps/wire_latency.cpp)
target_link_libraries(wire_latency PRIVATE common)
set_warnings(wire_latency)

add_executable(itch_replay apps/itch_replay.cpp)
target_link_libraries(itch_replay PRIVATE book)
set_warnings(itch_replay)

# Micro-benchmarks
add_executable(timer_bench bench/timer_bench.cpp)
target_link_libraries(timer_bench PRIVATE common)
set_warnings(timer_bench)

add_executable(spsc_pingpong bench/spsc_pingpong.cpp)
target_link_libraries(spsc_pingpong PRIVATE common)
set_warnings(spsc_pingpong)

# Unit tests
add_executable(feed_handler_tests
    tests/test_itch_parser.cpp
    tests/test_book.cpp
    tests/test_order_pool.cpp
    tests/test_order_map.cpp
    tests/test_price_levels.cpp
    tests/test_socket_source.cpp
    tests/test_sequence_gate.cpp
)
target_include_directories(feed_handler_tests PRIVATE tests)
target_link_libraries(feed_handler_tests PRIVATE book recv GTest::gtest_main)
target_compile_options(feed_handler_tests PRIVATE -Wall -Wextra -Wpedantic)
gtest_discover_tests(feed_handler_tests)

# Zero-allocation test: replaces global operator new, so it gets its own binary.
add_executable(alloc_tests tests/test_no_alloc.cpp)
target_include_directories(alloc_tests PRIVATE tests)
target_link_libraries(alloc_tests PRIVATE book GTest::gtest_main)
target_compile_options(alloc_tests PRIVATE -Wall -Wextra -Wpedantic)
gtest_discover_tests(alloc_tests)
