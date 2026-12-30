# Rialto

A C++20 exchange simulator with price-time matching, a binary TCP gateway, live market data, and journal replay.

## Run Rialto

Requires Linux, CMake 3.20 or later, and a C++20 compiler. From the repository root, build and start the server.

```sh
cmake --preset release
cmake --build --preset release
./build/release/bin/rialto_server
```

In a second terminal, run `./build/release/bin/rialto_client --interactive`.

| Command | Action |
| --- | --- |
| `buy 100 10` | Buy 10 units at 100 ticks. |
| `sell 101 5` | Sell 5 units at 101 ticks. |
| `market buy 5` or `market sell 5` | Trade 5 units at the available prices. |
| `cancel 1` | Cancel order 1 on this connection. |
| `subscribe` | Request a snapshot and stream level and trade updates. |
| `help` or `quit` | List commands or close the connection. |

Resting orders survive client disconnects. Add `--tick-size-cents 5` to interactive mode to display dollar prices. Enter prices in ticks.

| Server option | Behavior |
| --- | --- |
| `--journal <path>` | Record commands, including rejected orders. Use a new file path. |
| `--max-resting-orders <count>` | Cap the book. A new limit order at capacity receives reason 4. |
| `--min-price <ticks>`, `--max-price <ticks>` | Set inclusive price bounds. An out-of-range order receives reason 1 and its ID can be retried. |
| `--spsc-commands` | Use the single-producer, single-consumer command queue. The mutex-backed queue is the default. |
| `--no-tcp-nodelay`, `--tcp-nodelay` | Disable or explicitly enable the server's default `TCP_NODELAY` setting. |

## Trade and replay demo

Start a journalled server in the first terminal after building.

```sh
demo_dir=$(mktemp -d)
./build/release/bin/rialto_server --journal "$demo_dir/session.bin"
```

From a second terminal at the repository root, place a bid, then sell into it from a new connection.

```sh
printf 'buy 100 10\nquit\n' | ./build/release/bin/rialto_client --interactive
printf 'market sell 4\nsubscribe\nquit\n' | ./build/release/bin/rialto_client --interactive
```

The sell fills 4 units at 100. The live snapshot contains one bid and zero asks.

```text
SNAP_BEGIN watermark=8
SNAP_LEVEL side=bid price=100 quantity=6
SNAP_END watermark=8
```

Press **Ctrl+C** in the first terminal to flush the journal, then replay it from that terminal.

```sh
./build/release/bin/rialto_replay "$demo_dir/session.bin"
```

```text
Last command replayed: 3
Bids (1)
  6 at 100
Asks (0)
```

Replay uses the capacity and price bounds saved in the journal. It reports a truncated final record and recovers through the last complete command.

## Layout and tests

| Source | Purpose | Build output |
| --- | --- | --- |
| `apps/` | Server, client, and journal replay | `build/release/bin/` |
| `include/rialto/` | Engine, book, queues, protocol, and journal | |
| `tests/` | Unit, differential, and TCP tests | `build/dev/tests/` |
| `benchmarks/` | Order-book and TCP benchmarks | `build/release/benchmarks/` |
| `examples/` | Order-book demo and TCP echo programs | `build/dev/examples/` |

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

Build the examples on request with `cmake --build --preset dev --target rialto echo_server echo_client`.

## Benchmarks

Release builds used GCC 13.3.0 with `-O3 -DNDEBUG` on Linux x86-64 with an AMD Ryzen 7 6800H. Tables report medians unless noted.

### Run

| Command after building | Workload |
| --- | --- |
| `./build/release/bin/rialto_client 10 1000` | 1,000 buy/cancel cycles over TCP. Latency measures buy submission through `RESTED`. |
| `./build/release/bin/rialto_client --fixed-rate 5 10000` | 10,000 buys scheduled 5 µs apart over TCP. Completed buys stay resting. |
| `./build/release/benchmarks/order_book_bench` | 10,000 limit-sell and market-buy pairs in process. |
| `./build/release/benchmarks/capped_order_book_bench` | 1 million cancel-and-replace cycles at one price, with 1,024 slots. Also reports setup and initial fill time. |
| `./build/release/benchmarks/fixed_rate_queues_bench` | Five alternating mutex/SPSC pairs at 200,000 offered buys/s, with `TCP_NODELAY` enabled. Starts its own servers. |

```sh
cmake --build --preset release --target order_book_bench capped_order_book_bench fixed_rate_queues_bench
```

The queue runner writes `build/release/fixed-rate-queues.json`. Use `--pairs 1 --buys 10` for a smoke test or `--cpus 2 4 6` to pin the gateway, worker, and client.

### TCP buy/cancel

These comparisons used three trials per version, with 100 warmup cycles and 1,000 measured cycles per client.

| Single-client server | Buy p50 (µs) | Buy p95 (µs) |
| --- | ---: | ---: |
| Synchronous (`9f00967`) | 27 | 45 |
| Engine worker (`ae9c0da`) | 41 | 61 |

