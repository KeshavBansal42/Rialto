# Rialto

Rialto is a local exchange simulator with an in-memory order book and a binary TCP gateway.

## Place orders from the terminal

Build and start the server from the repository root.

```sh
cmake -S . -B build
cmake --build build --target rialto_server rialto_client
./build/rialto_server
```

Run `./build/rialto_server --spsc-commands` to use the single-producer, single-consumer queue for commands sent from the gateway to the engine worker.

In a second terminal, run `./build/rialto_client --interactive`.

Add `--tick-size-cents 5` to display prices in dollars. For example, a bid at 101 ticks displays as `$5.05`. Enter order prices in ticks.

| Command | Action |
| --- | --- |
| `buy 100 10` | Place a limit buy for 10 at 100 ticks. |
| `sell 101 5` | Place a limit sell for 5 at 101 ticks. |
| `market buy 5` or `market sell 5` | Buy or sell at the best available prices. |
| `cancel 1` | Cancel order 1 on this connection. |
| `subscribe` | Request a fresh book snapshot and stream live level and trade updates. |
| `help` or `quit` | List commands or close the connection. |

The client prints the ID assigned to each new order. The server leaves resting orders in the book when a client disconnects, so cancel them from the same connection before quitting if you want to clear them.

To see a trade, place `buy 100 10` in one client. Open another interactive client and run `subscribe`, then `market sell 4`. The second client sees the trade and a `LEVEL` update for 6 units at 100. The first client can cancel those 6 units with `cancel 1`.

On a fresh server, run `./build/rialto_client --fixed-rate 100 3` to send three buys for 10 units at 100 ticks, scheduled 100 µs apart on one connection. The client reads replies while sends are pending. It reports p50 and p95 from each planned send time through `RESTED` and separately measures send lateness through the moment the socket accepts the order's last byte. The buys remain in the book after disconnect.

The offered rate is one buy per scheduled interval. The achieved rate divides the number of completed buys by the time from the first planned send to the last `RESTED`.

## Record a session

Start the server with a fresh journal path.

```sh
./build/rialto_server --journal session.bin
```

The journal records commands in engine order, including orders the engine rejects. Press Ctrl+C to shut down and flush the journal.

To limit the whole book to two resting orders, start the server with a fresh path and a capacity.

```sh
./build/rialto_server --journal capped-session.bin --max-resting-orders 2
```

At capacity, new limit orders receive rejection reason 4. Version 2 journals store the configured limit so replay can apply the same rule. Replay reads version 1 journals with unlimited capacity.

Set inclusive limit-order prices in ticks with `--min-price` and `--max-price`.

```sh
./build/rialto_server --journal bounded-session.bin --min-price 100 --max-price 200
```

Out-of-range limit orders receive rejection reason 1 and can be retried with the same ID. Each flag is optional. The defaults are 1 tick and the largest signed 64-bit price. Version 3 journals store custom price bounds and any configured capacity. Replay uses the default price bounds for version 1 and 2 journals.

Replay the saved journal to print the last command and final bid and ask levels.

```sh
cmake --build build --target rialto_replay
./build/rialto_replay session.bin
```

A truncated final record produces a warning and the book rebuilt through the last complete command. A format error or a command sequence gap exits with an error.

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

## Release TCP benchmark for grouped reply wakeups

Compared the threaded server before the change (`3d0b678`) and after it (`bf451d4`) using the two-client workload and timing methods above. Each measured trial completed 2,000 buy-and-cancel cycles, 1,000 per client. The benchmark used a 100-cycle warmup per client. In the fixed-core pass, the gateway, engine worker, and two clients each ran on a distinct physical core.

Each row shows the medians of three trials per version.

| Run setup | Wall time before → after (ms) | Server CPU time before → after (ms) | Context switches before → after |
| --- | ---: | ---: | ---: |
| Old build first | 99.54 → 68.75 | 108.24 → 73.95 | 6,088 → 6,034 |
| New build first | 67.94 → 101.88 | 71.69 → 109.87 | 6,097 → 6,101 |
| Fixed CPU cores, alternating order | 66.20 → 95.42 | 70.76 → 101.79 | 6,092 → 6,083 |

The benchmark showed no repeatable speedup. Wall and CPU time moved in opposite directions when the run order changed. Context switches changed by less than 1% in every pass. Every trial ended with an empty book.

## Release TCP benchmark for the SPSC command queue

Compared the default mutex-backed command queue with `--spsc-commands` using the same Release server and client binaries from `b68d812`. The gateway, engine worker, and two clients ran on separate physical cores. Each mode ran three trials with a fresh server, alternating which mode ran first. Each client warmed up with 100 buy/cancel cycles, then completed 1,000 measured cycles of buying 10 units at 100 and cancelling the order.

