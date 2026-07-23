cmake_minimum_required(VERSION 3.20)
project(futures-arb LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)

FetchContent_Declare(
    ixwebsocket
    GIT_REPOSITORY https://github.com/machinezone/IXWebSocket.git
    GIT_TAG v11.4.5
)
set(USE_TLS ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(ixwebsocket)

FetchContent_Declare(
    httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.18.3
)
set(HTTPLIB_REQUIRE_OPENSSL ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(httplib)

add_executable(futures-arb
    src/main.cpp
    src/file_feed.cpp
    src/binance_feed.cpp
    src/gateio_feed.cpp
    src/arbitrage_detector.cpp
    src/position_manager.cpp
    src/funding_manager.cpp
)

target_include_directories(futures-arb PRIVATE include)
target_link_libraries(futures-arb PRIVATE ixwebsocket httplib::httplib)
