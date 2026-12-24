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

To reproduce the run, build and launch the server from the repository root.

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
