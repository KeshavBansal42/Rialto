cmake_minimum_required(VERSION 3.20)

project(rialto LANGUAGES CXX)

add_executable(rialto src/main.cpp)

target_compile_features(rialto PRIVATE cxx_std_20)
target_include_directories(rialto PRIVATE include)

add_executable(order_book_bench benchmarks/order_book_bench.cpp)
target_compile_features(order_book_bench PRIVATE cxx_std_20)
target_include_directories(order_book_bench PRIVATE include)

add_executable(capped_order_book_bench benchmarks/capped_order_book_bench.cpp)
target_compile_features(capped_order_book_bench PRIVATE cxx_std_20)
target_include_directories(capped_order_book_bench PRIVATE include)

add_executable(echo_server apps/echo_server.cpp)
target_compile_features(echo_server PRIVATE cxx_std_20)

add_executable(echo_client apps/echo_client.cpp)
target_compile_features(echo_client PRIVATE cxx_std_20)

find_package(Threads REQUIRED)
add_executable(rialto_server apps/rialto_server.cpp)
target_compile_features(rialto_server PRIVATE cxx_std_20)
target_include_directories(rialto_server PRIVATE include)
target_link_libraries(rialto_server PRIVATE Threads::Threads)

add_executable(rialto_client apps/rialto_client.cpp apps/interactive_client.cpp apps/fixed_rate_client.cpp)
target_compile_features(rialto_client PRIVATE cxx_std_20)
target_include_directories(rialto_client PRIVATE include)

add_executable(fixed_rate_queues_bench benchmarks/fixed_rate_queues_bench.cpp)
target_compile_features(fixed_rate_queues_bench PRIVATE cxx_std_20)
target_link_libraries(fixed_rate_queues_bench PRIVATE Threads::Threads)
add_dependencies(fixed_rate_queues_bench rialto_server rialto_client)

add_executable(rialto_replay apps/rialto_replay.cpp)
target_compile_features(rialto_replay PRIVATE cxx_std_20)
target_include_directories(rialto_replay PRIVATE include)

include(CTest)

