# Exchange simulator: everything specific to the simulator. Depends on libs/ only.

add_library(sim
    src/packer.cpp
    src/history.cpp
    src/fault_injector.cpp
    src/pacer.cpp
    src/sender.cpp
    src/retrans_server.cpp
    src/sim_config.cpp
)
target_include_directories(sim PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(sim PUBLIC moldudp)
set_warnings(sim)

# Unit tests
add_executable(sim_tests
    tests/test_packer.cpp
    tests/test_history.cpp
    tests/test_fault_injector.cpp
    tests/test_pacer.cpp
    tests/test_sender.cpp
    tests/test_retrans_server.cpp
    tests/test_sim_config.cpp
)
target_include_directories(sim_tests PRIVATE tests)
target_link_libraries(sim_tests PRIVATE sim GTest::gtest_main)
target_compile_options(sim_tests PRIVATE -Wall -Wextra -Wpedantic)
gtest_discover_tests(sim_tests)

# Programs
add_executable(exch_sim apps/exch_sim.cpp)
target_link_libraries(exch_sim PRIVATE sim)
set_warnings(exch_sim)

add_executable(mold_dump apps/mold_dump.cpp)
target_link_libraries(mold_dump PRIVATE moldudp)
set_warnings(mold_dump)
