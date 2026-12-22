// Writes one results table as CSV. scripts/reproduce.sh runs them all.
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "known_answers.hpp"

namespace {

constexpr Time us = 1'000;
constexpr std::uint64_t kPilotSeeds = 30;
constexpr std::uint64_t kFirstMainSeed = 1'001;  // the pilot's seeds are never reused

std::ofstream open_csv(const std::string& path, const char* header) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot write " + path);
    out << header << '\n';
    return out;
}

struct Stats {
    double mean, sd, half_width;  // 95%, normal approximation
};

Stats stats(const std::vector<double>& x) {
    const auto n = static_cast<double>(x.size());
    double mean = 0, squares = 0;
    for (const double v : x) mean += v / n;
    for (const double v : x) squares += (v - mean) * (v - mean);
    const double sd = std::sqrt(squares / (n - 1));
    return {mean, sd, 1.96 * sd / std::sqrt(n)};
}

// Seeds for a 95% half-width of `target` tick-units per news event, from the pilot's worst sd.
std::uint64_t seeds_needed(double sd, double target) {
    return std::max<std::uint64_t>(kPilotSeeds, static_cast<std::uint64_t>(std::ceil(std::pow(1.96 * sd / target, 2))));
}

// One setting over many seeds: per-seed market maker P&L, and totals for the ratios.
struct Runs {
    std::vector<double> maker;  // trading P&L per news event, one entry per seed
    std::vector<double> revaluation;
    Result sum;
    double per_news(std::int64_t x) const { return static_cast<double>(x) / static_cast<double>(sum.news); }
    double snipe_rate() const { return per_news(sum.sniped); }
    double noise_cost() const { return static_cast<double>(sum.noise_cost) / static_cast<double>(sum.noise_qty_filled); }
    double noise_wait_us() const { return static_cast<double>(sum.noise_wait) / static_cast<double>(sum.noise_orders) / 1e3; }
};

Runs run(Config c, std::uint64_t first_seed, std::uint64_t seeds) {
    Runs out;
    Result& s = out.sum;
    for (c.seed = first_seed; c.seed < first_seed + seeds; ++c.seed) {
        const Result r = simulate(c);
        const auto news = static_cast<double>(r.news);
        out.maker.push_back(static_cast<double>(r.maker_trading_pnl()) / news);
        out.revaluation.push_back(static_cast<double>(r.maker_revaluation) / news);
        s.news += r.news;
        s.sniped += r.sniped;
        s.maker_from_noise += r.maker_from_noise;
        s.maker_from_snipers += r.maker_from_snipers;
        s.noise_orders += r.noise_orders;
        s.noise_qty_sent += r.noise_qty_sent;
        s.noise_qty_filled += r.noise_qty_filled;
        s.noise_cost += r.noise_cost;
        s.noise_wait += r.noise_wait;
        s.elapsed += r.elapsed;
        s.two_sided += r.two_sided;
        s.spread_time += r.spread_time;
        s.recovery += r.recovery;
    }
    return out;
}

Stats paired_difference(const Runs& a, const Runs& b) {
    std::vector<double> d;
    for (std::size_t i = 0; i < a.maker.size(); ++i) d.push_back(b.maker[i] - a.maker[i]);
    return stats(d);
}

void validate_known_answers(const std::string& dir) {
    auto out = open_csv(dir + "/known_answers.csv", "case,expected,measured,tolerance99,news_events,pass");
    for (const KnownAnswer& k : known_answers()) {
        const Result r = run_seeds(k.config, 100);
        const double rate = r.news == 0 ? 0 : static_cast<double>(r.sniped) / static_cast<double>(r.news);
        const double tolerance = tolerance99(k.expected, r.news);
        const bool pass = std::abs(rate - k.expected) <= tolerance;
        out << '"' << k.name << "\"," << k.expected << ',' << rate << ',' << tolerance << ',' << r.news << ','
            << (pass ? "yes" : "NO") << '\n';
        if (!pass) throw std::runtime_error(std::string("known answer failed: ") + k.name);
    }
}

