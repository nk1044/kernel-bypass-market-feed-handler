# Feed handler: everything specific to the receiver. Depends on libs/ only.

# Micro-benchmarks
add_executable(timer_bench bench/timer_bench.cpp)
target_link_libraries(timer_bench PRIVATE common)
set_warnings(timer_bench)
