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

# 3. Your Main Executable
add_executable(untitled2 main.cpp
        src/Book.h
        src/Order.h
        src/Order.cpp
        src/Book.cpp)

# 4. Create the Test Executable
add_executable(order_tests test/test_order.cpp src/Book.cpp src/Order.cpp
        test/test_book.cpp)

# 5. Link GTest to the Test Executable
target_link_libraries(order_tests gtest_main)

# 6. Include CTest
enable_testing()
include(GoogleTest)
gtest_discover_tests(order_tests)