// Experiment A: continuous matching against the speed bump at a fixed spread.
void fixed_spread(const std::string& dir) {
    struct Cell {
        Config continuous;
        std::vector<Config> bumps;
    };
    std::vector<Cell> cells;
    for (const Price jump : {10, 50, 100, 200})
        for (const Time gap : {-20 * us, 0 * us, 50 * us, 200 * us})
            for (const std::int64_t n : {1, 3, 10}) {
                Cell cell{{.jump = jump, .snipers = n, .sniper_latency = 50 * us, .maker_latency = 50 * us + gap}, {}};
                for (const Time bump : {10 * us, 60 * us, 500 * us}) {
                    cell.bumps.push_back(cell.continuous);
                    cell.bumps.back().design = Design::SpeedBump;
                    cell.bumps.back().bump = bump;
                }
                cells.push_back(cell);
            }

    double worst_sd = 0;
    for (const Cell& cell : cells) {
        const Runs base = run(cell.continuous, 1, kPilotSeeds);
        for (const Config& c : cell.bumps) worst_sd = std::max(worst_sd, paired_difference(base, run(c, 1, kPilotSeeds)).sd);
    }
    const std::uint64_t seeds = seeds_needed(worst_sd, 10);
    std::cout << "Experiment A: pilot sd " << worst_sd << ", so " << seeds << " seeds per setting\n";

    auto out = open_csv(dir + "/fixed_spread.csv",
                        "jump,gap_us,snipers,bump_us,seeds,snipe_continuous,snipe_bump,maker_continuous,maker_bump,"
                        "difference,half_width95,noise_cost_continuous,noise_cost_bump,noise_wait_bump_us");
    for (const Cell& cell : cells) {
        const Runs base = run(cell.continuous, kFirstMainSeed, seeds);
        for (const Config& c : cell.bumps) {
            const Runs bump = run(c, kFirstMainSeed, seeds);
            const Stats d = paired_difference(base, bump);
            out << c.jump << ',' << (c.maker_latency - c.sniper_latency) / us << ',' << c.snipers << ',' << c.bump / us
                << ',' << seeds << ',' << base.snipe_rate() << ',' << bump.snipe_rate() << ',' << stats(base.maker).mean
                << ',' << stats(bump.maker).mean << ',' << d.mean << ',' << d.half_width << ',' << base.noise_cost()
                << ',' << bump.noise_cost() << ',' << bump.noise_wait_us() << '\n';
        }
    }
}

struct Named {
    std::string name;
    Config config;
};

