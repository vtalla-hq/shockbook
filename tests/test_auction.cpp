#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <map>

#include "auction.hpp"

using Trades = std::vector<Trade>;

namespace {

std::map<OrderId, Qty> filled(const Trades& trades) {
    std::map<OrderId, Qty> out;
    for (const Trade& t : trades) {
        out[t.buy] += t.qty;
        out[t.sell] += t.qty;
    }
    return out;
}

}  // namespace

TEST_CASE("orders that do not cross do not trade and carry over") {
    Auction a(100);
    Rng rng(1);
    Trades trades;
    a.add(1, Side::Buy, 99, 5);
    a.add(2, Side::Sell, 101, 5);
    CHECK(!a.clear(rng, trades));
    CHECK(trades.empty());
    CHECK(a.best_bid() == 99);
    CHECK(a.best_ask() == 101);
}

TEST_CASE("everyone trades at one price") {
    // Demand: 10 at 102 or less, 5 more at 101. Supply: 8 from 99, 8 more from 101.
    // At 99..100 volume is 8; at 101 it is min(15, 16) = 15; at 102 it is 10. So 101 wins.
    Auction a(50);
    Rng rng(1);
    Trades trades;
    a.add(1, Side::Buy, 102, 10);
    a.add(2, Side::Buy, 101, 5);
    a.add(3, Side::Sell, 99, 8);
    a.add(4, Side::Sell, 101, 8);
    CHECK(a.clear(rng, trades) == 101);
    for (const Trade& t : trades) CHECK(t.price == 101);
    CHECK(filled(trades) == std::map<OrderId, Qty>{{1, 10}, {2, 5}, {3, 8}, {4, 7}});
    REQUIRE(a.entries().size() == 1);  // one unit of order 4 carries over
    CHECK(a.entries()[0].order.qty == 1);
}

TEST_CASE("clearing price tie-breaks, one at a time") {
    const auto price = [](std::vector<NewOrder> orders, Price last) {
        std::vector<Auction::Entry> entries;
        for (const NewOrder& o : orders) entries.push_back({o, true});
        return clearing_price(entries, last)->price;
    };
    // Any price in 90..110 trades 5 with no imbalance: take the closest to the last price.
    const std::vector<NewOrder> flat{{1, Side::Buy, 110, 5}, {2, Side::Sell, 90, 5}};
    CHECK(price(flat, 100) == 100);
    CHECK(price(flat, 200) == 110);
    CHECK(price(flat, 10) == 90);
    // Volume is 5 everywhere in 90..110, but above 100 the extra 3 units of demand are gone.
    const std::vector<NewOrder> uneven{{1, Side::Buy, 110, 5}, {3, Side::Buy, 100, 3}, {2, Side::Sell, 90, 5}};
    CHECK(price(uneven, 95) == 101);
}

TEST_CASE("the surplus rule moves the price against the longer side") {
    const auto price = [](std::vector<NewOrder> orders, Price last) {
        std::vector<Auction::Entry> entries;
        for (const NewOrder& o : orders) entries.push_back({o, true});
        return clearing_price(entries, last, TieBreak::Surplus)->price;
    };
    // A quote of 90 / 110 with 10 on each side, and a last price far above it.
    const NewOrder bid{1, Side::Buy, 90, 10}, ask{2, Side::Sell, 110, 10};
    CHECK(price({bid, ask, {3, Side::Buy, kMaxPrice, 2}}, 200) == 110);   // sellers left over: down to the ask
    CHECK(price({bid, ask, {3, Side::Sell, 1, 2}}, 200) == 90);           // buyers left over: up to the bid
    CHECK(price({bid, ask, {3, Side::Buy, kMaxPrice, 12}}, 200) == 110);  // a market order names no price to rise to
    CHECK(price({{3, Side::Buy, kMaxPrice, 2}, {4, Side::Sell, 1, 5}}, 200) == 200);  // nobody names a price
    // Two snipers after V jumps to 200 bid each other up, one takes what the ask offers.
    const NewOrder first{3, Side::Buy, 199, 10}, second{4, Side::Buy, 199, 10};
    CHECK(price({bid, ask, first, second}, 100) == 199);
    CHECK(price({bid, ask, first}, 100) == 110);  // a lone sniper leaves no surplus, so the last price decides
    // The last-price rule instead leaves a lone market buyer paying the old price.
    const std::vector<Auction::Entry> entries{{bid, true}, {ask, true}, {{3, Side::Buy, kMaxPrice, 2}, false}};
    CHECK(clearing_price(entries, 200, TieBreak::LastPrice)->price == 200);
}

