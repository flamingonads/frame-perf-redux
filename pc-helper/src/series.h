// Timed values for the window's 60 s graphs.
#pragma once

#include <cmath>
#include <deque>
#include <utility>
#include <vector>

struct Series {
    std::deque<std::pair<double, double>> pts;
    void push(double t, double v, double keep = 60.0) {
        pts.emplace_back(t, v);
        while (!pts.empty() && pts.front().first < t - keep) pts.pop_front();
    }
    double last() const { return pts.empty() ? NAN : pts.back().second; }

    /** Values further apart than this have a gap between them (they come twice a second; one may be missing). */
    static constexpr double kGapSec = 1.6;

    /** @return the last 60 s as stretches without a gap, each to be drawn as a line of its own */
    std::vector<std::vector<std::pair<double, double>>> runs(double now) const {
        std::vector<std::vector<std::pair<double, double>>> out;
        for (const auto& p : pts) {
            if (!std::isfinite(p.second) || now - p.first > 60) continue;
            if (out.empty() || p.first - out.back().back().first > kGapSec) out.emplace_back();
            out.back().push_back(p);
        }
        return out;
    }
};
