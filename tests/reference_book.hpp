#pragma once
#include <algorithm>
#include <vector>

#include "types.hpp"

// Deliberately slow and simple: one vector in arrival order, scanned for everything.
struct ReferenceBook {
    struct Resting {
        OrderId id;
        Side side;
        Price price;
        Qty qty;
    };
    std::vector<Resting> orders;

    bool contains(OrderId id) const {
        return std::any_of(orders.begin(), orders.end(), [&](const Resting& o) { return o.id == id; });
    }

    // Kind of order is chosen by the caller: a market order passes the widest limit and rest = false.
    Status submit(OrderId id, Side side, Price limit, Qty qty, bool rest, std::vector<Trade>& trades) {
        if (qty <= 0 || qty > kMaxQty) return Status::BadQty;
        if (limit <= 0 || limit > kMaxPrice) return Status::BadPrice;
        if (contains(id)) return Status::DuplicateId;
        while (qty > 0) {
            Resting* best = nullptr;
            for (Resting& o : orders) {
                if (o.side == side) continue;
                if (side == Side::Buy ? o.price > limit : o.price < limit) continue;
                // Strict comparison keeps the earliest order at the best price.
                if (!best || (side == Side::Buy ? o.price < best->price : o.price > best->price)) best = &o;
            }
            if (!best) break;
            const Qty traded = std::min(qty, best->qty);
            if (side == Side::Buy) trades.push_back({id, best->id, best->price, traded});
            else trades.push_back({best->id, id, best->price, traded});
            qty -= traded;
            best->qty -= traded;
            std::erase_if(orders, [](const Resting& o) { return o.qty == 0; });
        }
        if (qty > 0 && rest) orders.push_back({id, side, limit, qty});
        return Status::Ok;
    }

    Status replace(const std::vector<OrderId>& old_ids, const std::vector<NewOrder>& fresh,
                   std::vector<Trade>& trades) {
        ReferenceBook copy = *this;  // roll back by never committing the copy
        for (std::size_t i = 0; i < fresh.size(); ++i) {
            const NewOrder& o = fresh[i];
            if (o.qty <= 0 || o.qty > kMaxQty) return Status::BadQty;
            if (o.price <= 0 || o.price > kMaxPrice) return Status::BadPrice;
            if (contains(o.id)) return Status::DuplicateId;
            for (std::size_t j = 0; j < i; ++j)
                if (fresh[j].id == o.id) return Status::DuplicateId;
        }
        for (const OrderId id : old_ids) copy.cancel(id);
        for (const NewOrder& o : fresh) copy.submit(o.id, o.side, o.price, o.qty, true, trades);
        *this = copy;
        return Status::Ok;
    }

    Status cancel(OrderId id) {
        return std::erase_if(orders, [&](const Resting& o) { return o.id == id; }) ? Status::Ok
                                                                                  : Status::UnknownId;
    }
};