std::vector<Named> designs(std::int64_t snipers, Time gap) {
    Config c{.snipers = snipers, .sniper_latency = 50 * us, .maker_latency = 50 * us + gap};
    std::vector<Named> out{{"Continuous", c}};
    c.design = Design::SpeedBump;
    c.bump = 20 * us;
    out.push_back({"Speed bump 20 us", c});
    c.bump = 100 * us;
    out.push_back({"Speed bump 100 us", c});
    c.design = Design::Batch;
    for (const TieBreak rule : {TieBreak::LastPrice, TieBreak::Surplus})
        for (const auto& [name, batch] : {std::pair{"Batch 0.1 ms", 100 * us}, {"Batch 1 ms", 1'000 * us},
                                          {"Batch 10 ms", 10'000 * us}, {"Batch 100 ms", 100'000 * us}}) {
            c.batch = batch;
            c.tie_break = rule;
            out.push_back({name + std::string(rule == TieBreak::Surplus ? " (surplus)" : " (last price)"), c});
        }
    return out;
}

// All metrics for every design at the default settings: s = 10, J = 100, N = 3, 50 us gap.
void design_summary(const std::string& dir) {
    auto out = open_csv(dir + "/design_summary.csv",
                        "design,snipe_rate,maker_from_noise,maker_from_snipers,maker_trading,half_width95,"
                        "maker_revaluation,revaluation_half_width95,quoted_spread,two_sided_share,recovery_us,"
                        "noise_cost,noise_fill_rate,noise_wait_us");
    for (const auto& [name, config] : designs(3, 50 * us)) {
        const Runs r = run(config, kFirstMainSeed, 200);
        const Result& s = r.sum;
        const Stats maker = stats(r.maker), revaluation = stats(r.revaluation);
        out << name << ',' << r.snipe_rate() << ',' << r.per_news(s.maker_from_noise) << ','
            << r.per_news(s.maker_from_snipers) << ',' << maker.mean << ',' << maker.half_width << ','
            << revaluation.mean << ',' << revaluation.half_width << ','
            << static_cast<double>(s.spread_time) / static_cast<double>(s.two_sided) << ','
            << static_cast<double>(s.two_sided) / static_cast<double>(s.elapsed) << ','
            << r.per_news(s.recovery) / 1e3 << ',' << r.noise_cost() << ','
            << static_cast<double>(s.noise_qty_filled) / static_cast<double>(s.noise_qty_sent) << ','
            << r.noise_wait_us() << '\n';
    }
}

// Experiment B: the smallest half spread at which the market maker's mean trading P&L is not negative.
void break_even(const std::string& dir) {
    struct Scenario {
        const char* name;
        std::int64_t snipers;
        Time gap;
    };
    const std::vector<Scenario> scenarios{{"Snipers 50 us faster (N = 3)", 3, 50 * us},
                                          {"Snipers 50 us faster (N = 1)", 1, 50 * us},
                                          {"Equal speed (N = 3)", 3, 0},
                                          {"Market maker 20 us faster (N = 3)", 3, -20 * us}};
    double worst_sd = 0;
    for (const Scenario& sc : scenarios)
        for (Named d : designs(sc.snipers, sc.gap))
            for (const Price s : {1, 10, 20}) {
                d.config.half_spread = s;
                worst_sd = std::max(worst_sd, stats(run(d.config, 1, kPilotSeeds).maker).sd);
            }
    const std::uint64_t seeds = seeds_needed(worst_sd, 5);
    std::cout << "Experiment B: pilot sd " << worst_sd << ", so " << seeds << " seeds per setting\n";

    // low: first spread that is not significantly loss-making. high: first whose whole 95% interval is >= 0.
    auto out = open_csv(dir + "/break_even.csv",
                        "scenario,design,seeds,break_even,low,high,maker_at_break_even,half_width95,snipe_rate,"
                        "noise_cost,noise_fill_rate,noise_wait_us");
    for (const Scenario& sc : scenarios)
        for (Named d : designs(sc.snipers, sc.gap)) {
            Price low = 0, found = 0, high = 0;
            Runs at_break_even;
            Stats maker{};
            // Every tick is tried in turn, so this does not assume P&L rises smoothly with the spread.
            for (Price s = 1; high == 0; ++s) {
                d.config.half_spread = s;
                Runs r = run(d.config, kFirstMainSeed, seeds);
                const Stats m = stats(r.maker);
                if (low == 0 && m.mean + m.half_width >= 0) low = s;
                if (found == 0 && m.mean >= 0) {
                    found = s;
                    maker = m;
                    at_break_even = std::move(r);
                }
                if (m.mean - m.half_width >= 0) high = s;
            }
            const Result& s = at_break_even.sum;
            out << '"' << sc.name << "\"," << d.name << ',' << seeds << ',' << found << ',' << low << ',' << high << ','
                << maker.mean << ',' << maker.half_width << ',' << at_break_even.snipe_rate() << ','
                << at_break_even.noise_cost() << ','
                << static_cast<double>(s.noise_qty_filled) / static_cast<double>(s.noise_qty_sent) << ','
                << at_break_even.noise_wait_us() << '\n';
        }
}

}  // namespace

int main(int argc, char** argv) {
    const std::string dir = argc == 3 ? argv[1] : "", what = argc == 3 ? argv[2] : "";
    try {
        if (what == "known") validate_known_answers(dir);
        else if (what == "summary") design_summary(dir);
        else if (what == "fixed") fixed_spread(dir);
        else if (what == "breakeven") break_even(dir);
        else {
            std::cerr << "usage: experiments <output directory> known|summary|fixed|breakeven\n";
            return 2;
        }
    } catch (const std::exception& e) {
        std::cerr << "experiments: " << e.what() << '\n';
        return 1;
    }
}
