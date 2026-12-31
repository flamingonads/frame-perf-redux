#pragma once
// Made-up readings for previews: they wander a little around a level, with an occasional spike.
// The same time and seed always give the same value.
#include <cmath>
#include <cstdint>

inline double fakeHash(long long n, int seed) {
    uint32_t x = static_cast<uint32_t>(n) * 374761393u + static_cast<uint32_t>(seed) * 668265263u;
    x = (x ^ (x >> 13)) * 1274126177u;
    return ((x ^ (x >> 16)) & 0xffff) / 65535.0;
}

/** About -1..1: a slow drift with fine jitter on top. */
inline double fakeWander(double t, int seed) {
    auto layer = [&](double period, int s) {
        const double x = t / period;
        const long long n = static_cast<long long>(std::floor(x));
        const double f = x - n, a = fakeHash(n, s), b = fakeHash(n + 1, s);
        return 2.0 * (a + (b - a) * f * f * (3 - 2 * f)) - 1.0;
    };
    return 0.6 * layer(7.0, seed) + 0.25 * layer(1.9, seed + 101) + 0.3 * layer(0.5, seed + 202);
}

/** No spikes after this time, so a still picture doesn't end on one. */
inline double fakeCalmFrom = 1e300;

/** 0 mostly. In some stretches of `every` seconds, one short spike of 0.5..1. */
inline double fakeSpike(double t, int seed, double every) {
    const long long n = static_cast<long long>(std::floor(t / every));
    if (t > fakeCalmFrom || fakeHash(n, seed + 7) > 0.7) return 0.0;
    const double at = (n + 0.1 + 0.8 * fakeHash(n, seed + 8)) * every;
    return std::fabs(t - at) < 0.5 ? 0.5 + 0.5 * fakeHash(n, seed + 9) : 0.0;
}
