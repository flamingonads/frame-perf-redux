#include "metric_registry.h"

#include <map>
#include <set>

namespace frame_perf_overlay {

namespace {

using W = WidgetType;
using S = SourceId;
using T = WireType;

// Read every panel update (update_interval_ms, see kPerUpdateMs): frame timing, CPU, GPU clock, memory, temperatures,
// throttle, fan. The rest keep the fixed panel's slower intervals
constexpr uint32_t kTick = kPerUpdateMs;
constexpr uint32_t kCpuMs = kPerUpdateMs;      // /proc/stat, cpufreq
constexpr uint32_t kGpuMs = kPerUpdateMs;      // devfreq clock
constexpr uint32_t kRamMs = kPerUpdateMs;
constexpr uint32_t kThermalMs = kPerUpdateMs;  // thermal zones, throttle, fan
constexpr uint32_t kBoardMs = 5000;    // vadc board temps (an ADC conversion takes a few ms each)
constexpr uint32_t kPowerMs = 2000;    // max34417 updates every 1.5-2 s
constexpr uint32_t kChargeMs = 5000;   // battery, charger
constexpr uint32_t kClockMs = 1000;
constexpr uint32_t kUptimeMs = 1000;
constexpr uint32_t kSelfMs = 2000;
constexpr uint32_t kSceneAppMs = 5000;  // a safety net: the scene-app event updates it at once
constexpr uint32_t kProcessMs = 2000;   // one /proc scan costs 5-8 ms on the Frame
constexpr uint32_t kNetMs = 2000;
constexpr uint32_t kSessionMs = 1000;
constexpr uint32_t kGpuMemMs = 2000;
constexpr uint32_t kAudioMs = 5000;
constexpr uint32_t kPcLinkMs = 500;

const std::vector<MetricDef> kRegistry = {
    // Frame
    {metric::kFrameAppFps, "frame.app_fps", "fps", W::Frame, S::FrameTiming, kTick, T::F32},
    {metric::kFrameDisplayHz, "frame.display_hz", "Hz", W::Frame, S::FrameTiming, kTick, T::F32},
    {metric::kFrameGpuMs, "frame.gpu_ms", "ms", W::Frame, S::FrameTiming, kTick, T::F32},
    {metric::kFrameCpuMs, "frame.cpu_ms", "ms", W::Frame, S::FrameTiming, kTick, T::F32},
    {metric::kFrameGpuMaxMs, "frame.gpu_max_ms", "ms", W::Frame, S::FrameTiming, kTick, T::F32},
    {metric::kFrameCpuMaxMs, "frame.cpu_max_ms", "ms", W::Frame, S::FrameTiming, kTick, T::F32},
    {metric::kFrameReprojectedPct, "frame.reprojected_pct", "%", W::Frame, S::FrameTiming, kTick, T::F32},
    {metric::kFrameDropped, "frame.dropped", "", W::Frame, S::FrameTiming, kTick, T::I32},
    {metric::kFrameThrottled, "frame.throttled", "", W::Frame, S::FrameTiming, kTick, T::Enum},
    {metric::kFrameCount, "frame.frames", "", W::Frame, S::FrameTiming, kTick, T::I32},
    // CPU
    {metric::kCpuUsagePct, "cpu.usage_pct", "%", W::Cpu, S::CpuLoad, kCpuMs, T::F32},
    {metric::kCpuMaxCorePct, "cpu.max_core_pct", "%", W::Cpu, S::CpuLoad, kCpuMs, T::F32},
    {metric::kCpuFastestClockMhz, "cpu.fastest_clock_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCore0Pct + 0, "cpu.core0_pct", "%", W::Cpu, S::CpuLoad, kCpuMs, T::F32},
    {metric::kCpuCore0Pct + 1, "cpu.core1_pct", "%", W::Cpu, S::CpuLoad, kCpuMs, T::F32},
    {metric::kCpuCore0Pct + 2, "cpu.core2_pct", "%", W::Cpu, S::CpuLoad, kCpuMs, T::F32},
    {metric::kCpuCore0Pct + 3, "cpu.core3_pct", "%", W::Cpu, S::CpuLoad, kCpuMs, T::F32},
    {metric::kCpuCore0Pct + 4, "cpu.core4_pct", "%", W::Cpu, S::CpuLoad, kCpuMs, T::F32},
    {metric::kCpuCore0Pct + 5, "cpu.core5_pct", "%", W::Cpu, S::CpuLoad, kCpuMs, T::F32},
    {metric::kCpuCore0Pct + 6, "cpu.core6_pct", "%", W::Cpu, S::CpuLoad, kCpuMs, T::F32},
    {metric::kCpuCore0Pct + 7, "cpu.core7_pct", "%", W::Cpu, S::CpuLoad, kCpuMs, T::F32},
    {metric::kCpuCluster0Mhz + 0, "cpu.cluster0_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCluster0Mhz + 1, "cpu.cluster1_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCluster0Mhz + 2, "cpu.cluster2_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCluster0Mhz + 3, "cpu.cluster3_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCluster0MaxMhz + 0, "cpu.cluster0_max_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCluster0MaxMhz + 1, "cpu.cluster1_max_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCluster0MaxMhz + 2, "cpu.cluster2_max_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCluster0MaxMhz + 3, "cpu.cluster3_max_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    // The hardware max per cluster (read once at start; "capped" when scaling_max_freq is below it)
    {metric::kCpuCluster0HwMaxMhz + 0, "cpu.cluster0_hw_max_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCluster0HwMaxMhz + 1, "cpu.cluster1_hw_max_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCluster0HwMaxMhz + 2, "cpu.cluster2_hw_max_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    {metric::kCpuCluster0HwMaxMhz + 3, "cpu.cluster3_hw_max_mhz", "MHz", W::Cpu, S::CpuClock, kCpuMs, T::F32},
    // GPU & RAM
    // GPU load = frame GPU ms × app fps, written by the FrameTiming reader (core/gpu_load.h). Its source is
    // FrameTiming, so a GPU & RAM widget alone keeps frame timing read
    {metric::kGpuBusyPct, "gpu.busy_pct", "%", W::GpuRam, S::FrameTiming, kTick, T::F32},
    {metric::kGpuClockMhz, "gpu.clock_mhz", "MHz", W::GpuRam, S::GpuClock, kGpuMs, T::F32},
    {metric::kGpuMaxClockMhz, "gpu.max_clock_mhz", "MHz", W::GpuRam, S::GpuClock, kGpuMs, T::F32},
    {metric::kRamUsedGib, "ram.used_gib", "GiB", W::GpuRam, S::Ram, kRamMs, T::F32},
    {metric::kRamTotalGib, "ram.total_gib", "GiB", W::GpuRam, S::Ram, kRamMs, T::F32},
    // Power. 401 (power.all_channels_w) is retired
    {metric::kPowerVphW, "power.vph_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerRailsW, "power.rails_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerUnmeasuredW, "power.unmeasured_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerApc0W, "power.apc0_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerApc1W, "power.apc1_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerApc2W, "power.apc2_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerGfxW, "power.gfx_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerNsp1W, "power.nsp1_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerNsp2W, "power.nsp2_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerS1cW, "power.s1c_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerS3cW, "power.s3c_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerS6cW, "power.s6c_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerBobW, "power.bob_w", "W", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerVphV, "power.vph_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerApc0W + metric::kPowerRailVoltsOffset, "power.apc0_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerApc1W + metric::kPowerRailVoltsOffset, "power.apc1_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerApc2W + metric::kPowerRailVoltsOffset, "power.apc2_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerGfxW + metric::kPowerRailVoltsOffset, "power.gfx_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerNsp1W + metric::kPowerRailVoltsOffset, "power.nsp1_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerNsp2W + metric::kPowerRailVoltsOffset, "power.nsp2_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerS1cW + metric::kPowerRailVoltsOffset, "power.s1c_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerS3cW + metric::kPowerRailVoltsOffset, "power.s3c_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerS6cW + metric::kPowerRailVoltsOffset, "power.s6c_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    {metric::kPowerBobW + metric::kPowerRailVoltsOffset, "power.bob_v", "V", W::Power, S::Power, kPowerMs, T::F32},
    // Battery
    {metric::kBatteryPct, "battery.pct", "%", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryVoltageV, "battery.voltage_v", "V", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryCurrentMa, "battery.current_ma", "mA", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryStatus, "battery.status", "", W::Battery, S::Battery, kChargeMs, T::Enum},
    {metric::kBatteryChargerOnline, "battery.charger_online", "", W::Battery, S::Battery, kChargeMs, T::Enum},
    {metric::kBatteryPowerW, "battery.power_w", "W", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryChargeNowMah, "battery.charge_now_mah", "mAh", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryChargeFullMah, "battery.charge_full_mah", "mAh", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryChargeDesignMah, "battery.charge_design_mah", "mAh", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryTimeToFullS, "battery.time_to_full_s", "s", W::Battery, S::Battery, kChargeMs, T::I32},
    {metric::kBatteryTimeToEmptyS, "battery.time_to_empty_s", "s", W::Battery, S::Battery, kChargeMs, T::I32},
    {metric::kBatteryHealth, "battery.health", "", W::Battery, S::Battery, kChargeMs, T::ShortString},
    {metric::kBatteryCycles, "battery.cycles", "", W::Battery, S::Battery, kChargeMs, T::I32},
    {metric::kBatteryChargerMode, "battery.charger_mode", "", W::Battery, S::Battery, kChargeMs, T::ShortString},
    {metric::kBatterySetCurrentA, "battery.set_current_a", "A", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatterySetCurrentMaxA, "battery.set_current_max_a", "A", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryUsbType, "battery.usb_type", "", W::Battery, S::Battery, kChargeMs, T::ShortString},
    {metric::kBatteryPlugged, "battery.plugged", "", W::Battery, S::Battery, kChargeMs, T::Enum},
    {metric::kBatteryPdOfferedV, "battery.pd_offered_v", "V", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryPdOfferedA, "battery.pd_offered_a", "A", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryPdOfferedW, "battery.pd_offered_w", "W", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryInputV, "battery.input_v", "V", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryInputA, "battery.input_a", "A", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryInputW, "battery.input_w", "W", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatterySagV, "battery.sag_v", "V", W::Battery, S::Battery, kChargeMs, T::F32},
    {metric::kBatteryChargerShort, "battery.charger_short", "", W::Battery, S::Battery, kChargeMs, T::Enum},
    // Temp
    {metric::kTempCpuC, "temp.cpu_c", "°C", W::Temp, S::Temps, kThermalMs, T::F32},
    {metric::kTempGpuC, "temp.gpu_c", "°C", W::Temp, S::Temps, kThermalMs, T::F32},
    {metric::kTempDdrC, "temp.ddr_c", "°C", W::Temp, S::Temps, kThermalMs, T::F32},
    {metric::kTempBatteryC, "temp.battery_c", "°C", W::Temp, S::Battery, kChargeMs, T::F32},
    {metric::kTempDisplayC, "temp.display_c", "°C", W::Temp, S::BoardTemps, kBoardMs, T::F32},
    {metric::kTempExhaustC, "temp.exhaust_c", "°C", W::Temp, S::BoardTemps, kBoardMs, T::F32},
    {metric::kTempHeatsinkC, "temp.heatsink_c", "°C", W::Temp, S::BoardTemps, kBoardMs, T::F32},
    {metric::kThrottleCpu, "temp.throttle_cpu", "", W::Temp, S::Throttle, kThermalMs, T::Enum},
    {metric::kThrottleGpu, "temp.throttle_gpu", "", W::Temp, S::Throttle, kThermalMs, T::Enum},
    {metric::kFanRpm, "temp.fan_rpm", "rpm", W::Temp, S::Fan, kThermalMs, T::F32},
    {metric::kTempNpuC, "temp.npu_c", "°C", W::Temp, S::Temps, kThermalMs, T::F32},
    {metric::kTempCameraC, "temp.camera_c", "°C", W::Temp, S::Temps, kThermalMs, T::F32},
    {metric::kTempVideoC, "temp.video_c", "°C", W::Temp, S::Temps, kThermalMs, T::F32},
    {metric::kTempWifiC, "temp.wifi_c", "°C", W::Temp, S::BoardTemps, kBoardMs, T::F32},
    {metric::kTempFlashC, "temp.flash_c", "°C", W::Temp, S::BoardTemps, kBoardMs, T::F32},
    {metric::kTempNrfC, "temp.nrf_c", "°C", W::Temp, S::BoardTemps, kBoardMs, T::F32},
    {metric::kTempConnectorC, "temp.connector_c", "°C", W::Temp, S::BoardTemps, kBoardMs, T::F32},
    // CPU / RAM items: one /proc scan feeds both lists
    {metric::kProcScanned, "cpu_items.scanned", "", W::CpuItems, S::Processes, kProcessMs, T::I32},
    {metric::kProcVanished, "cpu_items.vanished", "", W::CpuItems, S::Processes, kProcessMs, T::I32},
    {metric::kProcScanMs, "cpu_items.scan_ms", "ms", W::CpuItems, S::Processes, kProcessMs, T::F32},
    {metric::kCpuItemsRows, "cpu_items.rows", "", W::CpuItems, S::Processes, kProcessMs, T::I32},
    {metric::kRamItemsRows, "ram_items.rows", "", W::RamItems, S::Processes, kProcessMs, T::I32},
    // Network: nl80211 and the byte counters every 2 s (like the fixed panel)
    {metric::kNetInterfaceUp, "net.interface_up", "", W::Network, S::Network, kNetMs, T::Enum},
    {metric::kNetConnected, "net.connected", "", W::Network, S::Network, kNetMs, T::Enum},
    {metric::kNetHomeWifi, "net.home_wifi", "", W::Network, S::Network, kNetMs, T::Enum},
    {metric::kNetSignalDbm, "net.signal_dbm", "dBm", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetTxLinkMbps, "net.tx_link_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetRxLinkMbps, "net.rx_link_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetRxMbps, "net.rx_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetTxMbps, "net.tx_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    // Network per adapter (one block each, see the kNetAdapter* offsets), from the same read
    {metric::kNetDongleBase + metric::kNetAdapterPresent, "net.dongle.present", "", W::Network, S::Network, kNetMs, T::Enum},
    {metric::kNetDongleBase + metric::kNetAdapterConnected, "net.dongle.connected", "", W::Network, S::Network, kNetMs, T::Enum},
    {metric::kNetDongleBase + metric::kNetAdapterRxMbps, "net.dongle.rx_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetDongleBase + metric::kNetAdapterTxMbps, "net.dongle.tx_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetDongleBase + metric::kNetAdapterTxLinkMbps, "net.dongle.tx_link_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetDongleBase + metric::kNetAdapterRxLinkMbps, "net.dongle.rx_link_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetDongleBase + metric::kNetAdapterSignalDbm, "net.dongle.signal_dbm", "dBm", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetDongleBase + metric::kNetAdapterIp, "net.dongle.ip", "", W::Network, S::Network, kNetMs, T::ShortString},
    {metric::kNetDongleBase + metric::kNetAdapterFreqMhz, "net.dongle.freq_mhz", "MHz", W::Network, S::Network, kNetMs, T::I32},
    {metric::kNetDongleBase + metric::kNetAdapterChannel, "net.dongle.channel", "", W::Network, S::Network, kNetMs, T::I32},
    {metric::kNetDongleBase + metric::kNetAdapterWidthMhz, "net.dongle.width_mhz", "MHz", W::Network, S::Network, kNetMs, T::I32},
    {metric::kNetDongleBase + metric::kNetAdapterBand, "net.dongle.band", "", W::Network, S::Network, kNetMs, T::Enum},
    {metric::kNetDongleBase + metric::kNetAdapterIfName, "net.dongle.ifname", "", W::Network, S::Network, kNetMs, T::ShortString},
    {metric::kNetHomeBase + metric::kNetAdapterPresent, "net.home.present", "", W::Network, S::Network, kNetMs, T::Enum},
    {metric::kNetHomeBase + metric::kNetAdapterConnected, "net.home.connected", "", W::Network, S::Network, kNetMs, T::Enum},
    {metric::kNetHomeBase + metric::kNetAdapterRxMbps, "net.home.rx_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetHomeBase + metric::kNetAdapterTxMbps, "net.home.tx_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetHomeBase + metric::kNetAdapterTxLinkMbps, "net.home.tx_link_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetHomeBase + metric::kNetAdapterRxLinkMbps, "net.home.rx_link_mbps", "Mbps", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetHomeBase + metric::kNetAdapterSignalDbm, "net.home.signal_dbm", "dBm", W::Network, S::Network, kNetMs, T::F32},
    {metric::kNetHomeBase + metric::kNetAdapterIp, "net.home.ip", "", W::Network, S::Network, kNetMs, T::ShortString},
    {metric::kNetHomeBase + metric::kNetAdapterFreqMhz, "net.home.freq_mhz", "MHz", W::Network, S::Network, kNetMs, T::I32},
    {metric::kNetHomeBase + metric::kNetAdapterChannel, "net.home.channel", "", W::Network, S::Network, kNetMs, T::I32},
    {metric::kNetHomeBase + metric::kNetAdapterWidthMhz, "net.home.width_mhz", "MHz", W::Network, S::Network, kNetMs, T::I32},
    {metric::kNetHomeBase + metric::kNetAdapterBand, "net.home.band", "", W::Network, S::Network, kNetMs, T::Enum},
    {metric::kNetHomeBase + metric::kNetAdapterIfName, "net.home.ifname", "", W::Network, S::Network, kNetMs, T::ShortString},
    // General
    {metric::kCtrlLeftPct, "general.controller_left_pct", "%", W::General, S::Controllers, 10000, T::F32},
    {metric::kCtrlLeftCharging, "general.controller_left_charging", "", W::General, S::Controllers, 10000, T::Enum},
    {metric::kCtrlRightPct, "general.controller_right_pct", "%", W::General, S::Controllers, 10000, T::F32},
    {metric::kCtrlRightCharging, "general.controller_right_charging", "", W::General, S::Controllers, 10000,
     T::Enum},
    {metric::kClock, "general.clock", "", W::General, S::Clock, kClockMs, T::ShortString},
    {metric::kSceneAppKey, "general.app_key", "", W::General, S::SceneApp, kSceneAppMs, T::ShortString},
    {metric::kSceneAppName, "general.app_name", "", W::General, S::SceneApp, kSceneAppMs, T::ShortString},
    {metric::kScenePid, "general.scene_pid", "", W::General, S::SceneApp, kSceneAppMs, T::I32},
    {metric::kUptimeS, "general.uptime_s", "s", W::General, S::Uptime, kUptimeMs, T::I32},
    {metric::kSelfCpuPct, "general.self_cpu_pct", "%", W::General, S::SelfCost, kSelfMs, T::F32},
    {metric::kSelfRssMib, "general.self_rss_mib", "MiB", W::General, S::SelfCost, kSelfMs, T::F32},
    {metric::kSelfPowerW, "general.self_power_est_w", "W", W::General, S::SelfCost, kSelfMs, T::F32},
    // Overview
    {metric::kSessionReprojPct, "session.reprojected_pct", "%", W::Overview, S::SessionStats, kSessionMs, T::F32},
    {metric::kSessionDropped, "session.dropped", "", W::Overview, S::SessionStats, kSessionMs, T::I32},
    {metric::kSessionDropRecent, "session.dropped_recently", "", W::Overview, S::SessionStats, kSessionMs, T::Enum},
    {metric::kSessionSeconds, "session.seconds", "s", W::Overview, S::SessionStats, kSessionMs, T::I32},
    {metric::kRenderW, "render.width_px", "px", W::Overview, S::SessionStats, kSessionMs, T::F32},
    {metric::kRenderH, "render.height_px", "px", W::Overview, S::SessionStats, kSessionMs, T::F32},
    {metric::kRenderVrPct, "render.steamvr_pct", "%", W::Overview, S::SessionStats, kSessionMs, T::F32},
    {metric::kRenderGamePct, "render.game_pct", "%", W::Overview, S::SessionStats, kSessionMs, T::F32},
    {metric::kFlatGameName, "session.flat_game", "", W::Overview, S::SessionStats, kSessionMs, T::ShortString},
    // Memory
    {metric::kGpuMemGib, "memory.gpu_gib", "GiB", W::Memory, S::GpuMem, kGpuMemMs, T::F32},
    // LinkAudio
    {metric::kAudioOutName, "audio.out_name", "", W::LinkAudio, S::Audio, kAudioMs, T::ShortString},
    {metric::kAudioOutVolPct, "audio.out_volume_pct", "%", W::LinkAudio, S::Audio, kAudioMs, T::F32},
    {metric::kAudioOutMuted, "audio.out_muted", "", W::LinkAudio, S::Audio, kAudioMs, T::Enum},
    {metric::kAudioOutHeadphones, "audio.out_headphones", "", W::LinkAudio, S::Audio, kAudioMs, T::Enum},
    {metric::kAudioInName, "audio.in_name", "", W::LinkAudio, S::Audio, kAudioMs, T::ShortString},
    {metric::kAudioInVolPct, "audio.in_volume_pct", "%", W::LinkAudio, S::Audio, kAudioMs, T::F32},
    {metric::kAudioInMuted, "audio.in_muted", "", W::LinkAudio, S::Audio, kAudioMs, T::Enum},
    // PcStats and Streaming (redux PC column)
    {metric::kPcCpuPct, "pc.cpu_pct", "%", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcCpuTempC, "pc.cpu_temp_c", "°C", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcGpuPct, "pc.gpu_pct", "%", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcGpuTempC, "pc.gpu_temp_c", "°C", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcVramUsedGib, "pc.vram_used_gib", "GiB", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcVramTotalGib, "pc.vram_total_gib", "GiB", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcRamUsedGib, "pc.ram_used_gib", "GiB", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcRamTotalGib, "pc.ram_total_gib", "GiB", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcCpuFrameMs, "pc.cpu_frame_ms", "ms", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcGpuFrameMs, "pc.gpu_frame_ms", "ms", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcFps, "pc.fps", "Hz", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcDisplayHz, "pc.display_hz", "Hz", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcReprojPct, "pc.reprojected_pct", "%", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcDropped, "pc.dropped", "", W::PcStats, S::PcLink, kPcLinkMs, T::I32},
    {metric::kPcDropRecent, "pc.dropped_recently", "", W::PcStats, S::PcLink, kPcLinkMs, T::Enum},
    {metric::kPcCpuName, "pc.cpu_name", "", W::PcStats, S::PcLink, kPcLinkMs, T::ShortString},
    {metric::kPcGpuName, "pc.gpu_name", "", W::PcStats, S::PcLink, kPcLinkMs, T::ShortString},
    {metric::kPcGameName, "pc.game_name", "", W::PcStats, S::PcLink, kPcLinkMs, T::ShortString},
    {metric::kPcGpuFanRpm, "pc.gpu_fan_rpm", "rpm", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcRenderW, "pc.render_width_px", "px", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcRenderH, "pc.render_height_px", "px", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcRenderVrPct, "pc.render_steamvr_pct", "%", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcRenderAutoPct, "pc.render_auto_pct", "%", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcRenderGamePct, "pc.render_game_pct", "%", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kPcHelperVersion, "pc.helper_version", "", W::PcStats, S::PcLink, kPcLinkMs, T::ShortString},
    {metric::kPcHelperMismatch, "pc.helper_mismatch", "", W::PcStats, S::PcLink, kPcLinkMs, T::Enum},
    {metric::kPcHelperMissing, "pc.helper_missing", "", W::PcStats, S::PcLink, kPcLinkMs, T::Enum},
    {metric::kPcHeld, "pc.held", "", W::PcStats, S::PcLink, kPcLinkMs, T::Enum},
    {metric::kPcGameOn, "pc.game_on", "", W::PcStats, S::PcLink, kPcLinkMs, T::Enum},
    {metric::kPcGameSeconds, "pc.game_seconds", "s", W::PcStats, S::PcLink, kPcLinkMs, T::F32},
    {metric::kStreamTotalMs, "stream.total_ms", "ms", W::Streaming, S::PcLink, kPcLinkMs, T::F32},
    {metric::kStreamTotalP95Ms, "stream.total_p95_ms", "ms", W::Streaming, S::PcLink, kPcLinkMs, T::F32},
    {metric::kStreamGameMs, "stream.game_ms", "ms", W::Streaming, S::PcLink, kPcLinkMs, T::F32},
    {metric::kStreamEncodeMs, "stream.encode_ms", "ms", W::Streaming, S::PcLink, kPcLinkMs, T::F32},
    {metric::kStreamSendMs, "stream.send_ms", "ms", W::Streaming, S::PcLink, kPcLinkMs, T::F32},
    {metric::kStreamNetworkMs, "stream.network_ms", "ms", W::Streaming, S::PcLink, kPcLinkMs, T::F32},
    {metric::kStreamDecodeMs, "stream.decode_ms", "ms", W::Streaming, S::PcLink, kPcLinkMs, T::F32},
    {metric::kStreamWaitMs, "stream.wait_ms", "ms", W::Streaming, S::PcLink, kPcLinkMs, T::F32},
    {metric::kStreamPingMs, "stream.ping_ms", "ms", W::Streaming, S::PcLink, kPcLinkMs, T::F32},
    {metric::kStreamMbps, "stream.mbps", "Mibit/s", W::Streaming, S::PcLink, kPcLinkMs, T::F32},
};

}  // namespace

const std::vector<WidgetType>& borrowedOwners(WidgetType type) {
    static const std::vector<WidgetType> kNone;
    static const std::vector<WidgetType> kOverview = {W::Frame, W::Cpu, W::GpuRam, W::Temp, W::General, W::PcStats};
    static const std::vector<WidgetType> kTimeGame = {W::Overview, W::General, W::PcStats};
    static const std::vector<WidgetType> kMemory = {W::GpuRam};
    static const std::vector<WidgetType> kLinkAudio = {W::Network};
    static const std::vector<WidgetType> kPowerBattery = {W::Power, W::Battery, W::General};
    switch (type) {
        case W::TimeGame: return kTimeGame;
        case W::Overview:
        case W::FramePerf:
        case W::PcPerf: return kOverview;
        case W::Memory: return kMemory;
        case W::LinkAudio: return kLinkAudio;
        case W::PowerBattery: return kPowerBattery;
        default: return kNone;
    }
}

const std::vector<MetricDef>& registry() {
    return kRegistry;
}

const MetricDef* findMetric(uint16_t id) {
    // Built once: id -> index. The registry is small, but this is called per value set.
    static const std::map<uint16_t, size_t> index = [] {
        std::map<uint16_t, size_t> m;
        for (size_t i = 0; i < kRegistry.size(); ++i) m.emplace(kRegistry[i].id, i);
        return m;
    }();
    const auto it = index.find(id);
    return it == index.end() ? nullptr : &kRegistry[it->second];
}

std::vector<std::string> validateRegistry(const std::vector<MetricDef>& defs) {
    std::vector<std::string> problems;
    std::set<uint16_t> ids;
    std::map<std::string, WidgetType> owners;  // metric name -> first owner seen
    for (const MetricDef& d : defs) {
        const std::string name = d.name != nullptr ? d.name : "";
        const std::string label = "metric " + std::to_string(d.id) + " (" + name + ")";
        if (!ids.insert(d.id).second) problems.push_back(label + ": id is used more than once");
        if (name.empty()) problems.push_back(label + ": has no name");
        if (d.owner == WidgetType::None || static_cast<size_t>(d.owner) >= kWidgetTypeCount) {
            problems.push_back(label + ": has no owner widget");
        }
        if (!name.empty()) {
            const auto it = owners.find(name);
            if (it == owners.end()) {
                owners.emplace(name, d.owner);
            } else if (it->second != d.owner) {
                problems.push_back(label + ": has two owners (" + widgetName(it->second) + " and " +
                                   widgetName(d.owner) + ")");
            } else {
                problems.push_back(label + ": name is registered more than once");
            }
        }
        if (d.source == SourceId::None || static_cast<size_t>(d.source) >= kSourceCount) {
            problems.push_back(label + ": has no source");
        }
        if (d.intervalMs == 0) problems.push_back(label + ": has no read interval");
        if (d.unit == nullptr) problems.push_back(label + ": unit is null (use \"\" for none)");
    }
    return problems;
}

const char* widgetName(WidgetType type) {
    switch (type) {
        case WidgetType::None: return "none";
        case WidgetType::Frame: return "Frame";
        case WidgetType::Cpu: return "CPU";
        case WidgetType::GpuRam: return "GPU & RAM";
        case WidgetType::Power: return "Power";
        case WidgetType::Battery: return "Battery";
        case WidgetType::Temp: return "Temp";
        case WidgetType::CpuItems: return "CPU items";
        case WidgetType::RamItems: return "RAM items";
        case WidgetType::Network: return "Network";
        case WidgetType::General: return "General";
        case WidgetType::Overview: return "FPS/Resolution";
        case WidgetType::TimeGame: return "Time/Game";
        case WidgetType::FramePerf: return "Frame performance";
        case WidgetType::PcPerf: return "PC performance";
        case WidgetType::Memory: return "Memory";
        case WidgetType::LinkAudio: return "Wi-Fi & audio";
        case WidgetType::PowerBattery: return "Power & batteries";
        case WidgetType::PcStats: return "PC";
        case WidgetType::Streaming: return "Streaming";
        case WidgetType::MicGlobal: return "Frame mic";
        case WidgetType::MicGame: return "Game mic";
        case WidgetType::Countdown: return "Countdown";
        case WidgetType::Benchmark: return "Benchmark";
        case WidgetType::Stopwatch: return "Stopwatch";
        case WidgetType::Volume: return "Volume";
    }
    return "unknown";
}

const char* sourceName(SourceId source) {
    switch (source) {
        case SourceId::None: return "none";
        case SourceId::CpuLoad: return "cpu_load";
        case SourceId::CpuClock: return "cpu_clock";
        case SourceId::GpuClock: return "gpu_clock";
        case SourceId::Ram: return "ram";
        case SourceId::Temps: return "temps";
        case SourceId::BoardTemps: return "board_temps";
        case SourceId::Throttle: return "throttle";
        case SourceId::Fan: return "fan";
        case SourceId::Power: return "power";
        case SourceId::Battery: return "battery";
        case SourceId::Network: return "network";
        case SourceId::FrameTiming: return "frame_timing";
        case SourceId::Controllers: return "controllers";
        case SourceId::Clock: return "clock";
        case SourceId::Processes: return "processes";
        case SourceId::SceneApp: return "scene_app";
        case SourceId::Uptime: return "uptime";
        case SourceId::SelfCost: return "self_cost";
        case SourceId::SessionStats: return "session_stats";
        case SourceId::GpuMem: return "gpu_mem";
        case SourceId::Audio: return "audio";
        case SourceId::PcLink: return "pc_link";
        case SourceId::Count: break;
    }
    return "unknown";
}

}  // namespace frame_perf_overlay
