// The thresholds that change colors. Shared by the settings file (headset/config.h) and the widgets.
#pragma once

/**
 * The thresholds that change colors. warn is yellow, crit is red.
 */
struct Thresholds {
    double fpsWarnRatio = 0.95;    ///< yellow when the app's fps falls below this share of the refresh rate
    double fpsCritRatio = 0.75;    ///< the same for red
    double frameWarnRatio = 0.9;   ///< yellow when the GPU frame time passes this multiple of the target
    double frameCritRatio = 1.0;   ///< the same for red
    double reprojWarnPct = 5.0;    ///< reprojected share (%)
    double reprojCritPct = 20.0;
    double tempWarnC = 70.0;       ///< CPU and GPU temperature (C)
    double tempCritC = 80.0;
    double batteryWarnPct = 30.0;  ///< battery level (%). The color changes at or below it
    double batteryCritPct = 15.0;
    double powerWarnW = 13.0;      ///< the headset's power draw (vph, W)
    double powerCritW = 16.0;
    double cpuWarnPct = 85.0;      ///< CPU load (the busiest core, %)
    double cpuCritPct = 97.0;
    double gpuWarnPct = 85.0;      ///< GPU load estimate (%)
    double gpuCritPct = 95.0;
    double wifiWarnDbm = -70.0;    ///< the direct link's signal (dBm). The color changes at or below it
    double wifiCritDbm = -78.0;
    double controllerWarnPct = 20.0;  ///< the controllers' batteries (%). The color changes at or below it
    double controllerCritPct = 10.0;
};

/**
 * NiMH cells (redux): the controller % as four levels. SteamVR reads 1100-1500 mV as 0-100 %, and NiMH stays
 * near 1.28 V for most of a charge, so a percentage would be a guess. These are about 1.32, 1.25 and 1.17 V.
 */
constexpr double kNimhFullPct = 55.0;
constexpr double kNimhGoodPct = 38.0;
constexpr double kNimhLowPct = 18.0;
inline int nimhBars(double pct) {
    return pct >= kNimhFullPct ? 4 : pct >= kNimhGoodPct ? 3 : pct >= kNimhLowPct ? 2 : 1;
}
