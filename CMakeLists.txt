cmake_minimum_required(VERSION 3.20)

project(market_feed_handler LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# GoogleTest, downloaded at configure time (pinned version + hash).
enable_testing()
include(FetchContent)
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz
    URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

add_subdirectory(libs)

add_executable(market_feed_handler simulator/main.cpp
    libs/common/itch_file_reader.cpp)
target_link_libraries(market_feed_handler PRIVATE common)

target_compile_options(market_feed_handler PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)