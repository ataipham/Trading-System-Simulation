cmake_minimum_required(VERSION 4.2)
project(untitled2)

set(CMAKE_CXX_STANDARD 23)

# 1. Include FetchContent
include(FetchContent)

# 2. Download GoogleTest
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
)
# For Windows: Prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_library(matching_engine src/Book.cpp src/Order.cpp)
target_include_directories(matching_engine PUBLIC src)

add_executable(untitled2 main.cpp)
target_link_libraries(untitled2 PRIVATE matching_engine)

add_executable(order_tests test/test_order.cpp test/test_book.cpp)
target_link_libraries(order_tests PRIVATE matching_engine GTest::gtest_main)

# 6. Include CTest
enable_testing()
include(GoogleTest)
gtest_discover_tests(order_tests)
