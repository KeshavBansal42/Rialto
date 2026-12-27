# Rialto

Rialto is a local exchange simulator with an in-memory order book and a binary TCP gateway.

## Release TCP round-trip baseline

Measured at commit `9f00967` on an AMD Ryzen 7 6800H running Linux x86-64. The client and server used GCC 13.3.0 with CMake's `Release` configuration (`-O3 -DNDEBUG`).

One server process on `127.0.0.1:9000` handled a 100-sample warmup followed by three measured runs. Each run used one TCP connection and submitted buys for 10 units at 100. The timer started just before sending `NEW_LIMIT` and ended after validating `RESTED`. The client cancelled each order before sending the next one. The server reported an empty book after each run.

| Run | Samples | p50 (µs) | p95 (µs) |
| --- | ---: | ---: | ---: |
| 1 | 1,000 | 27.0 | 45 |
| 2 | 1,000 | 27.0 | 45 |
| 3 | 1,000 | 27.0 | 47 |

## Release TCP round-trip with the engine worker

Measured at commit `ae9c0da` with the same machine, compiler, Release flags, and single-client localhost workload as the baseline. The server handled a 100-sample warmup followed by three 1,000-sample runs. The book was empty after each run.

| Run | Samples | p50 (µs) | p95 (µs) |
| --- | ---: | ---: | ---: |
| 1 | 1,000 | 45.0 | 60 |
| 2 | 1,000 | 41.0 | 66 |
| 3 | 1,000 | 41.0 | 61 |

Across the three runs, the median p50 rose from 27.0 to 41.0 µs (+52%) and the median p95 rose from 45 to 61 µs (+36%).

## Release TCP benchmark with two concurrent clients

Compared the synchronous server at `9f00967` with the threaded server at `3d0b678` on the same machine and with the same Release build flags. Each version handled a warmup of 100 cycles per client, followed by three measured trials with two concurrent clients completing 1,000 cycles each. Each cycle placed a buy for 10 units at 100 and cancelled it.

Wall time starts just before launching the two measured clients and ends when Linux reports that both have exited. The table shows the median of each metric across the three trials. Combined throughput is 2,000 completed cycles divided by the median wall time.

The host denied `perf stat` access (`perf_event_paranoid=4`). Server CPU time came from the Linux process CPU clock. Context switches came from the voluntary and involuntary counters in `/proc`, summed across the server's threads over each trial.

| Release server | Client 1 p50 / p95 (µs) | Client 2 p50 / p95 (µs) | Wall time (ms) | Combined cycles/s | Server CPU time (ms) | Server context switches |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Synchronous | 25 / 50 | 25 / 43 | 66.17 | 30,226 | 57.97 | 451 |
| Threaded | 28 / 42 | 28 / 43 | 67.10 | 29,808 | 71.09 | 6,125 |

The threaded server took 1.4% longer at the median, used 22.6% more CPU time, and had 13.6 times as many context switches. Both clients saw higher p50 latency. Client 1's p95 fell from 50 to 42 µs, and client 2's p95 was 43 µs on both versions. Both servers ended each trial with an empty book.

## Reproduce the single-client benchmark

Build and launch the server from the repository root at the revision you want to measure.

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --target rialto_server rialto_client
server_log=$(mktemp)
./build/release/rialto_server > "$server_log" 2>&1
```

With the server running, open a second terminal in the repository root. Capture the client output to files and print each measured summary.

```sh
log_dir=$(mktemp -d)
./build/release/rialto_client 10 100 > "$log_dir/warmup.log"
for run in 1 2 3; do
    ./build/release/rialto_client 10 1000 > "$log_dir/run-$run.log"
    tail -n 1 "$log_dir/run-$run.log"
done
```
