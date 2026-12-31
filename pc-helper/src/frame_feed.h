// The compositor's frames since the last packet, for the panel's benchmark: the panel measures the PC while streaming,
// and twice-a-second averages would hide the spikes. Measured the same way as on the headset.
#ifndef FPR_FRAME_FEED_H
#define FPR_FRAME_FEED_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>

namespace redux {

class FrameFeed {
public:
    // At 144 Hz a packet covers 72. More than this and the oldest go, so the panel's 4096 byte limit holds
    static constexpr size_t kMaxFrames = 120;

    /** Takes the new frames out of GetFrameTimings' answer (oldest first). The newest one isn't finished yet.
     *  @param gameGpuMs added to each frame's GPU time, for a game SteamVR has no GPU time of. NaN = not known yet:
     *         those frames go out with a GPU time below 0, which the panel's benchmark leaves out
     *  @param highestGpuMs the slowest of these frames took the card this long (0 = not known). The share above is an
     *         average, which would hide it. The stream numbers its frames differently, so it goes to the latest one */
    template <class Timing>
    void take(const Timing* t, uint32_t count, double gameGpuMs = 0, double highestGpuMs = 0) {
        if (count < 2) return;
        if (last_ == 0) {  // start with the next frame, not with what is already in the history
            last_ = t[count - 2].m_nFrameIndex;
            return;
        }
        size_t added = 0;
        for (uint32_t i = 0; i + 1 < count; ++i) {
            if (t[i].m_nFrameIndex <= last_) continue;
            last_ = t[i].m_nFrameIndex;
            if (t[i].m_nNumFramePresents == 0 || i == 0) continue;  // never shown
            uint32_t prev = i - 1;
            while (prev > 0 && t[prev].m_nNumFramePresents == 0) --prev;
            const double interval = 1000.0 * (t[i].m_flSystemTimeInSeconds - t[prev].m_flSystemTimeInSeconds);
            const double cpu = std::max(0.0, static_cast<double>(t[i].m_flNewFrameReadyMs - t[i].m_flNewPosesReadyMs)) +
                               t[i].m_flCompositorRenderCpuMs;
            frames_.push_back({hundredths(interval), hundredths(cpu),
                               std::isfinite(gameGpuMs) ? hundredths(t[i].m_flTotalRenderGpuMs + gameGpuMs) : -1,
                               t[i].m_nNumFramePresents > 1 ? 1 : 0});
            ++added;
            if (frames_.size() > kMaxFrames) frames_.pop_front();
        }
        added = std::min(added, frames_.size());
        if (added == 0 || !std::isfinite(gameGpuMs)) return;
        Frame& slowest = *std::max_element(frames_.end() - static_cast<std::ptrdiff_t>(added), frames_.end(),
                                           [](const Frame& a, const Frame& b) { return a.interval < b.interval; });
        slowest.gpu = std::max(slowest.gpu, hundredths(highestGpuMs));
    }

    /** No game: nothing to measure, and the next one starts afresh */
    void reset() {
        last_ = 0;
        frames_.clear();
    }

    /** The waiting frames as the inside of a JSON array, four numbers each, and empties the list */
    std::string drain() {
        std::string out;
        for (const Frame& f : frames_) {
            if (!out.empty()) out += ',';
            out += std::to_string(f.interval) + ',' + std::to_string(f.cpu) + ',' + std::to_string(f.gpu) + ',' +
                   std::to_string(f.reprojected);
        }
        frames_.clear();
        return out;
    }

private:
    struct Frame {
        int interval, cpu, gpu, reprojected;
    };
    static int hundredths(double ms) {
        return ms > 0 ? static_cast<int>(std::min(ms, 999.99) * 100.0 + 0.5) : 0;  // NaN counts as 0
    }
    std::deque<Frame> frames_;
    uint32_t last_ = 0;
};

}  // namespace redux
#endif
