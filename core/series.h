// A time series for the graphs (History, moved from headset/history.h so the widgets share it).
#pragma once

#include <deque>
#include <limits>

/**
 * A time series that keeps values for a set time. Used for graphs.
 */
class History {
public:
    /** A time and a value. */
    struct Point {
        double t;  ///< seconds (monotonic clock)
        double v;  ///< the value (NaN breaks the line)
    };

    /**
     * Adds a value and drops the old ones.
     * @param t the time (s)
     * @param v the value
     * @param keepSeconds how many seconds to keep
     */
    void push(double t, double v, double keepSeconds) {
        points_.push_back({t, v});
        while (!points_.empty() && points_.front().t < t - keepSeconds) points_.pop_front();
    }

    /** @return the points held */
    const std::deque<Point>& points() const { return points_; }

    /**
     * The largest value held (NaN is ignored).
     * @return the maximum, NaN if there are no values
     */
    double maxValue() const {
        double best = std::numeric_limits<double>::quiet_NaN();
        for (const auto& p : points_) {
            if (p.v == p.v && (best != best || p.v > best)) best = p.v;
        }
        return best;
    }

    /**
     * The smallest value held (NaN is ignored).
     * @return the minimum, NaN if there are no values
     */
    double minValue() const {
        double best = std::numeric_limits<double>::quiet_NaN();
        for (const auto& p : points_) {
            if (p.v == p.v && (best != best || p.v < best)) best = p.v;
        }
        return best;
    }

    /** Drops everything. */
    void clear() { points_.clear(); }

private:
    std::deque<Point> points_;
};
