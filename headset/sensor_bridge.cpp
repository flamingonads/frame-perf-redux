#include "sensor_bridge.h"

#include "extra_sources.h"
#include "system_metrics.h"
#include "vr_overlay.h"

#include <algorithm>

using frame_perf_overlay::Reason;
using frame_perf_overlay::SourceId;
using frame_perf_overlay::WidgetType;
namespace metric = frame_perf_overlay::metric;

namespace {

std::string batteryStatusString(int64_t code) {
    using frame_perf_overlay::BatteryStatus;
    switch (static_cast<BatteryStatus>(code)) {
        case BatteryStatus::Charging: return "Charging";
        case BatteryStatus::Discharging: return "Discharging";
        case BatteryStatus::Full: return "Full";
        case BatteryStatus::NotCharging: return "Not charging";
        case BatteryStatus::Unknown: break;
    }
    return "";
}

}  // namespace

SensorBridge::SensorBridge(Sensors& sensors, VrOverlay* vr, frame_perf_overlay::MetricStore& store)
    : sensors_(sensors), vr_(vr), store_(store) {
    if (vr_ != nullptr) sensors_.setSteamVrBatterySource([this]() { return vr_->hmdBatteryPct(); });
}

std::vector<WidgetType> SensorBridge::allWidgets() {
    return {WidgetType::Frame,    WidgetType::Cpu,      WidgetType::GpuRam,  WidgetType::Power,
            WidgetType::Battery,  WidgetType::Temp,     WidgetType::CpuItems, WidgetType::RamItems,
            WidgetType::Network,  WidgetType::General,  WidgetType::Overview, WidgetType::Memory,
            WidgetType::LinkAudio, WidgetType::PowerBattery, WidgetType::PcStats, WidgetType::Streaming,
            WidgetType::MicGlobal, WidgetType::MicGame, WidgetType::Countdown, WidgetType::Benchmark, WidgetType::Stopwatch,
            WidgetType::Volume,    WidgetType::FramePerf, WidgetType::PcPerf,
            WidgetType::TimeGame};
}

void SensorBridge::registerSources(frame_perf_overlay::Scheduler& scheduler) {
    registerSystemSources(scheduler, sensors_, store_);
    scheduler.addSource(SourceId::FrameTiming, [this](double now, bool) { readFrameTiming(now); });
    scheduler.addSource(SourceId::Controllers, [this](double now, bool) { readControllers(now); });
    scheduler.addSource(SourceId::Processes, [this](double now, bool resumed) { readProcesses(now, resumed); });
    scheduler.addSource(SourceId::SceneApp, [this](double now, bool) { refreshSceneApp(now); });
    scheduler.addSource(SourceId::SessionStats, [this](double now, bool resumed) {
        // Reads stop while nobody looks (panel hidden), so a long gap between reads is not the game being gone:
        // keep the streamed game running unless the PC readings really vanish (checked below after the resume)
        if (resumed && pcGameSeen_ > 0.0) pcGameSeen_ = now;
        readSession(now);
    });
    scheduler.addSource(SourceId::PcLink, [this](double now, bool) { pcLink_.poll(store_, now); });
    scheduler.addSource(SourceId::GpuMem, [this](double now, bool) {
        const double gib = readGpuMemGib();
        store_.setF32(metric::kGpuMemGib, gib, now, Reason::SensorMissing);
    });
    scheduler.addSource(SourceId::Audio, [this](double now, bool) {
        const AudioDevices a = audio_.read();
        if (!a.valid) {
            for (uint16_t id : {metric::kAudioOutName, metric::kAudioOutVolPct, metric::kAudioOutMuted,
                                metric::kAudioOutHeadphones, metric::kAudioInName, metric::kAudioInVolPct,
                                metric::kAudioInMuted}) {
                store_.setNa(id, Reason::ReadFailed, now);
            }
            return;
        }
        const auto putName = [&](uint16_t id, const std::string& s) {
            if (s.empty()) store_.setNa(id, Reason::NotConnected, now); else store_.setText(id, s, now);
        };
        putName(metric::kAudioOutName, a.outName);
        putName(metric::kAudioInName, a.inName);
        store_.setF32(metric::kAudioOutVolPct, a.outVolPct >= 0 ? a.outVolPct : kNoValue, now);
        store_.setF32(metric::kAudioInVolPct, a.inVolPct >= 0 ? a.inVolPct : kNoValue, now);
        store_.setEnum(metric::kAudioOutMuted, a.outMuted ? 1 : 0, now);
        store_.setEnum(metric::kAudioOutHeadphones, a.outHeadphones ? 1 : 0, now);
        store_.setEnum(metric::kAudioInMuted, a.inMuted ? 1 : 0, now);
    });
}

