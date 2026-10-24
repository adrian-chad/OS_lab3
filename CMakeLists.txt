cmake_minimum_required(VERSION 3.14)
project(MarkerApp CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Threads REQUIRED)

add_executable(marker_app main.cpp)
target_link_libraries(marker_app PRIVATE Threads::Threads)

add_subdirectory(/usr/src/googletest googletest)

enable_testing()

add_executable(marker_tests tests.cpp)
target_link_libraries(marker_tests PRIVATE gtest_main Threads::Threads)

include(GoogleTest)
gtest_discover_tests(marker_tests)
