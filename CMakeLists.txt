cmake_minimum_required(VERSION 3.20)

project(rialto LANGUAGES CXX)

add_executable(rialto src/main.cpp)

target_compile_features(rialto PRIVATE cxx_std_20)