void SensorBridge::setProcessOptions(const frame_perf_overlay::Layout& layout) {
    ProcessListOptions options;
    options.cpuMax = 0;
    options.ramMax = 0;
    bool ramSum = false;
    for (const frame_perf_overlay::LayoutColumn& column : layout.columns) {
        for (const frame_perf_overlay::WidgetInstance& w : column.widgets) {
            if (w.type == WidgetType::CpuItems) {
                options.cpuMax = std::max<size_t>(options.cpuMax, w.maxItems);
                options.sumSameName = options.sumSameName || w.sumSameName;
                options.cpuHideSystem = options.cpuHideSystem || w.hideSystem;
            } else if (w.type == WidgetType::RamItems) {
                options.ramMax = std::max<size_t>(options.ramMax, w.maxItems);
                ramSum = ramSum || w.sumSameName;
                options.ramHideSystem = options.ramHideSystem || w.hideSystem;
            }
        }
    }
    options.ramSumSameName = ramSum ? 1 : 0;
    processOptions_ = options;
}

void SensorBridge::readProcesses(double now, bool resumed) {
    // CPU % is a delta: after a pause, start a fresh one rather than average over the pause
    if (resumed) processes_.reset();
    const ProcessLists& l = processes_.scan(now, processOptions_);
    const auto convert = [](const std::vector<ProcessRow>& rows) {
        std::vector<frame_perf_overlay::ProcessItem> out;
        out.reserve(rows.size());
        for (const ProcessRow& r : rows) {
            frame_perf_overlay::ProcessItem item;
            item.name = r.name;
            item.pid = r.pid;
            item.count = r.count;
            item.cpuCorePct = r.cpuCorePct;
            item.rssMiB = r.rssMiB;
            out.push_back(std::move(item));
        }
        return out;
    };
    processView_.byCpu = convert(l.byCpu);
    processView_.byRam = convert(l.byRam);
    processView_.cpuValid = l.cpuValid;
    processView_.hideRulesError = l.hideRulesError;
    ++processView_.generation;
    if (l.scanned == 0) {
        for (uint16_t id : {metric::kProcScanned, metric::kProcVanished, metric::kProcScanMs, metric::kCpuItemsRows,
                            metric::kRamItemsRows}) {
            store_.setNa(id, Reason::ReadFailed, now);
        }
        return;
    }
    store_.setI32(metric::kProcScanned, l.scanned, now);
    store_.setI32(metric::kProcVanished, l.vanished, now);
    store_.setF32(metric::kProcScanMs, l.scanMs, now);
    if (l.cpuValid) {
        store_.setI32(metric::kCpuItemsRows, static_cast<int32_t>(l.byCpu.size()), now);
    } else {
        store_.setNa(metric::kCpuItemsRows, Reason::NotSampledYet, now);
    }
    store_.setI32(metric::kRamItemsRows, static_cast<int32_t>(l.byRam.size()), now);
}

void SensorBridge::refreshSceneApp(double now) {
    SceneApp app;
    if (vr_ == nullptr || !vr_->readSceneApp(app)) {
        for (uint16_t id : {metric::kSceneAppKey, metric::kSceneAppName, metric::kScenePid}) {
            store_.setNa(id, Reason::NoSteamVr, now);
        }
        return;
    }
    store_.setI32(metric::kScenePid, static_cast<int32_t>(app.pid), now);
    if (app.key.empty()) {  // the compositor (SteamVR Home) is showing
        store_.setNa(metric::kSceneAppKey, Reason::NotConnected, now);
        store_.setNa(metric::kSceneAppName, Reason::NotConnected, now);
        return;
    }
    store_.setText(metric::kSceneAppKey, app.key, now);
    if (app.name.empty()) {
        store_.setNa(metric::kSceneAppName, Reason::NotConnected, now);
    } else {
        store_.setText(metric::kSceneAppName, app.name, now);
    }
}

