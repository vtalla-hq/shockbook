#pragma once
#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "types.hpp"

// Limit order book with price-time priority. Trades are appended to the caller's vector.
class OrderBook {
public:
    // Profiling showed ID lookups walking bucket chains, so trade memory for shorter chains.
    OrderBook() { index_.max_load_factor(0.25f); }
    OrderBook(const OrderBook&) = delete;  // index_ holds iterators into this object's own maps
    OrderBook& operator=(const OrderBook&) = delete;

    using Level = std::list<Order>;          // front = oldest
    using Levels = std::map<Price, Level>;   // lowest price first; empty levels are erased

    Status add(OrderId id, Side side, Price price, Qty qty, std::vector<Trade>& trades);
    Status market(OrderId id, Side side, Qty qty, std::vector<Trade>& trades);
    // Immediate-or-cancel: trade what is possible within the limit, discard the rest.
    Status ioc(OrderId id, Side side, Price limit, Qty qty, std::vector<Trade>& trades);
    Status cancel(OrderId id);

    // Atomic cancel-replace. If any new order is bad nothing changes; otherwise every old order is
    // cancelled before any new one is added. Old IDs that have already filled are skipped.
    Status replace(std::span<const OrderId> old_ids, std::span<const NewOrder> new_orders,
                   std::vector<Trade>& trades);

    // Would this order be accepted right now?
    Status check(OrderId id, Price price, Qty qty) const;

    std::optional<Price> best_bid() const;
    std::optional<Price> best_ask() const;

    const Levels& bids() const { return bids_; }
    const Levels& asks() const { return asks_; }
    bool contains(OrderId id) const { return index_.contains(id); }
    std::size_t size() const { return index_.size(); }

private:
    // Where a resting order lives. List and map iterators stay valid when other elements change.
    struct Location {
        Side side;
        Levels::iterator level;
        Level::iterator order;
    };

    // Trade an incoming order against the other side, no worse than `limit`. Returns what is left.
    Qty match(OrderId id, Side side, Price limit, Qty qty, std::vector<Trade>& trades);

    Levels bids_;
    Levels asks_;
    std::unordered_map<OrderId, Location> index_;
};
