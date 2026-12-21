cmake_minimum_required(VERSION 3.20)
project(edgecase LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(edgecase_warnings INTERFACE)
if(MSVC)
    target_compile_options(edgecase_warnings INTERFACE /W4 /permissive- /utf-8)
else()
    target_compile_options(edgecase_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Zero-dependency deterministic simulation static library
add_library(edgecase_sim STATIC
    sim/combat.cpp
    sim/physics.cpp
    sim/sim.cpp
)
target_include_directories(edgecase_sim PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(edgecase_sim PRIVATE edgecase_warnings)

# Rollback netcode static library
add_library(edgecase_net STATIC
    net/rollback.cpp
    net/transport.cpp
)
target_include_directories(edgecase_net PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(edgecase_net
    PUBLIC edgecase_sim
    PRIVATE edgecase_warnings
)

# Zero-dependency unit tests via CTest
enable_testing()
add_executable(edgecase_tests
    tests/test_foundation.cpp
)
target_link_libraries(edgecase_tests PRIVATE edgecase_sim edgecase_warnings)
add_test(NAME foundation_tests COMMAND edgecase_tests)

add_executable(edgecase_input_map_tests
    tests/test_input_map.cpp
)
target_link_libraries(edgecase_input_map_tests PRIVATE edgecase_sim edgecase_warnings)
add_test(NAME input_map_tests COMMAND edgecase_input_map_tests)

add_executable(edgecase_combat_and_physics_tests
    tests/test_combat_and_physics.cpp
)
target_link_libraries(edgecase_combat_and_physics_tests PRIVATE edgecase_sim edgecase_warnings)
add_test(NAME combat_and_physics_tests COMMAND edgecase_combat_and_physics_tests)

add_executable(edgecase_rollback_tests
    tests/test_rollback.cpp
)
target_link_libraries(edgecase_rollback_tests PRIVATE edgecase_net edgecase_warnings)
add_test(NAME rollback_tests COMMAND edgecase_rollback_tests)

add_executable(edgecase_rules_and_di_tests
    tests/test_rules_and_di.cpp
)
target_link_libraries(edgecase_rules_and_di_tests PRIVATE edgecase_sim edgecase_warnings)
add_test(NAME rules_and_di_tests COMMAND edgecase_rules_and_di_tests)

add_executable(edgecase_lab_tests
    tests/test_lab_logic.cpp
    app/dummy_driver.cpp
    app/session_controller.cpp
)
target_link_libraries(edgecase_lab_tests PRIVATE edgecase_net edgecase_warnings)
add_test(NAME lab_tests COMMAND edgecase_lab_tests)
