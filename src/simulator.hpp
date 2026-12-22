#pragma once
#include <cstdint>

#include "types.hpp"

enum class Design { Continuous, SpeedBump, Batch };

struct Config {
    Design design = Design::Continuous;
    std::uint64_t seed = 1;
    std::int64_t news_events = 200;
    Time news_gap = 1'000'000'000;   // one news event per gap, at a random time in its first half
    Price jump = 100;                // J
    Price half_spread = 10;          // s
    Qty quote_size = 10;             // q, also the size each sniper asks for
    std::int64_t snipers = 1;        // N
    Time sniper_latency = 50'000;    // Ls
    Time maker_latency = 100'000;    // Lm
    Time noise_interval = 50'000'000;  // mean time between noise orders; 0 turns noise off
    Time bump = 0;                   // D, speed bump only
    Time batch = 0;                  // tau, batch auctions only
    TieBreak tie_break = TieBreak::LastPrice;  // batch auctions only
};

struct Result {
    std::int64_t news = 0;
    Price final_value = 0;    // V at the end
    std::int64_t sniped = 0;  // news events after which a sniper hit the market maker's stale quote

    // Edge is price versus V at the moment of the trade, in tick-units.
    std::int64_t maker_from_noise = 0;
    std::int64_t maker_from_snipers = 0;
    std::int64_t maker_revaluation = 0;  // position held while V jumped

    // Cash plus position at the final V, per trader group.
    std::int64_t maker_pnl = 0;
    std::int64_t sniper_pnl = 0;
    std::int64_t noise_pnl = 0;

    std::int64_t noise_orders = 0;
    Qty noise_qty_sent = 0;
    Qty noise_qty_filled = 0;
    std::int64_t noise_cost = 0;  // tick-units paid versus V at the trade
    Time noise_wait = 0;          // summed over orders, arrival to execution attempt

    Time elapsed = 0;
    Time two_sided = 0;            // time with both a bid and an ask resting
    std::int64_t spread_time = 0;  // quoted spread * time, while two-sided
    Time recovery = 0;             // summed over news events, news to updated quote live

    std::int64_t maker_trading_pnl() const { return maker_from_noise + maker_from_snipers; }
    bool operator==(const Result&) const = default;
};

// Runs one simulation. Throws std::invalid_argument if the settings break the model's assumptions.
Result simulate(const Config& config);