void SensorBridge::readSession(double now) {
    // Render resolution: SteamVR's % (Auto stored as -1) and the scene app's own setting
    RenderRes rr;
    if (vr_ != nullptr && vr_->readRenderRes(rr)) {
        store_.setF32(metric::kRenderW, rr.width, now);
        store_.setF32(metric::kRenderH, rr.height, now);
        store_.setF32(metric::kRenderVrPct, rr.steamvrPct, now);
        store_.setF32(metric::kRenderGamePct, rr.gamePct, now);
    } else {
        for (uint16_t id : {metric::kRenderW, metric::kRenderH, metric::kRenderVrPct, metric::kRenderGamePct})
            store_.setNa(id, Reason::NoSteamVr, now);
    }
    SessionCounts c;
    static constexpr uint16_t kIds[] = {metric::kSessionReprojPct, metric::kSessionDropped,
                                        metric::kSessionDropRecent, metric::kSessionSeconds};
    if (vr_ == nullptr || !vr_->readSessionCounts(c)) {
        for (uint16_t id : kIds) store_.setNa(id, Reason::NoSteamVr, now);
        store_.setNa(metric::kFlatGameName, Reason::NoSteamVr, now);
        return;
    }
    // A flat game on the virtual screen has no scene app: name and time it from Steam instead
    FlatGame flat;
    const auto* pcName = store_.get(metric::kPcGameName);
    const auto* vrKey = store_.get(metric::kSceneAppKey);
    const bool isFlat = c.pid == 0 && !(pcName != nullptr && pcName->ok && !pcName->text.empty()) &&
                        !(vrKey != nullptr && vrKey->ok) && flatGame_.find(now, flat);
    if (isFlat) store_.setText(metric::kFlatGameName, flat.name, now);
    else store_.setNa(metric::kFlatGameName, Reason::NotConnected, now);
    if (c.pid == 0) {
        sessionPid_ = 0;
        for (uint16_t id : kIds) store_.setNa(id, Reason::NotConnected, now);
        // Streaming: the game runs on the PC, and the helper says how long. A helper up to 1.1.3 doesn't: time it
        // from the game's name instead, which only counts from the first look at the panel
        const auto* game = store_.get(metric::kPcGameName);
        const auto* ran = store_.get(metric::kPcGameSeconds);
        if (ran != nullptr && ran->ok) {
            store_.setI32(metric::kSessionSeconds, static_cast<int32_t>(ran->f32), now);
        } else if (game != nullptr && game->ok && !game->text.empty()) {
            // A new game, or the same one after the readings were gone for a minute (PC rebooted,
            // headset slept): its own clock. Checked here too because this code may not run while
            // nobody looks, so the "gone" branch below can miss the gap.
            if (game->text != pcGame_ || now - pcGameSeen_ > 60.0) {
                pcGame_ = game->text;
                pcGameStart_ = now;
            }
            pcGameSeen_ = now;
            store_.setI32(metric::kSessionSeconds, static_cast<int32_t>(now - pcGameStart_), now);
        } else if (now - pcGameSeen_ > 60.0) {
            pcGame_.clear();  // gone for a minute: the next game starts from zero, short helper gaps don't
        }
        if (isFlat) store_.setI32(metric::kSessionSeconds, static_cast<int32_t>(sleepLog_.awake(flat.seconds, now)), now);
        return;
    }
    if (c.pid != sessionPid_) {  // a new game: its own clock and totals
        sessionPid_ = c.pid;
        sessionStart_ = now;
        lastDropped_ = c.dropped;
    }
    store_.setF32(metric::kSessionReprojPct,
                  c.presents > 0 ? 100.0 * static_cast<double>(c.reprojected) / static_cast<double>(c.presents) : 0.0,
                  now);
    store_.setI32(metric::kSessionDropped, static_cast<int32_t>(std::min<uint64_t>(c.dropped, INT32_MAX)), now);
    store_.setEnum(metric::kSessionDropRecent, c.dropped > lastDropped_ ? 1 : 0, now);
    lastDropped_ = c.dropped;
    // Since the game started, not since the first look at the panel (only when its process can't be read)
    const double age = processAge("/proc", static_cast<int>(c.pid));
    const double ran = age >= 0 ? sleepLog_.awake(age, now) : now - sessionStart_;
    store_.setI32(metric::kSessionSeconds, static_cast<int32_t>(ran), now);
}

