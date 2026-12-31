// The game's GPU time when SteamVR has none: for OpenXR games it can report 0 ms of game rendering, and its total is
// then only the compositor's own 1.5 ms (measured 30 Dec 2026). Two sources make up for it: how long the card worked
// for the game's process, shared out over its frames, and the stream's own stamps, which catch the frames the card
// finished late. Also counts the refreshes a game missed, which SteamVR leaves out of its dropped frames.
#ifndef FPR_GAME_GPU_H
#define FPR_GAME_GPU_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <string>

namespace redux {

/** The card's time per frame: its load by the game (percent of the time) over the game's frame rate */
inline double gpuMsPerFrame(double loadPct, double fps) {
    if (!std::isfinite(loadPct) || !std::isfinite(fps) || fps < 1) return NAN;
    return std::clamp(loadPct, 0.0, 100.0) * 10.0 / fps;
}

/** True when SteamVR gave no GPU time for the game in any of these frames (none = false) */
template <class Timing>
bool gameGpuMissing(const Timing* t, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i)
        if (t[i].m_flPreSubmitGpuMs > 0 || t[i].m_flPostSubmitGpuMs > 0) return false;
    return count > 0;
}

/** Submit to "GPU done" of the stream's frames. Low while the card keeps up (the work is done before the submit), true
 *  once it doesn't, so only the highest is of use */
class GpuStamps {
public:
    void take(const unsigned char* records, size_t count, size_t stride, const std::map<std::string, uint32_t>& columns) {
        const auto id = columns.find("Present ID"), submit = columns.find("App Submit"),
                   done = columns.find("VrCompositor GPU Done");
        if (id == columns.end() || submit == columns.end() || done == columns.end()) return;
        const auto word = [&](size_t i, uint32_t at) {
            uint32_t v;
            std::memcpy(&v, records + i * stride + at, sizeof(v));
            return v;
        };
        for (size_t i = 0; i < count; ++i) {
            const uint32_t n = word(i, id->second), s = word(i, submit->second), d = word(i, done->second);
            if (n == 0 || s == 0 || d == 0) continue;  // not finished yet
            if (started_ && static_cast<int32_t>(n - last_) <= 0) continue;
            // Behind the frame before it, the card only started on this one when that was done
            if (started_ && n == last_ + 1) {
                const double ms = std::min(static_cast<int32_t>(d - s), static_cast<int32_t>(d - lastDone_)) / 1000.0;
                if (ms > 0 && ms < 500) highest_ = std::max(highest_, ms);
            }
            started_ = true, last_ = n, lastDone_ = d;
        }
    }

    /** @return the highest since the last call, 0 = none */
    double drain() {
        const double ms = highest_;
        highest_ = 0;
        return ms;
    }

    void reset() { *this = {}; }

private:
    bool started_ = false;
    uint32_t last_ = 0, lastDone_ = 0;
    double highest_ = 0;
};

/** Frames dropped: refreshes that got no new frame from the game and weren't reprojected. SteamVR's own count misses
 *  some, and has thousands from a headset in standby, where the game is slowed down. Standby is left out here, and so
 *  is loading: SteamVR only knows it when a game fades out for it, and many don't. So counting starts once the game
 *  has run for a while without a long hitch, and hitches close to a pause belong to that pause. The limits come from
 *  a recording of No Man's Sky: hitches up to 87 ms and ten smooth seconds in its loading, 25 ms at most in play. */
class MissedFrames {
public:
    static constexpr double kPauseSec = 0.25;       // no frame for longer than this: loading, or a pause
    static constexpr double kNearPauseSec = 2.0;    // hitches this close to one, before or after, are left out
    static constexpr double kStartHitchSec = 0.045;  // a game still starting up has hitches over this ...
    static constexpr double kStartSteadySec = 15.0; // ... and has started once there was none for this long
    static constexpr double kStartMostSec = 120.0;  // a game that never gets steady is counted all the same

    /** @param away the headset is in standby, or SteamVR says the game is loading: as good as a pause */
    template <class Timing>
    void take(const Timing* t, uint32_t count, double hz, bool away = false) {
        if (count < 2) return;
        if (last_ == 0 || !std::isfinite(hz) || hz < 1) {  // start with the next frame, not with the history
            last_ = t[count - 2].m_nFrameIndex;
            if (first_ < 0) first_ = roughAt_ = t[count - 2].m_flSystemTimeInSeconds;
            return;
        }
        for (uint32_t i = 1; i + 1 < count; ++i) {  // the newest isn't finished
            if (t[i].m_nFrameIndex <= last_) continue;
            last_ = t[i].m_nFrameIndex;
            const double at = t[i].m_flSystemTimeInSeconds, gap = at - t[i - 1].m_flSystemTimeInSeconds;
            if (gap <= 0) continue;
            const long refreshes = std::lround(gap * hz);
            const long missed = std::max(0L, refreshes - std::max(1L, static_cast<long>(t[i - 1].m_nNumFramePresents)) -
                                                 static_cast<long>(t[i].m_nNumDroppedFrames)) +
                                static_cast<long>(t[i].m_nNumDroppedFrames);
            if (!started_) {
                if (gap <= kPauseSec) leftOut_ += missed;
                if (away || gap > kStartHitchSec) roughAt_ = at;
                started_ = at - roughAt_ >= kStartSteadySec || (!away && at - first_ >= kStartMostSec);
                if (started_) pausedAt_ = roughAt_;
                continue;
            }
            // The waiting ones count once they are too old to belong to a pause
            while (!waiting_.empty() && at - gap - waiting_.front().at >= kNearPauseSec) {
                total_ += waiting_.front().missed;
                waiting_.pop_front();
            }
            if (away || gap > kPauseSec) {
                if (gap <= kPauseSec) leftOut_ += missed;
                for (const Miss& m : waiting_) leftOut_ += m.missed;
                waiting_.clear();
                pausedAt_ = at;
            } else if (missed > 0) {
                if (at - pausedAt_ < kNearPauseSec) leftOut_ += missed;
                else waiting_.push_back({at, static_cast<uint64_t>(missed)});
            }
        }
    }
    uint64_t total() const { return total_; }
    uint64_t leftOut() const { return leftOut_; }  ///< put down to loading or standby
    bool started() const { return started_; }
    void reset() { *this = {}; }

private:
    struct Miss {
        double at;
        uint64_t missed;
    };
    std::deque<Miss> waiting_;
    uint32_t last_ = 0;
    uint64_t total_ = 0, leftOut_ = 0;
    bool started_ = false;
    double first_ = -1, roughAt_ = 0, pausedAt_ = 0;
};

}  // namespace redux
#endif
