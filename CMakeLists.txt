cmake_minimum_required(VERSION 3.25)
project(headroom LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra -Wpedantic -Werror)

# Pure logic: parsing, config validation, victim choice, pressure classification.
# No syscalls in here, so it is all unit testable.
add_library(headroom_core
  src/core/kv.cpp
  src/core/psi.cpp
  src/core/policy.cpp
  src/core/config.cpp
  src/core/pressure.cpp
  src/core/catalog.cpp
  src/core/workload.cpp)
target_include_directories(headroom_core PUBLIC src)

# Thin wrappers over cgroup v2 files.
add_library(headroom_sys src/sys/cgroup.cpp)
target_link_libraries(headroom_sys PUBLIC headroom_core)

# A synthetic app: holds a heap with a chosen compressibility and reports relaunch cost.
add_executable(appsim src/appsim/main.cpp)

# The mini low-memory killer.
add_executable(headroomd src/killer/main.cpp)
target_link_libraries(headroomd PRIVATE headroom_sys)

# The benchmark driver: Tecno's "30 apps, 2 rounds" and a realistic Zipf workload.
add_executable(flashbench src/bench/main.cpp)
target_link_libraries(flashbench PRIVATE headroom_sys)

enable_testing()
find_package(GTest REQUIRED)
add_executable(headroom_tests
  tests/parsers_test.cpp
  tests/policy_test.cpp
  tests/config_test.cpp
  tests/pressure_test.cpp
  tests/workload_test.cpp)
target_link_libraries(headroom_tests PRIVATE headroom_core GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(headroom_tests)
