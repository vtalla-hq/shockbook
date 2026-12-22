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
    // A market order is an immediate-or-cancel order with the least restrictive limit.
    return ioc(id, side, side == Side::Buy ? kMaxPrice : 1, qty, trades);
}

Status OrderBook::ioc(OrderId id, Side side, Price limit, Qty qty, std::vector<Trade>& trades) {
    if (const Status s = check(id, limit, qty); s != Status::Ok) return s;
    match(id, side, limit, qty, trades);
    return Status::Ok;
}

Qty OrderBook::match(OrderId id, Side side, Price limit, Qty qty, std::vector<Trade>& trades) {
    const bool buying = side == Side::Buy;
    Levels& opposite = buying ? asks_ : bids_;

    while (qty > 0 && !opposite.empty()) {
        // Best price for the incoming order: lowest ask when buying, highest bid when selling.
        const auto level = buying ? opposite.begin() : std::prev(opposite.end());
        const Price price = level->first;
        if (buying ? price > limit : price < limit) break;

        Order& resting = level->second.front();
        const Qty traded = std::min(qty, resting.qty);
        trades.push_back(buying ? Trade{id, resting.id, price, traded}
                                : Trade{resting.id, id, price, traded});
        qty -= traded;
        resting.qty -= traded;

        if (resting.qty == 0) {
            index_.erase(resting.id);  // before pop_front: `resting` dies with its node
            level->second.pop_front();
            if (level->second.empty()) opposite.erase(level);
        }
    }
    return qty;
}

Status OrderBook::add(OrderId id, Side side, Price price, Qty qty, std::vector<Trade>& trades) {
    if (const Status s = check(id, price, qty); s != Status::Ok) return s;
    const Qty left = match(id, side, price, qty, trades);
    if (left == 0) return Status::Ok;

    Levels& own = side == Side::Buy ? bids_ : asks_;
    const auto level = own.try_emplace(price).first;  // finds the level or creates an empty one
    level->second.push_back({id, left});
    index_[id] = {side, level, std::prev(level->second.end())};
    return Status::Ok;
}

Status OrderBook::cancel(OrderId id) {
    const auto found = index_.find(id);
    if (found == index_.end()) return Status::UnknownId;
    const Location where = found->second;
    where.level->second.erase(where.order);
    if (where.level->second.empty()) (where.side == Side::Buy ? bids_ : asks_).erase(where.level);
    index_.erase(found);
    return Status::Ok;
}

Status OrderBook::replace(std::span<const OrderId> old_ids, std::span<const NewOrder> new_orders,
                          std::vector<Trade>& trades) {
    if (const Status s = check_all(*this, new_orders); s != Status::Ok) return s;
    for (const OrderId id : old_ids) cancel(id);
    for (const NewOrder& o : new_orders) add(o.id, o.side, o.price, o.qty, trades);
    return Status::Ok;
}
