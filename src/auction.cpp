#include "auction.hpp"

#include <algorithm>
#include <cstdlib>
#include <tuple>
#include <utility>

namespace {

struct Fill {
    OrderId id;
    Qty qty;
};

// Split `available` units over orders at the same price: pro rata rounded down, then one unit each
// to randomly chosen orders until nothing is left.
std::vector<Fill> ration(std::vector<NewOrder> level, Qty level_total, Qty available, Rng& rng) {
    rng.shuffle(level);
    std::vector<Fill> fills;
    Qty left = available;
    for (const NewOrder& o : level) {
        fills.push_back({o.id, available * o.qty / level_total});
        left -= fills.back().qty;
    }
    // Rounding loses less than one unit per order that did not divide evenly, so one pass is enough.
    for (std::size_t i = 0; left > 0; ++i) {
        if (available * level[i].qty % level_total == 0) continue;
        ++fills[i].qty;
        --left;
    }
    return fills;
}

// Give `volume` units to one side, best price first. Only the last level reached can be rationed.
std::vector<Fill> allocate(const std::vector<Auction::Entry>& entries, Side side, Qty volume, Rng& rng) {
    std::vector<NewOrder> orders;
    for (const auto& e : entries)
        if (e.order.side == side) orders.push_back(e.order);
    std::stable_sort(orders.begin(), orders.end(), [side](const NewOrder& a, const NewOrder& b) {
        return side == Side::Buy ? a.price > b.price : a.price < b.price;
    });

    std::vector<Fill> fills;
    for (auto level = orders.begin(); volume > 0 && level != orders.end();) {
        const auto end = std::find_if(level, orders.end(), [&](const NewOrder& o) { return o.price != level->price; });
        Qty total = 0;
        for (auto o = level; o != end; ++o) total += o->qty;
        const Qty available = std::min(volume, total);
        for (const Fill& f : ration({level, end}, total, available, rng))
            if (f.qty > 0) fills.push_back(f);
        volume -= available;
        level = end;
    }
    return fills;
}

}  // namespace

std::optional<Clearing> clearing_price(const std::vector<Auction::Entry>& entries, Price last, TieBreak rule) {
    // The surplus rule moves the price only as far as a real limit; market orders name no price.
    Price lowest = kMaxPrice, highest = 1;
    for (const auto& [o, rests] : entries) {
        if (o.price == (o.side == Side::Buy ? kMaxPrice : 1)) continue;
        lowest = std::min(lowest, o.price);
        highest = std::max(highest, o.price);
    }
    const auto against_surplus = [&](Price p, Qty surplus) -> Price {
        if (rule == TieBreak::LastPrice || surplus == 0 || lowest > highest) return 0;  // no limits at all
        if (surplus > 0) return p <= highest ? -p : p;
        return p >= lowest ? p : 2 * kMaxPrice - p;
    };

    // Demand and supply only change just past an order's limit, so the best price is at a limit, one
    // tick either side of one, or the last price itself.
    std::vector<Price> candidates{last};
    for (const auto& e : entries)
        for (const Price p : {e.order.price - 1, e.order.price, e.order.price + 1})
            if (p >= 1 && p <= kMaxPrice) candidates.push_back(p);

    using Score = std::tuple<Qty, Qty, Price, Price, Price>;  // smaller is better
    std::optional<Score> best;
    for (const Price p : candidates) {
        Qty demand = 0, supply = 0;
        for (const auto& [o, rests] : entries) {
            if (o.side == Side::Buy && o.price >= p) demand += o.qty;
            if (o.side == Side::Sell && o.price <= p) supply += o.qty;
        }
        const Score score{-std::min(demand, supply), std::abs(demand - supply),
                          against_surplus(p, demand - supply), std::abs(p - last), p};
        if (!best || score < *best) best = score;
    }
    const Qty negative_volume = std::get<0>(*best);
    if (negative_volume == 0) return std::nullopt;
    return Clearing{std::get<4>(*best), -negative_volume};
}

Status Auction::check(OrderId id, Price price, Qty qty) const {
    if (qty <= 0 || qty > kMaxQty) return Status::BadQty;
    if (price <= 0 || price > kMaxPrice) return Status::BadPrice;
    for (const Entry& e : entries_)
        if (e.order.id == id) return Status::DuplicateId;
    return Status::Ok;
}

Status Auction::insert(NewOrder order, bool rests) {
    const Status s = check(order.id, order.price, order.qty);
    if (s == Status::Ok) entries_.push_back({order, rests});
    return s;
}

Status Auction::add(OrderId id, Side side, Price price, Qty qty) {
    return insert({id, side, price, qty}, true);
}

Status Auction::ioc(OrderId id, Side side, Price limit, Qty qty) {
    return insert({id, side, limit, qty}, false);
}

Status Auction::market(OrderId id, Side side, Qty qty) {
    return ioc(id, side, side == Side::Buy ? kMaxPrice : 1, qty);
}

Status Auction::cancel(OrderId id) {
    return std::erase_if(entries_, [id](const Entry& e) { return e.order.id == id; }) ? Status::Ok
                                                                                     : Status::UnknownId;
}

Status Auction::replace(std::span<const OrderId> old_ids, std::span<const NewOrder> new_orders) {
    if (const Status s = check_all(*this, new_orders); s != Status::Ok) return s;
    for (const OrderId id : old_ids) cancel(id);
    for (const NewOrder& o : new_orders) entries_.push_back({o, true});
    return Status::Ok;
}

std::optional<Price> Auction::clear(Rng& rng, std::vector<Trade>& trades) {
    const auto clearing = clearing_price(entries_, last_price_, rule_);
    if (clearing) {
        std::vector<Fill> buys = allocate(entries_, Side::Buy, clearing->volume, rng);
        std::vector<Fill> sells = allocate(entries_, Side::Sell, clearing->volume, rng);
        for (Entry& e : entries_)
            for (const auto* fills : {&buys, &sells})
                for (const Fill& f : *fills)
                    if (f.id == e.order.id) e.order.qty -= f.qty;

        // A uniform-price auction has no natural counterparties, so pair them at random.
        rng.shuffle(buys);
        rng.shuffle(sells);
        for (auto buy = buys.begin(), sell = sells.begin(); buy != buys.end();) {
            const Qty qty = std::min(buy->qty, sell->qty);
            trades.push_back({buy->id, sell->id, clearing->price, qty});
            if ((buy->qty -= qty) == 0) ++buy;
            if ((sell->qty -= qty) == 0) ++sell;
        }
        last_price_ = clearing->price;
    }
    std::erase_if(entries_, [](const Entry& e) { return !e.rests || e.order.qty == 0; });
    return clearing ? std::optional(clearing->price) : std::nullopt;
}

std::optional<Price> Auction::best_bid() const {
    std::optional<Price> best;
    for (const auto& [o, rests] : entries_)
        if (rests && o.side == Side::Buy && (!best || o.price > *best)) best = o.price;
    return best;
}

std::optional<Price> Auction::best_ask() const {
    std::optional<Price> best;
    for (const auto& [o, rests] : entries_)
        if (rests && o.side == Side::Sell && (!best || o.price < *best)) best = o.price;
    return best;
}
