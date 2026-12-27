// The latency reader's encode time and ping checks (patched/reader.cpp). Apart so they can be tested on their own.
#pragma once

#include <algorithm>
#include <cmath>

namespace redux {

/**
 * Do the frame records agree with SteamVR's own encode time? The records cover about the last second, SteamVR's
 * number is a 5 s average, so they drift apart whenever the load changes. Upstream allows 1 ms, which threw good
 * latency readings away again and again; wrong records are off by far more than 30 %.
 */
inline bool encodeAgrees(double framesMs, double steamVrMs) {
    return std::abs(framesMs - steamVrMs) <= std::max(1.0, 0.3 * steamVrMs);
}

/**
 * Can a frame record with this ping (in microseconds) be used? After the headset wakes from a longer standby, SteamVR
 * records a negative ping until its clocks agree again (measured: from about -9 ms up to 0 in 27 s, after 13 min in
 * standby), while the stage times are fine. Upstream dropped those frames, so nothing was read for up to 90 s.
 * A longer standby may start lower, so the limit is wide.
 */
inline bool pingUsable(int pingUs) { return pingUs >= -10000000 && pingUs <= 500000; }

/** Do the frame records agree with SteamVR's own ping? Below 0 it only has to be about 0 or lower there too. */
inline bool pingAgrees(double framesMs, double steamVrMs) {
    return std::abs(framesMs - steamVrMs) <= 0.5 || (framesMs < 0 && steamVrMs <= 0.5);
}

}  // namespace redux
