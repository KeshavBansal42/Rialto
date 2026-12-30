cmake_minimum_required(VERSION 3.20)

project(rialto LANGUAGES CXX)

find_package(Threads REQUIRED)
include(CTest)

add_subdirectory(apps)
add_subdirectory(examples EXCLUDE_FROM_ALL)
add_subdirectory(benchmarks EXCLUDE_FROM_ALL)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
