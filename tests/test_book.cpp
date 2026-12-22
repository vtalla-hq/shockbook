#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "order_book.hpp"
#include "reference_book.hpp"
#include "rng.hpp"

using Trades = std::vector<Trade>;

TEST_CASE("a limit order with nothing to match rests") {
    OrderBook book;
    Trades trades;
    CHECK(book.add(1, Side::Buy, 99, 5, trades) == Status::Ok);
    CHECK(book.add(2, Side::Sell, 101, 5, trades) == Status::Ok);
    CHECK(trades.empty());
    CHECK(book.best_bid() == 99);
    CHECK(book.best_ask() == 101);
    CHECK(book.size() == 2);
}

TEST_CASE("trades happen at the resting order's price") {
    OrderBook book;
    Trades trades;
    book.add(1, Side::Sell, 100, 5, trades);
    book.add(2, Side::Buy, 105, 5, trades);
    CHECK(trades == Trades{{2, 1, 100, 5}});
    CHECK(book.size() == 0);
    CHECK(book.asks().empty());  // the emptied level is gone

    trades.clear();
    book.add(3, Side::Buy, 100, 5, trades);
    book.add(4, Side::Sell, 95, 5, trades);
    CHECK(trades == Trades{{3, 4, 100, 5}});
}

TEST_CASE("better prices trade first, then older orders at the same price") {
    OrderBook book;
    Trades trades;
    book.add(1, Side::Sell, 101, 1, trades);
    book.add(2, Side::Sell, 100, 1, trades);
    book.add(3, Side::Sell, 100, 1, trades);
    book.add(4, Side::Buy, 101, 3, trades);
    CHECK(trades == Trades{{4, 2, 100, 1}, {4, 3, 100, 1}, {4, 1, 101, 1}});

    trades.clear();
    book.add(5, Side::Buy, 98, 1, trades);
    book.add(6, Side::Buy, 99, 1, trades);
    book.add(7, Side::Buy, 99, 1, trades);
    book.add(8, Side::Sell, 98, 3, trades);
    CHECK(trades == Trades{{6, 8, 99, 1}, {7, 8, 99, 1}, {5, 8, 98, 1}});
}

TEST_CASE("a partly filled resting order keeps its place in the queue") {
    OrderBook book;
    Trades trades;
    book.add(1, Side::Sell, 100, 5, trades);
    book.add(2, Side::Sell, 100, 5, trades);
    book.add(3, Side::Buy, 100, 2, trades);
    book.add(4, Side::Buy, 100, 4, trades);
    CHECK(trades == Trades{{3, 1, 100, 2}, {4, 1, 100, 3}, {4, 2, 100, 1}});
    CHECK(book.asks().at(100).front().qty == 4);
}

TEST_CASE("the unfilled part of an incoming limit order rests at its limit") {
    OrderBook book;
    Trades trades;
    book.add(1, Side::Sell, 100, 2, trades);
    book.add(2, Side::Sell, 103, 2, trades);
    book.add(3, Side::Buy, 102, 5, trades);
    CHECK(trades == Trades{{3, 1, 100, 2}});
    CHECK(book.best_bid() == 102);
    CHECK(book.bids().at(102).front().qty == 3);
    CHECK(book.best_ask() == 103);
}

TEST_CASE("a market order sweeps levels and its remainder is discarded") {
    OrderBook book;
    Trades trades;
    book.add(1, Side::Sell, 100, 2, trades);
    book.add(2, Side::Sell, 200, 2, trades);
    CHECK(book.market(3, Side::Buy, 10, trades) == Status::Ok);
    CHECK(trades == Trades{{3, 1, 100, 2}, {3, 2, 200, 2}});
    CHECK(book.size() == 0);
    CHECK(book.market(4, Side::Sell, 10, trades) == Status::Ok);  // empty book
    CHECK(trades.size() == 2);
    CHECK(book.size() == 0);
}

TEST_CASE("cancel removes only that order and erases an empty level") {
    OrderBook book;
    Trades trades;
    book.add(1, Side::Buy, 99, 1, trades);
    book.add(2, Side::Buy, 99, 1, trades);
    book.add(3, Side::Buy, 99, 1, trades);
    CHECK(book.cancel(2) == Status::Ok);
    CHECK(book.cancel(2) == Status::UnknownId);
    book.market(4, Side::Sell, 5, trades);
    CHECK(trades == Trades{{1, 4, 99, 1}, {3, 4, 99, 1}});
    book.add(5, Side::Buy, 99, 1, trades);
    CHECK(book.cancel(5) == Status::Ok);
    CHECK(book.bids().empty());
}

TEST_CASE("cancelling an unknown or already filled ID reports it") {
    OrderBook book;
    Trades trades;
    CHECK(book.cancel(42) == Status::UnknownId);
    book.add(1, Side::Buy, 99, 1, trades);
    book.add(2, Side::Sell, 99, 1, trades);
    CHECK(book.cancel(1) == Status::UnknownId);
    CHECK(book.cancel(2) == Status::UnknownId);
}