TEST_CASE("the marginal price is rationed pro rata, better prices fill first") {
    Auction a(100);
    Rng rng(1);
    Trades trades;
    a.add(1, Side::Buy, 105, 4);
    a.add(2, Side::Buy, 100, 10);
    a.add(3, Side::Buy, 100, 30);
    a.add(4, Side::Sell, 100, 12);
    CHECK(a.clear(rng, trades) == 100);
    // 4 go to order 1, and the other 8 split 10:30.
    CHECK(filled(trades) == std::map<OrderId, Qty>{{1, 4}, {2, 2}, {3, 6}, {4, 12}});
}

TEST_CASE("leftover units go to a random order, evenly over many draws") {
    Rng rng(7);
    std::map<OrderId, Qty> wins;
    const int runs = 30'000;
    for (int i = 0; i < runs; ++i) {
        Auction a(100);
        Trades trades;
        for (OrderId id = 1; id <= 3; ++id) a.add(id, Side::Buy, 100, 5);
        a.add(4, Side::Sell, 100, 1);
        a.clear(rng, trades);
        REQUIRE(trades.size() == 1);
        ++wins[trades[0].buy];
    }
    // Four standard deviations of a binomial with p = 1/3.
    for (OrderId id = 1; id <= 3; ++id) CHECK(std::abs(wins[id] - runs / 3) < 4 * 82);
}

TEST_CASE("the last clearing price carries over to the next auction") {
    Auction a(100);
    Rng rng(1);
    Trades trades;
    a.add(1, Side::Buy, 150, 5);
    a.add(2, Side::Sell, 150, 5);
    CHECK(a.clear(rng, trades) == 150);
    a.add(3, Side::Buy, 200, 5);
    a.add(4, Side::Sell, 90, 5);
    CHECK(a.clear(rng, trades) == 150);  // anywhere in 90..200 ties; the original 100 is forgotten
}

TEST_CASE("buyers and sellers are paired at random") {
    Rng rng(3);
    std::map<OrderId, int> partner;
    for (int i = 0; i < 200; ++i) {
        Auction a(100);
        Trades trades;
        a.add(1, Side::Buy, 101, 5);
        a.add(2, Side::Buy, 100, 5);
        a.add(3, Side::Sell, 99, 5);
        a.add(4, Side::Sell, 100, 5);
        a.clear(rng, trades);
        for (const Trade& t : trades)
            if (t.buy == 1) ++partner[t.sell];
    }
    CHECK(partner[3] > 50);
    CHECK(partner[4] > 50);
}

TEST_CASE("market and IOC orders last one auction") {
    Auction a(100);
    Rng rng(1);
    Trades trades;
    a.market(1, Side::Buy, 5);
    a.ioc(2, Side::Sell, 200, 5);
    a.cancel(2);
    CHECK(!a.clear(rng, trades));
    CHECK(a.entries().empty());

    a.add(3, Side::Sell, 104, 2);
    a.market(4, Side::Buy, 5);
    CHECK(!a.best_bid());  // a waiting market order is not a quote
    CHECK(a.clear(rng, trades) == 104);
    CHECK(filled(trades) == std::map<OrderId, Qty>{{3, 2}, {4, 2}});
    CHECK(a.entries().empty());
}

TEST_CASE("the auction rejects bad orders and replaces atomically") {
    Auction a(100);
    CHECK(a.add(1, Side::Buy, 100, 0) == Status::BadQty);
    CHECK(a.add(1, Side::Buy, 0, 1) == Status::BadPrice);
    CHECK(a.add(1, Side::Buy, 90, 1) == Status::Ok);
    CHECK(a.market(1, Side::Buy, 1) == Status::DuplicateId);
    CHECK(a.cancel(9) == Status::UnknownId);
    const std::vector<OrderId> old_ids{1};
    CHECK(a.replace(old_ids, std::vector<NewOrder>{{2, Side::Buy, 95, 1}, {3, Side::Sell, 0, 1}}) == Status::BadPrice);
    CHECK(a.best_bid() == 90);
    CHECK(a.replace(old_ids, std::vector<NewOrder>{{2, Side::Buy, 95, 1}, {3, Side::Sell, 105, 1}}) == Status::Ok);
    CHECK(a.best_bid() == 95);
    CHECK(a.entries().size() == 2);
}