| Two-client comparison | Server or queue | Buy p50 / p95, client 1 (µs) | Buy p50 / p95, client 2 (µs) | Wall time (ms) | Cycles/s | Server CPU (ms) | Context switches |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Threading | Synchronous (`9f00967`) | 25 / 50 | 25 / 43 | 66.17 | 30,226 | 57.97 | 451 |
| Threading | Threaded (`3d0b678`) | 28 / 42 | 28 / 43 | 67.10 | 29,808 | 71.09 | 6,125 |
| Queue (`b68d812`) | Mutex | 27 / 37 | 27 / 36 | 64.13 | 31,186 | | |
| Queue (`b68d812`) | SPSC | 28 / 40 | 28 / 37 | 64.85 | 30,838 | | |

Grouped reply wakeups (`3d0b678` to `bf451d4`) showed no repeatable speedup. CPU and switch counts came from the process CPU clock and Linux `/proc`.

| Run order | Wall time before to after (ms) | Server CPU before to after (ms) | Context switches before to after |
| --- | ---: | ---: | ---: |
| Old build first | 99.54 to 68.75 | 108.24 to 73.95 | 6,088 to 6,034 |
| New build first | 67.94 to 101.88 | 71.69 to 109.87 | 6,097 to 6,101 |
| Alternating, pinned cores | 66.20 to 95.42 | 70.76 to 101.79 | 6,092 to 6,083 |

### TCP fixed-rate buys

Each trial sent 10,000 buys from an empty book. Send lateness measures the scheduled time through the last byte accepted by the socket. Send-to-`RESTED` measures from that point to the complete reply. Achieved throughput uses the interval from the first scheduled send to the last `RESTED`.

| Comparison | Offered buys/s | Mode | Achieved buys/s | Send lateness p95 (µs) | Send-to-`RESTED` p95 (µs) | Scheduled-to-`RESTED` p95 (µs) |
| --- | ---: | --- | ---: | ---: | ---: | ---: |
| Rate sweep (`9b48c86`) | 10,000 | Mutex | 10,000 | 69 | | 209 |
| Rate sweep (`9b48c86`) | 40,000 | Mutex | 39,997 | 58 | | 22,430 |
| Rate sweep (`9b48c86`) | 200,000 | Mutex | 110,823 | 38 | | 5,921 |
| Latency rerun, trial 1 | 40,000 | Mutex | 39,997.4 | 40 | 86 | 112 |
| Latency rerun, trial 2 | 40,000 | Mutex | 39,991.6 | 57 | 22,015 | 22,026 |
| Latency rerun, trial 3 | 40,000 | Mutex | 39,995.7 | 58 | 22,436 | 22,448 |
| TCP setting | 40,000 | `TCP_NODELAY` off | 39,996.2 | | 254 | |
| TCP setting | 40,000 | `TCP_NODELAY` on | 39,996.7 | | 55 | |
| TCP setting | 200,000 | `TCP_NODELAY` off | 110,042 | 41 | 5,739 | |
| TCP setting | 200,000 | `TCP_NODELAY` on | 199,844 | 28 | 120 | |
| Queue, `TCP_NODELAY` on | 200,000 | Mutex | 199,759.9 | 29 | 112 | |
| Queue, `TCP_NODELAY` on | 200,000 | SPSC | 199,812.3 | 39 | 155 | |

The initial sweep used three trials per rate. The TCP and queue comparisons used five alternating pairs. At 40,000 buys/s, the roughly 22 ms p95 spikes appeared after the send completed. With `TCP_NODELAY` enabled, those spikes went from 2 of 5 trials to 0 of 5. At 200,000 buys/s, switching to SPSC left throughput near 199,800 buys/s and raised median send-to-`RESTED` p95 from 112 µs to 155 µs.

### Capped order book

The benchmark kept 1,024 bids at one price, cancelling the oldest bid and adding a new one each cycle. Each trial warmed up for 100,000 cycles before timing 1 million cycles on one pinned CPU.

| Change | Revisions | Median cycles/s before to after | Other results |
| --- | --- | ---: | --- |
| Preallocate order storage | `788b42c` to `5bde99f` | 16,548,659 to 14,037,668 | 15.2% lower throughput. Median time 60.43 to 71.24 ms. |
| Store FIFO links in pool slots | `097dd2c` to `91f39fc` | 13,665,834 to 17,703,240 | 29.5% higher throughput over the rerun baseline. Median time 73.18 to 56.49 ms. |
| Reserve the capped order ID index | `91f39fc` to `a752f3c` | 18.05M to 18.17M | Initial fill took 6.7% less time (54.31 to 50.68 µs). Steady-state throughput changed by 0.7%. |

The pool and FIFO comparisons used eight trials per version. Index reservation used 20, with median setup plus fill falling from 63.11 µs to 52.95 µs.
