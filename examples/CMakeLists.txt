set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/examples")

add_executable(rialto order_book_demo.cpp)
target_compile_features(rialto PRIVATE cxx_std_20)
target_include_directories(rialto PRIVATE "${PROJECT_SOURCE_DIR}/include")

add_executable(echo_server echo_server.cpp)
target_compile_features(echo_server PRIVATE cxx_std_20)
target_include_directories(echo_server PRIVATE "${PROJECT_SOURCE_DIR}/apps")

add_executable(echo_client echo_client.cpp)
target_compile_features(echo_client PRIVATE cxx_std_20)
target_include_directories(echo_client PRIVATE "${PROJECT_SOURCE_DIR}/apps")
