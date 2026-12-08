cmake_minimum_required(VERSION 4.2)
project(untitled2)

set(CMAKE_CXX_STANDARD 23)

include(FetchContent)
include(CTest)

add_library(matching_engine src/Book.cpp src/Order.cpp)
target_include_directories(matching_engine PUBLIC src)

add_executable(untitled2 main.cpp)
target_link_libraries(untitled2 PRIVATE matching_engine)

if(BUILD_TESTING)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    add_executable(order_tests test/test_order.cpp test/test_book.cpp test/test_reference_book.cpp)
    target_link_libraries(order_tests PRIVATE matching_engine GTest::gtest_main)
    include(GoogleTest)
    gtest_discover_tests(order_tests)
endif()

option(TRADING_LAB_BUILD_BENCHMARK "Build the vector versus map order book benchmark" OFF)
if(TRADING_LAB_BUILD_BENCHMARK)
    add_executable(order_benchmark benchmark/main.cpp)
    target_link_libraries(order_benchmark PRIVATE matching_engine)
endif()

option(TRADING_LAB_BUILD_HISTORY "Build the historical market data reader, inspector, and practice simulator" OFF)
if(TRADING_LAB_BUILD_HISTORY)
    find_package(SQLite3 3.37 REQUIRED)
    if(NOT TARGET SQLite3::SQLite3)
        add_library(SQLite3::SQLite3 ALIAS SQLite::SQLite3)
    endif()
    add_library(historical_market_store src/HistoricalMarketStore.cpp)
    target_include_directories(historical_market_store PUBLIC src)
    target_link_libraries(historical_market_store PRIVATE SQLite3::SQLite3)

    add_executable(history_inspect tools/inspect_market_history.cpp)
    target_link_libraries(history_inspect PRIVATE historical_market_store)

    add_library(historical_practice src/HistoricalPracticeSession.cpp)
    target_include_directories(historical_practice PUBLIC src)

    if(BUILD_TESTING)
        add_executable(historical_practice_tests test/test_historical_practice.cpp)
        target_link_libraries(historical_practice_tests PRIVATE historical_practice GTest::gtest_main)
        gtest_discover_tests(historical_practice_tests)

        find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
        add_test(NAME historical_market_import
            COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/test/test_market_history.py"
                "$<TARGET_FILE:history_inspect>")
    endif()
endif()

option(TRADING_LAB_BUILD_SERVER "Build the Drogon HTTP server" OFF)
if(TRADING_LAB_BUILD_SERVER)
    find_package(Drogon 1.9 CONFIG QUIET)
    if(NOT Drogon_FOUND)
        block()
            # Drogon and Trantor share this option with the top-level CTest setup.
            set(BUILD_TESTING OFF)
            set(BUILD_CTL OFF)
            set(BUILD_EXAMPLES OFF)
            set(BUILD_ORM OFF)
            set(BUILD_BROTLI OFF)
            set(BUILD_YAML_CONFIG OFF)
            FetchContent_Declare(drogon
                GIT_REPOSITORY https://github.com/drogonframework/drogon.git
                GIT_TAG v1.9.14
                GIT_SHALLOW TRUE
                EXCLUDE_FROM_ALL
            )
            FetchContent_MakeAvailable(drogon)
        endblock()
    endif()

    add_executable(trading_lab_server server/main.cpp server/TradingSession.cpp)
    target_link_libraries(trading_lab_server PRIVATE matching_engine Drogon::Drogon)
    install(TARGETS trading_lab_server RUNTIME DESTINATION . COMPONENT demo)
    install(DIRECTORY web/dist/ DESTINATION web/dist COMPONENT demo)
endif()
