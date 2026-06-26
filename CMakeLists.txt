cmake_minimum_required(VERSION 4.2)
project(untitled2)

set(CMAKE_CXX_STANDARD 23)

# 1. Include FetchContent
include(FetchContent)

# 2. Download GoogleTest
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/03597a01ee50ed33e9dfd640b249b4be3799d395.zip
)
# For Windows: Prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# 3. Your Main Executable
add_executable(untitled2 main.cpp
        Book.h
        Order.h
        Order.cpp
        Book.cpp)

# 4. Create the Test Executable
add_executable(order_tests test/test_order.cpp Book.cpp Order.cpp
        test/test_book.cpp)

# 5. Link GTest to the Test Executable
target_link_libraries(order_tests gtest_main)

# 6. Include CTest
enable_testing()
include(GoogleTest)
gtest_discover_tests(order_tests)
