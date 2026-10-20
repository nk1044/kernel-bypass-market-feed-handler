cmake_minimum_required(VERSION 3.20)

project(market_feed_handler LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(market_feed_handler simulator/main.cpp)

target_compile_options(market_feed_handler PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)