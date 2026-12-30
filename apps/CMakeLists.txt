set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(rialto_include_dir "${PROJECT_SOURCE_DIR}/include")

add_executable(rialto_server rialto_server.cpp)
target_compile_features(rialto_server PRIVATE cxx_std_20)
target_include_directories(rialto_server PRIVATE "${rialto_include_dir}")
target_link_libraries(rialto_server PRIVATE Threads::Threads)

add_executable(rialto_client rialto_client.cpp client/interactive_client.cpp client/fixed_rate_client.cpp)
target_compile_features(rialto_client PRIVATE cxx_std_20)
target_include_directories(rialto_client PRIVATE "${rialto_include_dir}" "${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(rialto_replay rialto_replay.cpp)
target_compile_features(rialto_replay PRIVATE cxx_std_20)
target_include_directories(rialto_replay PRIVATE "${rialto_include_dir}")
