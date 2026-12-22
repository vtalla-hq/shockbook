#pragma once
#include <optional>
#include <span>
#include <vector>

#include "rng.hpp"
#include "types.hpp"

// Frequent batch auction: orders collect until clear(), then trade at one uniform price.
class Auction {
public:
    struct Entry {
        NewOrder order;
        bool rests;  // false: gone after the next auction, filled or not
    };

    // `reference` stands in for the previous clearing price until the first trade.
    explicit Auction(Price reference, TieBreak rule = TieBreak::LastPrice)
        : last_price_(reference), rule_(rule) {}

    Status add(OrderId id, Side side, Price price, Qty qty);
    Status ioc(OrderId id, Side side, Price limit, Qty qty);
    Status market(OrderId id, Side side, Qty qty);
    Status cancel(OrderId id);
    Status replace(std::span<const OrderId> old_ids, std::span<const NewOrder> new_orders);
    Status check(OrderId id, Price price, Qty qty) const;

    // Run the auction. Returns the clearing price, or nothing if no orders cross.
    std::optional<Price> clear(Rng& rng, std::vector<Trade>& trades);

    // Best resting limit orders; orders waiting for one auction only are not quotes.
    std::optional<Price> best_bid() const;
    std::optional<Price> best_ask() const;

    const std::vector<Entry>& entries() const { return entries_; }

private:
    Status insert(NewOrder order, bool rests);
    std::vector<Entry> entries_;
    Price last_price_;
    TieBreak rule_;
};

struct Clearing {
    Price price;
    Qty volume;
};

// Most volume, then least imbalance, then (Surplus rule only) against the surplus, then closest to
// `last`, then lowest.
std::optional<Clearing> clearing_price(const std::vector<Auction::Entry>& entries, Price last,
                                       TieBreak rule = TieBreak::LastPrice);
