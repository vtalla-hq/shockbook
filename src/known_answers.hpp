#pragma once
#include <cmath>
#include <vector>

#include "simulator.hpp"

// Settings whose snipe rate can be worked out by hand. Used by the tests and by `experiments validate`.
struct KnownAnswer {
    const char* name;
    Config config;
    double expected;
};

inline std::vector<KnownAnswer> known_answers() {
    constexpr Time us = 1'000;
    // Noise is off so the quote is always resting in full when news hits, as the formulas assume.
    const auto make = [](Design design, std::int64_t n, Time ls, Time lm, Time bump, Time batch) {
        return Config{.design = design, .snipers = n, .sniper_latency = ls, .maker_latency = lm,
                      .noise_interval = 0, .bump = bump, .batch = batch};
    };
    using enum Design;
    Config quiet = make(Continuous, 3, 50 * us, 100 * us, 0, 0);
    quiet.news_events = 0;
    quiet.noise_interval = 50'000 * us;
    Config wide = make(Continuous, 3, 50 * us, 100 * us, 0, 0);
    wide.half_spread = wide.jump;
    return {
        {"No news", quiet, 0},
        {"Jump no bigger than the half spread", wide, 0},
        {"Continuous, snipers faster", make(Continuous, 3, 50 * us, 100 * us, 0, 0), 1},
        {"Continuous, market maker faster", make(Continuous, 3, 100 * us, 50 * us, 0, 0), 0},
        {"Continuous, equal latency, N = 1", make(Continuous, 1, 50 * us, 50 * us, 0, 0), 1.0 / 2},
        {"Continuous, equal latency, N = 3", make(Continuous, 3, 50 * us, 50 * us, 0, 0), 3.0 / 4},
        {"Continuous, equal latency, N = 10", make(Continuous, 10, 50 * us, 50 * us, 0, 0), 10.0 / 11},
        {"Speed bump longer than the latency gap", make(SpeedBump, 3, 50 * us, 100 * us, 51 * us, 0), 0},
        {"Speed bump equal to the latency gap, N = 3", make(SpeedBump, 3, 50 * us, 100 * us, 50 * us, 0), 3.0 / 4},
        {"Speed bump shorter than the latency gap", make(SpeedBump, 3, 50 * us, 100 * us, 49 * us, 0), 1},
        {"Batch, latency gap 1/2 of the interval", make(Batch, 3, 50 * us, 100 * us, 0, 100 * us), 1.0 / 2},
        {"Batch, latency gap 1/20 of the interval", make(Batch, 3, 50 * us, 100 * us, 0, 1'000 * us), 1.0 / 20},
        {"Batch, latency gap equal to the interval", make(Batch, 3, 50 * us, 100 * us, 0, 50 * us), 1},
        // An auction every nanosecond, so equal arrivals always land exactly on a boundary, together.
        {"Batch, equal latency, 1 ns interval", make(Batch, 3, 50 * us, 50 * us, 0, 1), 0},
        {"Batch, market maker faster", make(Batch, 3, 100 * us, 50 * us, 0, 1'000 * us), 0},
    };
}

// Runs the case over many seeds and pools the news events.
inline Result run_seeds(Config config, int seeds) {
    Result total;
    for (int seed = 1; seed <= seeds; ++seed) {
        config.seed = static_cast<std::uint64_t>(seed);
        const Result r = simulate(config);
        total.news += r.news;
        total.sniped += r.sniped;
    }
    return total;
}

// Half-width of a 99% interval for the snipe rate if the expected rate is true.
// It is zero when the answer must be exactly 0 or 1.
inline double tolerance99(double expected, std::int64_t news) {
    return news == 0 ? 0 : 2.576 * std::sqrt(expected * (1 - expected) / static_cast<double>(news));
}
