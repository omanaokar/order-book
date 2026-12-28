cmake_minimum_required(VERSION 3.20)
project(orderbook CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Threads REQUIRED)
add_library(orderbook_lib Orderbook.cpp)
target_include_directories(orderbook_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(orderbook_lib PUBLIC Threads::Threads)

add_executable(orderbook main.cpp)
target_link_libraries(orderbook PRIVATE orderbook_lib)

include(FetchContent)
FetchContent_Declare(googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.17.0)
FetchContent_MakeAvailable(googletest)

enable_testing()
add_executable(orderbook_tests tests/test.cpp)
target_link_libraries(orderbook_tests PRIVATE orderbook_lib GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(orderbook_tests PROPERTIES TIMEOUT 10)
