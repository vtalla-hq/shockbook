# Shockbook

A C++20 exchange simulator that asks: **when surprise news hits, which exchange rules best protect the traders
providing liquidity: normal continuous matching, an asymmetric speed bump, or frequent batch auctions?**

[See the results page](https://shockbook-taupe.vercel.app)

![Cost of trading at break-even](results/break_even.png)

**In this model:**

- Under continuous matching, a market maker who is 50 µs slower than the snipers has to charge a half spread of
  20 ticks to break even. With a speed bump longer than that 50 µs, 1 tick is enough. A bump that is too short does nothing.
- Batch auctions also help, but how much depends on how the auction breaks ties between prices. With several snipers
  and a price that moves against the surplus side, they outbid each other and a sniped quote costs almost nothing.
  With one sniper there is nobody to outbid, so the gain comes only from fewer snipes and longer batches help more.
- Protection is not free: ordinary traders wait, about half the batch interval or the full length of the bump.

These results describe this model, not real markets.

## How it works

The market has a public value `V` that jumps by `J` ticks on news. One market maker quotes `V ± s`. Snipers race to hit
the stale quote before the market maker can move it. Noise traders send small market orders at random times.
Messages take a fixed latency to arrive. [SPEC.md](SPEC.md) has the exact rules.

| File | What it does |
|---|---|
| [src/order_book.cpp](src/order_book.cpp) | Continuous matching with price-time priority |
| [src/auction.cpp](src/auction.cpp) | Uniform-price batch auction |
| [src/simulator.cpp](src/simulator.cpp) | Event loop, traders, P&L |
| [src/experiments.cpp](src/experiments.cpp) | Every experiment behind the tables below |

## Run it

Needs Linux (or WSL), CMake 3.24+, a C++20 compiler and Python 3. Developed with GCC 15.2.

```bash
python3 -m venv .venv && . .venv/bin/activate && pip install -r requirements.txt
./scripts/reproduce.sh     # build, test, rerun every experiment, redraw charts and the tables below
```

Tests only, with AddressSanitizer and UBSan:

```bash
cmake -S . -B build-san -DSANITIZE=ON && cmake --build build-san -j 4 && ctest --test-dir build-san --output-on-failure
```

## Results

### Break-even spread

The smallest half spread `s` (whole ticks, minimum 1) at which the market maker's mean trading P&L is not negative.
A fixed spread hides the real effect, because a market maker who gets sniped would charge more. The range runs
from the first spread that is not significantly loss-making to the first whose whole 95% interval is at least zero. `J` = 100, quote size 10, about 20 noise orders per news event.

<!-- break_even -->
| Scenario | Design | Break-even half spread (range) | Maker P&L there | Snipe rate | Cost per unit | Mean wait |
|---|---|---|---|---|---|---|
| Snipers 50 us faster (N = 3) | Continuous | 20 (20-20) | 3 ± 2 | 100.0% | 20.00 | 0 ms |
| Snipers 50 us faster (N = 3) | Speed bump 20 us | 20 (20-20) | 2 ± 2 | 100.0% | 20.00 | 0.02 ms |
| Snipers 50 us faster (N = 3) | Speed bump 100 us | 1 (1-1) | 40 ± 0 | 0.0% | 1.00 | 0.1 ms |
| Snipers 50 us faster (N = 3) | Batch 0.1 ms (last price) | 8 (7-8) | 38 ± 6 | 49.6% | 12.30 | 0.05 ms |
| Snipers 50 us faster (N = 3) | Batch 1 ms (last price) | 1 (1-1) | 184 ± 4 | 5.0% | 5.85 | 0.5 ms |
| Snipers 50 us faster (N = 3) | Batch 10 ms (last price) | 1 (1-1) | 215 ± 3 | 0.5% | 5.82 | 5 ms |
| Snipers 50 us faster (N = 3) | Batch 100 ms (last price) | 1 (1-1) | 176 ± 4 | 0.0% | 6.55 | 50 ms |
| Snipers 50 us faster (N = 3) | Batch 0.1 ms (surplus) | 1 (1-1) | 35 ± 0 | 49.6% | 1.00 | 0.05 ms |
| Snipers 50 us faster (N = 3) | Batch 1 ms (surplus) | 1 (1-1) | 39 ± 0 | 5.0% | 0.99 | 0.5 ms |
| Snipers 50 us faster (N = 3) | Batch 10 ms (surplus) | 1 (1-1) | 37 ± 0 | 0.5% | 0.93 | 5 ms |
| Snipers 50 us faster (N = 3) | Batch 100 ms (surplus) | 1 (1-1) | 22 ± 0 | 0.0% | 0.58 | 50 ms |
| Snipers 50 us faster (N = 1) | Continuous | 20 (20-20) | 3 ± 2 | 100.0% | 20.00 | 0 ms |
| Snipers 50 us faster (N = 1) | Speed bump 20 us | 20 (20-20) | 2 ± 2 | 100.0% | 20.00 | 0.02 ms |
| Snipers 50 us faster (N = 1) | Speed bump 100 us | 1 (1-1) | 40 ± 0 | 0.0% | 1.00 | 0.1 ms |
| Snipers 50 us faster (N = 1) | Batch 0.1 ms (last price) | 8 (7-8) | 38 ± 6 | 49.6% | 12.30 | 0.05 ms |
| Snipers 50 us faster (N = 1) | Batch 1 ms (last price) | 1 (1-1) | 185 ± 4 | 5.0% | 5.85 | 0.5 ms |
| Snipers 50 us faster (N = 1) | Batch 10 ms (last price) | 1 (1-1) | 219 ± 3 | 0.5% | 5.82 | 5 ms |
| Snipers 50 us faster (N = 1) | Batch 100 ms (last price) | 1 (1-1) | 204 ± 4 | 0.0% | 6.55 | 50 ms |
| Snipers 50 us faster (N = 1) | Batch 0.1 ms (surplus) | 11 (11-12) | 0 ± 5 | 49.6% | 10.99 | 0.05 ms |
| Snipers 50 us faster (N = 1) | Batch 1 ms (surplus) | 2 (2-2) | 31 ± 2 | 5.0% | 1.99 | 0.5 ms |
| Snipers 50 us faster (N = 1) | Batch 10 ms (surplus) | 1 (1-1) | 33 ± 1 | 0.5% | 0.93 | 5 ms |
| Snipers 50 us faster (N = 1) | Batch 100 ms (surplus) | 1 (1-1) | 22 ± 0 | 0.0% | 0.58 | 50 ms |
<!-- /break_even -->

Two more scenarios, equal speed and a faster market maker, are in [results/break_even.csv](results/break_even.csv).

A break-even of 1 means the search hit its floor: the model has no other cost of making a market, so these rows show
that sniping no longer sets the spread, not that real spreads would be one tick. The market maker still earns a profit there.

**Why "last price" batches still cost traders more than their spread.** That rule picks the price closest to the
previous auction's. After `V` drops, a lone market buy order trades near the old, higher price even though sellers are
left over. The market maker gains from this, so its low break-even spread is partly paid for by noise traders.
The "surplus" rule removes the effect. Compare designs on **cost per unit**, not on the spread alone.

### Fixed spread, all metrics

`s` = 10, `J` = 100, three snipers 50 µs faster. P&L is in tick-units per news event, averaged over 200 seeds.

<!-- summary -->
| Design | Snipe rate | Maker vs noise | Maker vs snipers | Maker trading P&L (95%) | Two-sided | Recovery | Noise cost | Noise wait |
|---|---|---|---|---|---|---|---|---|
| Continuous | 100.0% | 401 | -900 | -498 ± 0.9 | 99.995% | 0.1 ms | 10.00 | 0 ms |
| Speed bump 20 us | 100.0% | 401 | -900 | -498 ± 0.9 | 99.997% | 0.1 ms | 10.00 | 0.02 ms |
| Speed bump 100 us | 0.0% | 401 | 0 | 401 ± 0.9 | 100.000% | 0.1 ms | 10.00 | 0.1 ms |
| Batch 0.1 ms (last price) | 49.7% | 569 | -447 | 121 ± 5.4 | 99.999% | 0.15 ms | 14.17 | 0.05 ms |
| Batch 1 ms (last price) | 4.9% | 571 | -44 | 528 ± 3.6 | 100.000% | 0.598 ms | 14.24 | 0.5 ms |
| Batch 10 ms (last price) | 0.5% | 517 | -4 | 513 ± 2.8 | 100.000% | 5.11 ms | 12.94 | 5 ms |
| Batch 100 ms (last price) | 0.0% | 246 | 0 | 245 ± 1.6 | 99.999% | 50 ms | 6.38 | 50 ms |
| Batch 0.1 ms (surplus) | 49.7% | 401 | -5 | 396 ± 0.9 | 99.999% | 0.15 ms | 9.99 | 0.05 ms |
| Batch 1 ms (surplus) | 4.9% | 398 | 0 | 397 ± 0.9 | 100.000% | 0.598 ms | 9.91 | 0.5 ms |
| Batch 10 ms (surplus) | 0.5% | 371 | 0 | 371 ± 0.9 | 100.000% | 5.11 ms | 9.24 | 5 ms |
| Batch 100 ms (surplus) | 0.0% | 217 | 0 | 217 ± 0.6 | 99.999% | 50 ms | 5.45 | 50 ms |
<!-- /summary -->

While both sides are quoted, the spread is always 2`s`, because one market maker sets both prices in one message.
What changes is how long a side is missing, and how long the quote takes to recover after news. In long batches the noise
cost falls below `s` because buyers and sellers in the same batch trade with each other.

### Speed bump against continuous matching

Same news and noise in both designs, so differences are paired by seed. The number of seeds (153) comes from a
separate 30-seed pilot aiming for a 95% half-width of 10 tick-units. Three snipers, `s` = 10; the full grid is in
[results/fixed_spread.csv](results/fixed_spread.csv).

![Market maker's gain from a speed bump](results/fixed_spread.png)

<!-- fixed -->
| Jump | Maker is slower by | Bump D | Snipe rate, continuous | Snipe rate, bump | Maker gain from bump (95%) |
|---|---|---|---|---|---|
| 10 | 50 µs | 10 µs | 0.0% | 0.0% | 0.00 ± 0.00 |
| 10 | 50 µs | 60 µs | 0.0% | 0.0% | 0.00 ± 0.01 |
| 10 | 50 µs | 500 µs | 0.0% | 0.0% | 0.00 ± 0.02 |
| 100 | -20 µs | 10 µs | 0.0% | 0.0% | 0.03 ± 0.05 |
| 100 | -20 µs | 60 µs | 0.0% | 0.0% | 0.08 ± 0.10 |
| 100 | -20 µs | 500 µs | 0.0% | 0.0% | 0.05 ± 0.09 |
| 100 | 0 µs | 10 µs | 75.4% | 0.0% | 678.49 ± 4.47 |
| 100 | 0 µs | 60 µs | 75.4% | 0.0% | 678.53 ± 4.46 |
| 100 | 0 µs | 500 µs | 75.4% | 0.0% | 678.50 ± 4.48 |
| 100 | 50 µs | 10 µs | 100.0% | 100.0% | -0.01 ± 0.04 |
| 100 | 50 µs | 60 µs | 100.0% | 0.0% | 899.67 ± 0.17 |
| 100 | 50 µs | 500 µs | 100.0% | 0.0% | 899.71 ± 0.13 |
| 100 | 200 µs | 10 µs | 100.0% | 100.0% | 0.00 ± 0.03 |
| 100 | 200 µs | 60 µs | 100.0% | 100.0% | -0.09 ± 0.12 |
| 100 | 200 µs | 500 µs | 100.0% | 0.0% | 899.09 ± 0.24 |
<!-- /fixed -->

**Where the "better" design does not help.** With `J` = 10 (no bigger than `s`), with a market maker who is already
faster, or with a bump shorter than the latency gap, the bump gains nothing, and every noise order still waits `D`.

### Known answers

Snipe rates that can be worked out by hand, 20,000 news events each. The tests fail if any falls outside its 99% interval.
Two cases that differ only in design can show the same number because they share random draws.

<!-- known -->
| Case | Expected | Measured | Allowed (99%) |
|---|---|---|---|
| No news | 0.0000 | 0.0000 | ± 0.0000 |
| Jump no bigger than the half spread | 0.0000 | 0.0000 | ± 0.0000 |
| Continuous, snipers faster | 1.0000 | 1.0000 | ± 0.0000 |
| Continuous, market maker faster | 0.0000 | 0.0000 | ± 0.0000 |
| Continuous, equal latency, N = 1 | 0.5000 | 0.4980 | ± 0.0091 |
| Continuous, equal latency, N = 3 | 0.7500 | 0.7427 | ± 0.0079 |
| Continuous, equal latency, N = 10 | 0.9091 | 0.9106 | ± 0.0052 |
| Speed bump longer than the latency gap | 0.0000 | 0.0000 | ± 0.0000 |
| Speed bump equal to the latency gap, N = 3 | 0.7500 | 0.7427 | ± 0.0079 |
| Speed bump shorter than the latency gap | 1.0000 | 1.0000 | ± 0.0000 |
| Batch, latency gap 1/2 of the interval | 0.5000 | 0.4973 | ± 0.0091 |
| Batch, latency gap 1/20 of the interval | 0.0500 | 0.0494 | ± 0.0040 |
| Batch, latency gap equal to the interval | 1.0000 | 1.0000 | ± 0.0000 |
| Batch, equal latency, 1 ns interval | 0.0000 | 0.0000 | ± 0.0000 |
| Batch, market maker faster | 0.0000 | 0.0000 | ± 0.0000 |
<!-- /known -->

## Order book benchmark

AMD Ryzen 7 5800X under WSL2, GCC 15.2.0, `-O3 -DNDEBUG`. One million operations after a 10,000 order
prefill, seed 42: 52% limit orders, 38% cancels, 10% market orders. Orders are generated before timing starts. Medians of 5
repetitions; the latencies include the timer's own overhead, shown in the last column.

<!-- bench -->
| Version | Orders/s | p50 (ns) | p99 (ns) | p99.9 (ns) | Timer overhead, p50 (ns) |
|---|---|---|---|---|---|
| Baseline | 15.1779M | 71 | 190 | 300 | 20 |
| Index load factor 0.25 | 16.9737M | 70 | 170 | 270 | 20 |
<!-- /bench -->

`perf` showed that ID lookups walking hash bucket chains were the largest group of hot instructions across `add` and `cancel`. The one change was
a lower maximum load factor for the ID index: more memory, shorter chains. The profile is in
[results/profile_baseline.txt](results/profile_baseline.txt).

Rerun with `./scripts/bench.sh`. For the baseline, run `git checkout bench-baseline`, build with `-DBENCH=ON` and run `bench_book`.

## Assumptions and limits

- One market maker, one asset, constant latencies and one jump size. News is public and never overlaps.
- Noise traders do not trade less when the spread widens. Real ones would, which matters most for the break-even result.
- The market maker ignores inventory risk. Its P&L here leaves out gains and losses on held inventory when `V` jumps;
  these average zero by construction, and the summary CSV reports them with intervals.
- Break-even is a zero-profit condition for one market maker. There is no competition between market makers and no
  cost of investing in speed.
- The speed bump also delays noise traders, and here that costs them only time.

## Credits

The question and the batch auction idea come from Eric Budish, Peter Cramton and John Shim,
["The High-Frequency Trading Arms Race: Frequent Batch Auctions as a Market Design Response"](https://doi.org/10.1093/qje/qjv027),
*Quarterly Journal of Economics* 130(4), 2015. This project is a simulation inspired by that paper, not a new theory.

Read for design ideas; no code was copied: [liquibook](https://github.com/enewhuis/liquibook) (reporting trades as events),
[CppTrader](https://github.com/chronoxor/CppTrader) (MIT, separating order generation from timing),
[Limit-Order-Book](https://github.com/brprojects/Limit-Order-Book) (MIT, an index from order ID to its place in the book) and
[ABIDES](https://github.com/jpmorganchase/abides-jpmc-public) (BSD 3-Clause, per-agent message latency).
Tests use [doctest](https://github.com/doctest/doctest) and benchmarks use [Google Benchmark](https://github.com/google/benchmark).