void SensorBridge::readFrameTiming(double now) {
    static constexpr uint16_t kIds[] = {
        metric::kFrameAppFps,   metric::kFrameDisplayHz,      metric::kFrameGpuMs,   metric::kFrameCpuMs,
        metric::kFrameGpuMaxMs, metric::kFrameCpuMaxMs,       metric::kFrameReprojectedPct,
        metric::kFrameDropped,  metric::kFrameThrottled,      metric::kFrameCount,   metric::kGpuBusyPct,
    };
    // Batched: VrOverlay::readFrameStats aggregates every frame since the previous call
    const FrameStats f = vr_ != nullptr ? vr_->readFrameStats() : FrameStats();
    if (!f.valid) {
        for (uint16_t id : kIds) store_.setNa(id, vr_ != nullptr ? Reason::NoFrames : Reason::NoSteamVr, now);
        return;
    }
    store_.setF32(metric::kFrameAppFps, f.appFps, now, Reason::NoFrames);
    store_.setF32(metric::kFrameDisplayHz, f.displayHz > 0 ? f.displayHz : kNoValue, now);
    store_.setF32(metric::kFrameReprojectedPct, f.reprojectedPct, now);
    store_.setI32(metric::kFrameDropped, static_cast<int32_t>(f.dropped), now);
    store_.setEnum(metric::kFrameThrottled, static_cast<uint32_t>(f.throttledFrames), now);
    store_.setI32(metric::kFrameCount, static_cast<int32_t>(f.frames), now);
    // No new frame in this batch = no times (FrameStats::haveTimes)
    const Reason noTimes = Reason::NoFrames;
    store_.setF32(metric::kFrameGpuMs, f.haveTimes ? f.gpuMs : kNoValue, now, noTimes);
    store_.setF32(metric::kFrameCpuMs, f.haveTimes ? f.cpuMs : kNoValue, now, noTimes);
    store_.setF32(metric::kFrameGpuMaxMs, f.haveTimes ? f.gpuMaxMs : kNoValue, now, noTimes);
    store_.setF32(metric::kFrameCpuMaxMs, f.haveTimes ? f.cpuMaxMs : kNoValue, now, noTimes);
    store_.setF32(metric::kGpuBusyPct, f.haveTimes ? f.gpuBusyPct : kNoValue, now, noTimes);
}

void SensorBridge::readControllers(double now) {
    const ControllerStatus c = vr_ != nullptr ? vr_->readControllers() : ControllerStatus();
    sensors_.setSteamVrBatteryPct(c.hmdPct);
    const Reason absent = vr_ != nullptr ? Reason::NotConnected : Reason::NoSteamVr;
    const auto put = [&](const ControllerBattery& b, uint16_t pctId, uint16_t chargingId) {
        if (!b.present) {
            store_.setNa(pctId, absent, now);
            store_.setNa(chargingId, absent, now);
            return;
        }
        store_.setF32(pctId, b.pct, now);
        store_.setEnum(chargingId, b.charging ? 1 : 0, now);
    };
    put(c.left, metric::kCtrlLeftPct, metric::kCtrlLeftCharging);
    put(c.right, metric::kCtrlRightPct, metric::kCtrlRightCharging);
}

SensorSample SensorBridge::sample() const {
    const frame_perf_overlay::MetricStore& st = store_;
    const auto f = [&st](uint16_t id) { return st.f32Or(id, kNoValue); };
    const auto flag = [&st](uint16_t id) { return st.intOr(id, 0) != 0; };
    SensorSample s;
    s.cpuUsagePct = f(metric::kCpuUsagePct);
    s.cpuMaxCorePct = f(metric::kCpuMaxCorePct);
    s.cpuFreqMHz = f(metric::kCpuFastestClockMhz);
    s.gpuFreqMHz = f(metric::kGpuClockMhz);
    s.gpuMaxFreqMHz = f(metric::kGpuMaxClockMhz);
    s.cpuTempC = f(metric::kTempCpuC);
    s.gpuTempC = f(metric::kTempGpuC);
    s.ddrTempC = f(metric::kTempDdrC);
    s.batteryTempC = f(metric::kTempBatteryC);
    s.displayTempC = f(metric::kTempDisplayC);
    s.exhaustTempC = f(metric::kTempExhaustC);
    s.heatsinkTempC = f(metric::kTempHeatsinkC);
    s.throttleCpu = flag(metric::kThrottleCpu);
    s.throttleGpu = flag(metric::kThrottleGpu);
    s.wifi.interfaceUp = flag(metric::kNetInterfaceUp);
    s.wifi.connected = flag(metric::kNetConnected);
    s.wifi.homeWifi = flag(metric::kNetHomeWifi);
    s.wifi.signalDbm = f(metric::kNetSignalDbm);
    s.wifi.txLinkMbps = f(metric::kNetTxLinkMbps);
    s.wifi.rxLinkMbps = f(metric::kNetRxLinkMbps);
    s.wifi.rxMbps = f(metric::kNetRxMbps);
    s.wifi.txMbps = f(metric::kNetTxMbps);
    s.powerMainW = f(metric::kPowerVphW);
    s.powerRailsW = f(metric::kPowerRailsW);
    s.batteryPct = f(metric::kBatteryPct);
    s.batteryVoltageV = f(metric::kBatteryVoltageV);
    s.batteryCurrentMa = f(metric::kBatteryCurrentMa);
    s.batteryStatus = batteryStatusString(st.intOr(metric::kBatteryStatus, 0));
    s.chargerOnline = flag(metric::kBatteryChargerOnline);
    s.fanRpm = f(metric::kFanRpm);
    s.memUsedGiB = f(metric::kRamUsedGib);
    s.memTotalGiB = f(metric::kRamTotalGib);
    return s;
}
