#pragma once
#include <cstdint>

using Price = std::int64_t;  // ticks
using Qty = std::int64_t;
using OrderId = std::uint64_t;
using Time = std::int64_t;  // nanoseconds

// Caps keep every price * quantity and quantity * quantity product inside 64 bits.
inline constexpr Price kMaxPrice = 1'000'000'000;
inline constexpr Qty kMaxQty = 1'000'000;

enum class Side { Buy, Sell };

enum class Status { Ok, BadQty, BadPrice, DuplicateId, UnknownId };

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
