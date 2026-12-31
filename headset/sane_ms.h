#pragma once

/**
 * SteamVR now and then reports a frame, or a stream, that took minutes (350,000 ms was seen). Anything above this is
 * a bad reading: it is left out of the graphs, the averages and the benchmark.
 */
constexpr double kMaxSaneMs = 2000.0;

/** @return false for a time that can't be real; NaN is not */
inline bool saneMs(double ms) { return ms >= 0.0 && ms <= kMaxSaneMs; }
