#pragma once
#include <cmath>
#include <cstdint>
#include <random>
#include <utility>
#include <vector>

// std::mt19937_64 output is fixed by the standard, but std::uniform_int_distribution and friends
// are not, so the distributions are written here.
class Rng {
public:
    explicit Rng(std::uint64_t seed) : engine_(seed) {}

    std::uint64_t bits() { return engine_(); }

    // Uniform integer in [0, n), n > 0. Draws below 2^64 mod n are rejected to avoid modulo bias.
    std::int64_t below(std::int64_t n) {
        const auto un = static_cast<std::uint64_t>(n);
        const std::uint64_t reject = (0 - un) % un;
        std::uint64_t x = bits();
        while (x < reject) x = bits();
        return static_cast<std::int64_t>(x % un);
    }

    // Exponential waiting time with the given mean, rounded to whole nanoseconds (inverse CDF).
    std::int64_t exponential(std::int64_t mean) {
        const double u = static_cast<double>(bits() >> 11) * 0x1.0p-53;  // [0, 1)
        return std::llround(-std::log1p(-u) * static_cast<double>(mean));
    }

    template <class T>
    void shuffle(std::vector<T>& v) {  // Fisher-Yates
        for (std::size_t i = v.size(); i > 1; --i)
            std::swap(v[i - 1], v[static_cast<std::size_t>(below(static_cast<std::int64_t>(i)))]);
    }

private:
    std::mt19937_64 engine_;
};
