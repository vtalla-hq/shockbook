#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <stdexcept>

#include "known_answers.hpp"

namespace {

std::vector<Config> every_design() {
    std::vector<Config> out;
    for (const Design d : {Design::Continuous, Design::SpeedBump, Design::Batch})
        out.push_back({.design = d, .snipers = 3, .bump = 20'000, .batch = 1'000'000});
    return out;
}

}  // namespace

TEST_CASE("known snipe rates hold within a 99% interval") {
    for (const KnownAnswer& k : known_answers()) {
        CAPTURE(k.name);
        const Result r = run_seeds(k.config, 100);
        const double rate = r.news == 0 ? 0 : static_cast<double>(r.sniped) / static_cast<double>(r.news);
        CHECK(std::abs(rate - k.expected) <= tolerance99(k.expected, r.news));
        if (k.config.news_events > 0) CHECK(r.news == 20'000);
    }
}

TEST_CASE("the same seed gives identical results and another seed does not") {
    for (Config c : every_design()) {
        const Result first = simulate(c);
        CHECK(first == simulate(c));
        c.seed = 2;
        CHECK(first != simulate(c));
    }
}

TEST_CASE("P&L sums to zero, and the market maker's parts sum to its total") {
    for (Config c : every_design())
        for (std::uint64_t seed = 1; seed <= 20; ++seed) {
            c.seed = seed;
            const Result r = simulate(c);
            CHECK(r.maker_pnl + r.sniper_pnl + r.noise_pnl == 0);
            CHECK(r.maker_from_noise + r.maker_from_snipers + r.maker_revaluation == r.maker_pnl);
            CHECK(r.noise_qty_filled > 0);
            CHECK(r.sniped > 0);
        }
}

TEST_CASE("one sniped quote loses exactly q * (J - s)") {
    const Result r = simulate({.news_events = 1, .snipers = 3, .noise_interval = 0});
    CHECK(r.sniped == 1);
    CHECK(r.maker_from_snipers == -10 * (100 - 10));
    CHECK(r.sniper_pnl == 10 * (100 - 10));
}

TEST_CASE("without news, noise traders pay exactly the half spread") {
    const Result r = simulate({.news_events = 0, .news_gap = 20'000'000'000});
    CHECK(r.noise_qty_filled > 500);
    CHECK(r.noise_cost == 10 * r.noise_qty_filled);
    CHECK(r.maker_trading_pnl() == r.noise_cost);
    CHECK(r.noise_wait == 0);
}

TEST_CASE("mean trading P&L matches the closed form at several spreads") {
    // Per news event: 2 units per noise order * 20 orders per gap * 201 / 200 gaps, each paying s,
    // less q * (J - s) whenever a quote is sniped, which is always here.
    for (const Price s : {10, 20, 30}) {
        double sum = 0;
        for (std::uint64_t seed = 1; seed <= 100; ++seed)
            sum += static_cast<double>(simulate({.seed = seed, .half_spread = s}).maker_trading_pnl());
        const double expected = 40.2 * static_cast<double>(s) - 10.0 * static_cast<double>(100 - s);
        CHECK(std::abs(sum / 100 / 200 - expected) < 5);
    }
}

TEST_CASE("quotes recover one maker latency after news, or at the next auction") {
    Config c{.snipers = 1, .noise_interval = 0};
    CHECK(simulate(c).recovery == 200 * c.maker_latency);
    c.design = Design::Batch;
    c.batch = 1'000'000;
    const Result r = simulate(c);
    CHECK(r.recovery > 200 * c.maker_latency);
    CHECK(r.recovery < 200 * (c.maker_latency + c.batch));
}

TEST_CASE("designs see the same news and noise; only waiting differs") {
    const auto designs = every_design();
    const Result cont = simulate(designs[0]), bump = simulate(designs[1]), batch = simulate(designs[2]);
    for (const Result& r : {bump, batch}) {
        CHECK(r.news == cont.news);
        CHECK(r.noise_orders == cont.noise_orders);
        CHECK(r.noise_qty_sent == cont.noise_qty_sent);
    }
    CHECK(cont.noise_wait == 0);
    CHECK(bump.noise_wait == bump.noise_orders * designs[1].bump);  // every noise order waits exactly D
    // Poisson arrivals wait tau / 2 on average; about 4,000 orders make 5% a wide margin.
    const double mean = static_cast<double>(batch.noise_wait) / static_cast<double>(batch.noise_orders);
    CHECK(mean == doctest::Approx(500'000).epsilon(0.05));
}

TEST_CASE("settings that break the model's assumptions are refused") {
    CHECK_THROWS_AS(simulate({.half_spread = 0}), std::invalid_argument);
    CHECK_THROWS_AS(simulate({.design = Design::Batch}), std::invalid_argument);
    CHECK_THROWS_AS(simulate({.maker_latency = 400'000'000}), std::invalid_argument);
    CHECK_THROWS_AS(simulate({.news_events = 10'000'000}), std::invalid_argument);
}