TEST_CASE("bad orders are rejected and change nothing") {
    OrderBook book;
    Trades trades;
    book.add(1, Side::Sell, 100, 5, trades);
    CHECK(book.add(2, Side::Buy, 100, 0, trades) == Status::BadQty);
    CHECK(book.add(2, Side::Buy, 100, -1, trades) == Status::BadQty);
    CHECK(book.add(2, Side::Buy, 100, kMaxQty + 1, trades) == Status::BadQty);
    CHECK(book.add(2, Side::Buy, 0, 5, trades) == Status::BadPrice);
    CHECK(book.add(2, Side::Buy, -3, 5, trades) == Status::BadPrice);
    CHECK(book.add(2, Side::Buy, kMaxPrice + 1, 5, trades) == Status::BadPrice);
    CHECK(book.add(1, Side::Buy, 100, 5, trades) == Status::DuplicateId);
    CHECK(book.market(2, Side::Buy, 0, trades) == Status::BadQty);
    CHECK(book.market(1, Side::Buy, 5, trades) == Status::DuplicateId);
    CHECK(trades.empty());
    CHECK(book.size() == 1);
    CHECK(book.asks().at(100).front().qty == 5);
}

namespace {

// Every resting order in priority order, so two books can be compared directly.
std::vector<Trade> flatten(const OrderBook& book) {
    std::vector<Trade> out;  // reusing Trade as {id, side, price, qty}
    for (const auto& [price, level] : book.bids())
        for (const Order& o : level) out.push_back({o.id, 0, price, o.qty});
    for (const auto& [price, level] : book.asks())
        for (const Order& o : level) out.push_back({o.id, 1, price, o.qty});
    return out;
}

std::vector<Trade> flatten(const ReferenceBook& book) {
    std::vector<ReferenceBook::Resting> orders = book.orders;
    std::stable_sort(orders.begin(), orders.end(), [](const auto& a, const auto& b) {
        return a.side != b.side ? a.side < b.side : a.price < b.price;
    });
    std::vector<Trade> out;
    for (const auto& o : orders) out.push_back({o.id, o.side == Side::Sell, o.price, o.qty});
    return out;
}

Qty total(const Trades& v) {
    Qty sum = 0;
    for (const Trade& t : v) sum += t.qty;
    return sum;
}

}  // namespace

TEST_CASE("200,000 random operations agree with the slow reference book") {
    OrderBook book;
    ReferenceBook ref;
    Rng rng(20270116);
    OrderId next_id = 1;
    Trades got, want;
    std::size_t total_trades = 0, cancels = 0, rejects = 0;

    for (int op = 0; op < 200'000; ++op) {
        got.clear();
        want.clear();
        const Qty before = total(flatten(book));
        const Side side = rng.below(2) ? Side::Buy : Side::Sell;
        const Qty qty = rng.below(50) == 0 ? -rng.below(2) : 1 + rng.below(20);
        // Mostly new IDs, sometimes an old one to provoke duplicates.
        const OrderId id = rng.below(20) ? next_id++ : static_cast<OrderId>(1 + rng.below(static_cast<std::int64_t>(next_id)));
        const std::int64_t action = rng.below(10);
        Status a, b;
        Qty expected_after = before;

        if (action < 5) {
            const Price price = rng.below(50) == 0 ? 0 : 90 + rng.below(21);
            a = book.add(id, side, price, qty, got);
            b = ref.submit(id, side, price, qty, true, want);
            if (a == Status::Ok) expected_after += qty - 2 * total(got);
        } else if (action < 7) {
            a = book.market(id, side, qty, got);
            b = ref.submit(id, side, side == Side::Buy ? kMaxPrice : 1, qty, false, want);
            if (a == Status::Ok) expected_after -= total(got);
        } else {
            // Usually a live order, sometimes any ID.
            OrderId victim = id;
            if (!ref.orders.empty() && rng.below(10))
                victim = ref.orders[static_cast<std::size_t>(rng.below(static_cast<std::int64_t>(ref.orders.size())))].id;
            for (const auto& o : ref.orders)
                if (o.id == victim) expected_after -= o.qty;
            a = book.cancel(victim);
            b = ref.cancel(victim);
            cancels += a == Status::Ok;
        }

        REQUIRE(a == b);
        REQUIRE(got == want);
        const auto state = flatten(book);
        REQUIRE(state == flatten(ref));                       // same orders, same priority
        REQUIRE(total(state) == expected_after);              // quantity conserved
        if (book.best_bid() && book.best_ask()) REQUIRE(*book.best_bid() < *book.best_ask());
        for (const auto* side_levels : {&book.bids(), &book.asks()})
            for (const auto& [price, level] : *side_levels) REQUIRE(!level.empty());
        REQUIRE(book.size() == state.size());                 // index and book hold the same IDs
        for (const Trade& o : state) REQUIRE(book.contains(o.buy));
        total_trades += got.size();
        rejects += a != Status::Ok;
    }
    // Guard against a workload that quietly stops exercising something.
    CHECK(total_trades > 10'000);
    CHECK(cancels > 10'000);
    CHECK(rejects > 1'000);
}