TEST_CASE("20,000 random auctions match a brute-force price search and the allocation rules") {
    Rng rng(99);
    int traded = 0;
    for (int run = 0; run < 20'000; ++run) {
        const Price last = 1 + rng.below(40);
        const TieBreak rule = rng.below(2) ? TieBreak::LastPrice : TieBreak::Surplus;
        Auction a(last, rule);
        const std::int64_t n = 2 + rng.below(8);
        for (std::int64_t i = 1; i <= n; ++i) {
            const auto id = static_cast<OrderId>(i);
            const Side side = rng.below(2) ? Side::Buy : Side::Sell;
            const Qty qty = 1 + rng.below(12);
            if (rng.below(6) == 0) a.market(id, side, qty);
            else a.add(id, side, 1 + rng.below(40), qty);
        }
        const auto before = a.entries();

        // The surplus rule never moves the price past the outermost real limit.
        Price lowest = 45, highest = 1;
        for (const auto& e : before) {
            if (e.order.price == (e.order.side == Side::Buy ? kMaxPrice : 1)) continue;
            lowest = std::min(lowest, e.order.price);
            highest = std::max(highest, e.order.price);
        }
        // Every tick from low to high; replacing only when strictly better keeps the lower price.
        const auto preferred = [&](Price p, Price old, Qty surplus) {
            const bool pushes = rule == TieBreak::Surplus && lowest <= highest;
            if (pushes && surplus > 0) return p <= highest;  // scanning upwards
            if (pushes && surplus < 0) return old < lowest && p <= lowest;
            return std::abs(p - last) < std::abs(old - last);
        };
        Price best_price = 0;
        Qty best_volume = 0, best_imbalance = 0;
        for (Price p = 1; p <= 45; ++p) {
            Qty demand = 0, supply = 0;
            for (const auto& e : before) {
                if (e.order.side == Side::Buy && e.order.price >= p) demand += e.order.qty;
                if (e.order.side == Side::Sell && e.order.price <= p) supply += e.order.qty;
            }
            const Qty volume = std::min(demand, supply), imbalance = std::abs(demand - supply);
            if (volume == 0 || volume < best_volume) continue;
            if (volume == best_volume &&
                (imbalance > best_imbalance || (imbalance == best_imbalance && !preferred(p, best_price, demand - supply))))
                continue;
            best_price = p;
            best_volume = volume;
            best_imbalance = imbalance;
        }

        Trades trades;
        const auto price = a.clear(rng, trades);
        REQUIRE(price.value_or(0) == best_price);
        auto got = filled(trades);
        Qty volume = 0;
        for (const Trade& t : trades) volume += t.qty;
        REQUIRE(volume == best_volume);
        for (const auto& e : before) {
            const Qty mine = got[e.order.id];
            REQUIRE(mine <= e.order.qty);
            if (mine > 0) REQUIRE((e.order.side == Side::Buy ? e.order.price >= *price : e.order.price <= *price));
            for (const auto& other : before) {
                if (other.order.side != e.order.side) continue;
                const bool better = e.order.side == Side::Buy ? other.order.price > e.order.price
                                                              : other.order.price < e.order.price;
                if (better && mine > 0) REQUIRE(got[other.order.id] == other.order.qty);
                // Same price: shares differ from exact pro rata by less than one unit.
                if (other.order.price == e.order.price)
                    REQUIRE(std::abs(mine * other.order.qty - got[other.order.id] * e.order.qty) <
                            e.order.qty + other.order.qty);
            }
        }
        // What is left must not cross.
        if (a.best_bid() && a.best_ask()) REQUIRE(*a.best_bid() < *a.best_ask());
        traded += price.has_value();
    }
    CHECK(traded > 10'000);
}
