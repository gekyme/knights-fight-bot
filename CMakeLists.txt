cmake_minimum_required(VERSION 3.28)
project(KnightBot LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(KF_SDK_BUILD_TESTS OFF CACHE BOOL "")
include(FetchContent)
FetchContent_Declare(knights
    URL https://knights-fight.ru/sdk/kf-sdk.zip
    URL_HASH SHA256=fd82e72777abfcd37f13417610dcf2afe65cab829ba8373195576149f4fcd117
    SOURCE_SUBDIR source)
FetchContent_MakeAvailable(knights)

add_executable(knight main.cpp strategy.cpp)
target_compile_options(knight PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(knight PRIVATE kf_sdk cpr)
target_link_libraries(knight PRIVATE "-framework Security" "-framework CoreFoundation")
