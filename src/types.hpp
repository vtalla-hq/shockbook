#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

using Price = std::int64_t;  // ticks
using Qty = std::int64_t;
using OrderId = std::uint64_t;
using Time = std::int64_t;  // nanoseconds

// Caps keep every price * quantity and quantity * quantity product inside 64 bits.
inline constexpr Price kMaxPrice = 1'000'000'000;
inline constexpr Qty kMaxQty = 1'000'000;

enum class Side { Buy, Sell };

enum class Status { Ok, BadQty, BadPrice, DuplicateId, UnknownId };

// How a batch auction chooses between prices with the same volume and imbalance.
enum class TieBreak {
    LastPrice,  // closest to the previous clearing price
    Surplus,    // against the longer side: up if buyers are left over, down if sellers are
};

struct NewOrder {
    OrderId id;
    Side side;
    Price price;
    Qty qty;
};

// A resting order. Its side and price come from where it is stored.
struct Order {
    OrderId id;
    Qty qty;  // still unfilled
};

struct Trade {
    OrderId buy;
    OrderId sell;
    Price price;
    Qty qty;
    bool operator==(const Trade&) const = default;
};

// First problem found in a group of orders that must be accepted together, or Ok.
template <class Book>
Status check_all(const Book& book, std::span<const NewOrder> orders) {
    for (std::size_t i = 0; i < orders.size(); ++i) {
        if (const Status s = book.check(orders[i].id, orders[i].price, orders[i].qty); s != Status::Ok) return s;
        for (std::size_t j = 0; j < i; ++j)
            if (orders[j].id == orders[i].id) return Status::DuplicateId;
    }
    return Status::Ok;
}
