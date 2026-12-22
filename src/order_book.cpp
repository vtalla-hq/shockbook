#include "order_book.hpp"

#include <algorithm>
#include <iterator>

std::optional<Price> OrderBook::best_bid() const {
    if (bids_.empty()) return std::nullopt;
    return bids_.rbegin()->first;
}

std::optional<Price> OrderBook::best_ask() const {
    if (asks_.empty()) return std::nullopt;
    return asks_.begin()->first;
}

Status OrderBook::check(OrderId id, Price price, Qty qty) const {
    if (qty <= 0 || qty > kMaxQty) return Status::BadQty;
    if (price <= 0 || price > kMaxPrice) return Status::BadPrice;
    if (contains(id)) return Status::DuplicateId;
    return Status::Ok;
}

Status OrderBook::market(OrderId id, Side side, Qty qty, std::vector<Trade>& trades) {
    // A market order is an order with the least restrictive limit whose remainder never rests.
    const Price limit = side == Side::Buy ? kMaxPrice : 1;
    if (const Status s = check(id, limit, qty); s != Status::Ok) return s;
    match(id, side, limit, qty, trades);
    return Status::Ok;
}

// TODO(you): the three functions below. Hints are in tests/test_book.cpp, one test per rule.

Qty OrderBook::match(OrderId, Side, Price, Qty qty, std::vector<Trade>&) {
    return qty;
}

Status OrderBook::add(OrderId id, Side, Price price, Qty qty, std::vector<Trade>&) {
    return check(id, price, qty);
}

Status OrderBook::cancel(OrderId) {
    return Status::UnknownId;
}
