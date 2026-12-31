// Frame time figures, and the time series buffers for graphs.
#pragma once

#include "series.h"  // History: in core/ so the widgets share it

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

/**
 * The frame times of one update interval, summed up.
 */
struct FrameStats {
    bool valid = false;           ///< true if OpenVR gave frame data
    bool haveTimes = false;       ///< this interval has a new frame with ms values
    double appFps = std::numeric_limits<double>::quiet_NaN();  ///< new frames from the app that were shown (per second)
    double displayHz = 0.0;       ///< the HMD's refresh rate
    double targetMs = 0.0;        ///< the target time for one frame (1000 / Hz)
    double gpuMs = 0.0;           ///< average GPU time (m_flTotalRenderGpuMs)
    double gpuMaxMs = 0.0;        ///< largest GPU time
    double cpuMs = 0.0;           ///< average CPU time (app + compositor)
    double cpuMaxMs = 0.0;
    uint32_t frames = 0;          ///< the number of frames counted
    double reprojectedPct = 0.0;  ///< reprojected share (% of the last second's displayed frames that showed a frame again)
    uint32_t dropped = 0;         ///< dropped frames (last second, the sum of m_nNumDroppedFrames)
    int throttledFrames = 0;      ///< how far SteamVR holds the app back (1 = half the refresh rate, 2 = a third)
    double gpuBusyPct = std::numeric_limits<double>::quiet_NaN();  ///< GPU load estimate (estimateGpuBusyPct)
};

/**
 * Estimates the GPU load from SteamVR's frame timing (GPU time per frame x frames per second).
 * The kernel's DRM fdinfo (drm-engine-gpu, drm-cycles-gpu) isn't used: on SteamOS 0.5.6 msm
 * counts heavy games wrongly. This covers only the VR app and the compositor.
 * @param gpuMs average GPU time per frame (ms, m_flTotalRenderGpuMs)
 * @param fps new frames from the app (per second)
 * @return the load (%, 0 to 100), NaN if either is missing
 * @example
 * estimateGpuBusyPct(16.5, 58.6) // 96.69 (Half-Life: Alyx at 72 Hz)
 */
inline double estimateGpuBusyPct(double gpuMs, double fps) {
    if (!std::isfinite(gpuMs) || !std::isfinite(fps) || gpuMs < 0 || fps < 0) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // GPU work that overlaps into the next frame would pass 100%, so it stops there
    return std::clamp(gpuMs * fps / 10.0, 0.0, 100.0);
}

/**
 * One controller's battery.
 */
struct ControllerBattery {
    bool present = false;                                         ///< connected
    double pct = std::numeric_limits<double>::quiet_NaN();        ///< level (%), NaN if unknown
    bool charging = false;                                        ///< charging
};

/**
 * Both controllers' batteries.
 */
struct ControllerStatus {
    ControllerBattery left;
    ControllerBattery right;
    double hmdPct = std::numeric_limits<double>::quiet_NaN();  ///< headset battery as SteamVR shows it (%), NaN if unknown
};