if(BUILD_TESTING)
    add_executable(order_book_test tests/order_book_test.cpp)
    target_compile_features(order_book_test PRIVATE cxx_std_20)
    target_include_directories(order_book_test PRIVATE include)

    add_test(NAME order_book_test COMMAND order_book_test)

    add_executable(order_pool_test tests/order_pool_test.cpp)
    target_compile_features(order_pool_test PRIVATE cxx_std_20)
    target_include_directories(order_pool_test PRIVATE include)
    add_test(NAME order_pool_test COMMAND order_pool_test)

    add_executable(order_book_differential_test tests/order_book_differential_test.cpp)
    target_compile_features(order_book_differential_test PRIVATE cxx_std_20)
    target_include_directories(order_book_differential_test PRIVATE include)

    add_test(NAME order_book_differential_test COMMAND order_book_differential_test)

    add_executable(codec_test tests/codec_test.cpp)
    target_compile_features(codec_test PRIVATE cxx_std_20)
    target_include_directories(codec_test PRIVATE include)

    add_test(NAME codec_test COMMAND codec_test)

    add_executable(journal_codec_test tests/journal_codec_test.cpp)
    target_compile_features(journal_codec_test PRIVATE cxx_std_20)
    target_include_directories(journal_codec_test PRIVATE include)

    add_test(NAME journal_codec_test COMMAND journal_codec_test)

    add_executable(journal_writer_test tests/journal_writer_test.cpp)
    target_compile_features(journal_writer_test PRIVATE cxx_std_20)
    target_include_directories(journal_writer_test PRIVATE include)

    add_test(NAME journal_writer_test COMMAND journal_writer_test)

    add_executable(journal_replay_test tests/journal_replay_test.cpp)
    target_compile_features(journal_replay_test PRIVATE cxx_std_20)
    target_include_directories(journal_replay_test PRIVATE include)

    add_test(NAME journal_replay_test COMMAND journal_replay_test)

    add_executable(framing_test tests/framing_test.cpp)
    target_compile_features(framing_test PRIVATE cxx_std_20)
    target_include_directories(framing_test PRIVATE include)

    add_test(NAME framing_test COMMAND framing_test)

    add_executable(engine_test tests/engine_test.cpp)
    target_compile_features(engine_test PRIVATE cxx_std_20)
    target_include_directories(engine_test PRIVATE include)

    add_test(NAME engine_test COMMAND engine_test)

    add_executable(price_format_test tests/price_format_test.cpp)
    target_compile_features(price_format_test PRIVATE cxx_std_20)
    target_include_directories(price_format_test PRIVATE include apps)
    add_test(NAME price_format_test COMMAND price_format_test)

    add_executable(round_trip_stats_test tests/round_trip_stats_test.cpp)
    target_compile_features(round_trip_stats_test PRIVATE cxx_std_20)
    target_include_directories(round_trip_stats_test PRIVATE apps)

    add_test(NAME round_trip_stats_test COMMAND round_trip_stats_test)

    add_executable(fixed_rate_schedule_test tests/fixed_rate_schedule_test.cpp)
    target_compile_features(fixed_rate_schedule_test PRIVATE cxx_std_20)
    target_include_directories(fixed_rate_schedule_test PRIVATE apps)
    add_test(NAME fixed_rate_schedule_test COMMAND fixed_rate_schedule_test)

    add_executable(bounded_queue_test tests/bounded_queue_test.cpp)
    target_compile_features(bounded_queue_test PRIVATE cxx_std_20)
    target_include_directories(bounded_queue_test PRIVATE include)
    target_link_libraries(bounded_queue_test PRIVATE Threads::Threads)

    add_test(NAME bounded_queue_test COMMAND bounded_queue_test)
    set_tests_properties(bounded_queue_test PROPERTIES TIMEOUT 10)

    add_executable(spsc_queue_test tests/spsc_queue_test.cpp)
    target_compile_features(spsc_queue_test PRIVATE cxx_std_20)
    target_include_directories(spsc_queue_test PRIVATE include)
    target_link_libraries(spsc_queue_test PRIVATE Threads::Threads)
    add_test(NAME spsc_queue_test COMMAND spsc_queue_test)
    set_tests_properties(spsc_queue_test PROPERTIES TIMEOUT 10)

    add_executable(engine_worker_test tests/engine_worker_test.cpp)
    target_compile_features(engine_worker_test PRIVATE cxx_std_20)
    target_include_directories(engine_worker_test PRIVATE include)
    target_link_libraries(engine_worker_test PRIVATE Threads::Threads)

    add_test(NAME engine_worker_test COMMAND engine_worker_test)
    set_tests_properties(engine_worker_test PROPERTIES TIMEOUT 10)

    add_executable(engine_worker_epoll_test tests/engine_worker_epoll_test.cpp)
    target_compile_features(engine_worker_epoll_test PRIVATE cxx_std_20)
    target_include_directories(engine_worker_epoll_test PRIVATE include apps)
    target_link_libraries(engine_worker_epoll_test PRIVATE Threads::Threads)

    add_test(NAME engine_worker_epoll_test COMMAND engine_worker_epoll_test)
    set_tests_properties(engine_worker_epoll_test PROPERTIES TIMEOUT 10)

    add_executable(server_shutdown_test tests/server_shutdown_test.cpp)
    target_compile_features(server_shutdown_test PRIVATE cxx_std_20)
    target_include_directories(server_shutdown_test PRIVATE include apps)
    target_link_libraries(server_shutdown_test PRIVATE Threads::Threads)
    add_dependencies(server_shutdown_test rialto_server)

    add_test(NAME server_shutdown_test COMMAND server_shutdown_test $<TARGET_FILE:rialto_server>)
    add_test(NAME server_spsc_shutdown_test
             COMMAND server_shutdown_test $<TARGET_FILE:rialto_server> --spsc-commands)

    add_executable(server_journal_test tests/server_journal_test.cpp)
    target_compile_features(server_journal_test PRIVATE cxx_std_20)
    target_include_directories(server_journal_test PRIVATE include apps)
    target_link_libraries(server_journal_test PRIVATE Threads::Threads)
    add_dependencies(server_journal_test rialto_server)

    add_test(NAME server_journal_test COMMAND server_journal_test $<TARGET_FILE:rialto_server>)

    add_executable(replay_cli_test tests/replay_cli_test.cpp)
    target_compile_features(replay_cli_test PRIVATE cxx_std_20)
    target_include_directories(replay_cli_test PRIVATE include apps)
    target_link_libraries(replay_cli_test PRIVATE Threads::Threads)
    add_dependencies(replay_cli_test rialto_server rialto_replay)

    add_test(NAME replay_cli_test COMMAND replay_cli_test $<TARGET_FILE:rialto_server> $<TARGET_FILE:rialto_replay>)

    add_executable(server_stress_test tests/server_stress_test.cpp)
    target_compile_features(server_stress_test PRIVATE cxx_std_20)
    target_include_directories(server_stress_test PRIVATE include apps)
    target_link_libraries(server_stress_test PRIVATE Threads::Threads)
    add_dependencies(server_stress_test rialto_server)

    add_test(NAME server_stress_test COMMAND server_stress_test $<TARGET_FILE:rialto_server>)
    add_test(NAME server_spsc_pipeline_test
             COMMAND server_stress_test $<TARGET_FILE:rialto_server> --spsc-commands)

    add_executable(server_snapshot_test tests/server_snapshot_test.cpp)
    target_compile_features(server_snapshot_test PRIVATE cxx_std_20)
    target_include_directories(server_snapshot_test PRIVATE include apps)
    target_link_libraries(server_snapshot_test PRIVATE Threads::Threads)
    add_dependencies(server_snapshot_test rialto_server)

    add_test(NAME server_snapshot_test COMMAND server_snapshot_test $<TARGET_FILE:rialto_server>)

    add_executable(server_market_level_test tests/server_market_level_test.cpp)
    target_compile_features(server_market_level_test PRIVATE cxx_std_20)
    target_include_directories(server_market_level_test PRIVATE include apps)
    target_link_libraries(server_market_level_test PRIVATE Threads::Threads)
    add_dependencies(server_market_level_test rialto_server)

    add_test(NAME server_market_level_test COMMAND server_market_level_test $<TARGET_FILE:rialto_server>)

    add_executable(server_limit_level_test tests/server_limit_level_test.cpp)
    target_compile_features(server_limit_level_test PRIVATE cxx_std_20)
    target_include_directories(server_limit_level_test PRIVATE include apps)
    target_link_libraries(server_limit_level_test PRIVATE Threads::Threads)
    add_dependencies(server_limit_level_test rialto_server)

    add_test(NAME server_limit_level_test COMMAND server_limit_level_test $<TARGET_FILE:rialto_server>)

    add_executable(server_slow_subscriber_test tests/server_slow_subscriber_test.cpp)
    target_compile_features(server_slow_subscriber_test PRIVATE cxx_std_20)
    target_include_directories(server_slow_subscriber_test PRIVATE include apps)
    target_link_libraries(server_slow_subscriber_test PRIVATE Threads::Threads)
    add_dependencies(server_slow_subscriber_test rialto_server)

    add_test(NAME server_slow_subscriber_test COMMAND server_slow_subscriber_test $<TARGET_FILE:rialto_server>)

    add_executable(interactive_client_test tests/interactive_client_test.cpp)
    target_compile_features(interactive_client_test PRIVATE cxx_std_20)
    target_include_directories(interactive_client_test PRIVATE apps)
    target_link_libraries(interactive_client_test PRIVATE Threads::Threads)
    add_dependencies(interactive_client_test rialto_server rialto_client)

    add_test(NAME interactive_client_test COMMAND interactive_client_test
             $<TARGET_FILE:rialto_server> $<TARGET_FILE:rialto_client>)
    add_executable(fixed_rate_client_test tests/fixed_rate_client_test.cpp)
    target_compile_features(fixed_rate_client_test PRIVATE cxx_std_20)
    target_include_directories(fixed_rate_client_test PRIVATE include apps)
    add_dependencies(fixed_rate_client_test rialto_client)
    add_test(NAME fixed_rate_client_test COMMAND fixed_rate_client_test $<TARGET_FILE:rialto_client>)

    set_tests_properties(server_shutdown_test server_spsc_shutdown_test server_journal_test replay_cli_test server_stress_test
                         server_spsc_pipeline_test server_snapshot_test server_market_level_test server_limit_level_test
                         server_slow_subscriber_test interactive_client_test fixed_rate_client_test
                         PROPERTIES TIMEOUT 15 RESOURCE_LOCK rialto_port_9000)
endif()
