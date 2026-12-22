// Order book benchmark. The order stream is generated before any timing starts.
#include <benchmark/benchmark.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

#include "order_book.hpp"
#include "rng.hpp"

namespace {

using Clock = std::chrono::steady_clock;

enum class Kind { Add, Cancel, Market };
struct Op {
    Kind kind;
    Side side;
    OrderId id;
    Price price;
    Qty qty;
};

constexpr int kPrefill = 10'000;
constexpr int kOps = 1'000'000;

// Reuses one small trade buffer, as a caller would. Letting it grow would time page faults instead.
void apply(OrderBook& book, const Op& op, std::vector<Trade>& trades) {
    trades.clear();
    if (op.kind == Kind::Add) book.add(op.id, op.side, op.price, op.qty, trades);
    else if (op.kind == Kind::Cancel) book.cancel(op.id);
    else book.market(op.id, op.side, op.qty, trades);
}

// 10% market orders; the rest are cancels with probability live / (2 * kPrefill), otherwise limit
// orders (1 in 10 marketable). Cancelling more when the book is fuller keeps its depth steady.
// The first kPrefill entries are limit orders that fill the book and are never timed.
std::vector<Op> make_workload() {
    Rng rng(42);
    OrderBook book;  // tracks which orders are live so cancels hit real ones
    std::vector<OrderId> ids;
    std::vector<Trade> trades;
    std::vector<Op> ops;
    ops.reserve(kPrefill + kOps);
    for (OrderId id = 1; id <= kPrefill + kOps; ++id) {
        const Side side = rng.below(2) ? Side::Buy : Side::Sell;
        Op op{Kind::Add, side, id, 0, 1 + rng.below(19)};
        const bool timed = id > kPrefill;
        if (timed && rng.below(10) == 0) {
            op.kind = Kind::Market;
        } else if (timed && rng.below(2 * kPrefill) < static_cast<std::int64_t>(book.size())) {
            op.kind = Kind::Cancel;
            do {  // skip orders that have since filled
                const auto i = static_cast<std::size_t>(rng.below(static_cast<std::int64_t>(ids.size())));
                op.id = std::exchange(ids[i], ids.back());
                ids.pop_back();
            } while (!book.contains(op.id));
        } else {
            const Price away = rng.below(10) ? 1 + rng.below(50) : -rng.below(5);
            op.price = side == Side::Buy ? 10'000 - away : 10'000 + away;
            ids.push_back(id);
        }
        apply(book, op, trades);
        ops.push_back(op);
    }
    const auto count = [&](Kind k) {
        return std::to_string(std::count_if(ops.begin() + kPrefill, ops.end(),
                                            [&](const Op& op) { return op.kind == k; }));
    };
    benchmark::AddCustomContext("workload", "seed 42, " + std::to_string(kPrefill) + " order prefill, then " +
        count(Kind::Add) + " limit, " + count(Kind::Cancel) + " cancel, " + count(Kind::Market) +
        " market; " + std::to_string(book.size()) + " orders resting at the end");
    return ops;
}

const std::vector<Op>& workload() {
    static const std::vector<Op> ops = make_workload();
    return ops;
}

void prefill(OrderBook& book, std::vector<Trade>& trades) {
    for (int i = 0; i < kPrefill; ++i) apply(book, workload()[static_cast<std::size_t>(i)], trades);
}

// Whole stream under one timer: no per-order timer cost.
void Throughput(benchmark::State& state) {
    std::vector<Trade> trades;
    trades.reserve(1'000);
    for (auto _ : state) {
        OrderBook book;
        prefill(book, trades);
        const auto start = Clock::now();
        for (std::size_t i = kPrefill; i < workload().size(); ++i) apply(book, workload()[i], trades);
        const std::chrono::duration<double> took = Clock::now() - start;
        state.SetIterationTime(took.count());
        benchmark::DoNotOptimize(trades.data());
    }
    state.SetItemsProcessed(state.iterations() * kOps);
}
BENCHMARK(Throughput)->UseManualTime()->Unit(benchmark::kMillisecond)->Iterations(5)->Repetitions(5);

double percentile(std::vector<std::int64_t>& v, double p) {
    const auto k = static_cast<std::ptrdiff_t>(p * static_cast<double>(v.size() - 1));
    std::nth_element(v.begin(), v.begin() + k, v.end());
    return static_cast<double>(v[static_cast<std::size_t>(k)]);
}

// Each order timed on its own. The figures include the timer; its own cost is reported beside them.
void Latency(benchmark::State& state) {
    std::vector<Trade> trades;
    trades.reserve(1'000);
    std::vector<std::int64_t> ns, timer;
    ns.reserve(kOps);
    timer.reserve(kOps);
    for (auto _ : state) {
        ns.clear();
        timer.clear();
        for (int i = 0; i < kOps; ++i) {
            const auto start = Clock::now();
            timer.push_back((Clock::now() - start).count());
        }
        OrderBook book;
        prefill(book, trades);
        for (std::size_t i = kPrefill; i < workload().size(); ++i) {
            const auto start = Clock::now();
            apply(book, workload()[i], trades);
            ns.push_back((Clock::now() - start).count());
        }
    }
    state.counters["p50_ns"] = percentile(ns, 0.50);
    state.counters["p99_ns"] = percentile(ns, 0.99);
    state.counters["p99.9_ns"] = percentile(ns, 0.999);
    state.counters["timer_p50_ns"] = percentile(timer, 0.50);
}
BENCHMARK(Latency)->Unit(benchmark::kMillisecond)->Iterations(1)->Repetitions(5);

}  // namespace

int main(int argc, char** argv) {
    benchmark::AddCustomContext("compiler", COMPILER);
    benchmark::AddCustomContext("flags", FLAGS);
    workload();  // generate the orders before anything is timed
    benchmark::Initialize(&argc, argv);
    benchmark::RunSpecifiedBenchmarks();
}