The table shows medians across the three trials. Client latency covers buy submission through `RESTED`. Wall time runs from launching the two measured clients until both exit, including the cancels. Combined throughput counts 2,000 completed cycles per trial. Every trial ended with an empty book.

| Command queue | Client 1 p50 / p95 (µs) | Client 2 p50 / p95 (µs) | Wall time (ms) | Combined cycles/s |
| --- | ---: | ---: | ---: | ---: |
| Mutex-backed | 27 / 37 | 27 / 36 | 64.13 | 31,186 |
| SPSC | 28 / 40 | 28 / 37 | 64.85 | 30,838 |

The SPSC command queue showed **no consistent speedup**. Median combined throughput was **1.1% lower**, and the faster mode varied across trials.

## Release capped order-book benchmark

Compared the engine before order-pool integration (`788b42c`) with the pooled engine (`5bde99f`) using the same benchmark source from `097dd2c`. Both builds used GCC 13.3.0 with `-O3 -DNDEBUG` on an AMD Ryzen 7 6800H running Linux x86-64.

Each cycle cancelled the oldest bid and placed a new bid for 10 units at 100 ticks, keeping 1,024 bids resting at the same price between cycles. Each trial warmed up for 100,000 cycles, then timed 1,000,000 cycles starting from a freshly filled book. The benchmark verified that the book still held 1,024 bids totaling 10,240 units. Both versions ran eight trials pinned to CPU 8, alternating which version ran first.

| Order storage | Median time for 1,000,000 cycles (ms) | Median cycles/s |
| --- | ---: | ---: |
| Before pool integration | 60.43 | 16,548,659 |
| With the order pool | 71.24 | 14,037,668 |

The order pool had **15.2% lower throughput** on this workload. That version still allocated a list node for each resting order.

To reproduce the comparison, build the same benchmark against each revision's headers. Run each binary eight times on the same available CPU, alternating which version runs first.

```sh
bench_dir=$(mktemp -d)
git show 097dd2c:benchmarks/capped_order_book_bench.cpp > "$bench_dir/bench.cpp"
for revision in 788b42c 5bde99f; do
    mkdir "$bench_dir/$revision"
    git archive "$revision" include | tar -x -C "$bench_dir/$revision"
    c++ -std=gnu++20 -O3 -DNDEBUG -I"$bench_dir/$revision/include" \
        "$bench_dir/bench.cpp" -o "$bench_dir/$revision/bench"
done
taskset -c 8 "$bench_dir/788b42c/bench"
taskset -c 8 "$bench_dir/5bde99f/bench"
```

### FIFO links in the capped order pool

Reran the pooled book at `097dd2c` alongside the version that stores FIFO links in the slots (`91f39fc`). The comparison used the same Release flags, capacity, workload, and warmup. Both versions ran eight trials pinned to CPU 8, alternating which version ran first.

| Capped FIFO storage | Median time for 1,000,000 cycles (ms) | Median cycles/s |
| --- | ---: | ---: |
| Separate list nodes, baseline rerun | 73.18 | 13,665,834 |
| Links stored in pool slots | 56.49 | 17,703,240 |

Throughput rose from **13.67M to 17.70M cycles/s**, a **29.5% increase** over the baseline rerun. The new result also exceeded the original pooled measurement of 14.04M cycles/s by 26.1%.

To reproduce this comparison, use revisions `097dd2c` and `91f39fc` in the commands above.

### Reserving the capped order ID index

Compared `91f39fc` with `a752f3c`, which reserves hash-table buckets for the configured capacity when it creates the order book. Both versions used the benchmark source from `a752f3c` with the same Release flags and 1,024-order workload. The benchmark timed book construction, the first 1,024 inserts, and the steady-state cycles separately after warmup. Both versions ran 20 trials pinned to CPU 8, alternating which version ran first.

| Median metric | Before reservation | With reservation |
| --- | ---: | ---: |
| Book setup (µs) | 8.82 | 1.82 |
| Initial fill (µs) | 54.31 | 50.68 |
| Setup and initial fill (µs) | 63.11 | 52.95 |
| Steady-state throughput (million cycles/s) | 18.05 | 18.17 |

The initial fill took **6.7% less time**. The new regression test verified that the index kept the same bucket count across all 1,024 inserts. Steady-state throughput was **essentially unchanged**, with a measured increase of **0.7%**. The setup timings reflect construction after warmup, when allocator state can affect the measurement.

To reproduce this comparison, use the benchmark source from `a752f3c` and build it against the headers from `91f39fc` and `a752f3c` using the commands above. Run each version 20 times, alternating which runs first.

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
