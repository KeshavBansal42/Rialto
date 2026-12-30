set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/benchmarks")
set(rialto_include_dir "${PROJECT_SOURCE_DIR}/include")

add_executable(order_book_bench order_book_bench.cpp)
target_compile_features(order_book_bench PRIVATE cxx_std_20)
target_include_directories(order_book_bench PRIVATE "${rialto_include_dir}")

add_executable(capped_order_book_bench capped_order_book_bench.cpp)
target_compile_features(capped_order_book_bench PRIVATE cxx_std_20)
target_include_directories(capped_order_book_bench PRIVATE "${rialto_include_dir}")

add_executable(fixed_rate_queues_bench fixed_rate_queues_bench.cpp)
target_compile_features(fixed_rate_queues_bench PRIVATE cxx_std_20)
target_link_libraries(fixed_rate_queues_bench PRIVATE Threads::Threads)
add_dependencies(fixed_rate_queues_bench rialto_server rialto_client)
