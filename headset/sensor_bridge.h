// Bridge between the readers (Sensors, VrOverlay) and the metric registry. Each scheduler source calls one reader
// and stores its metrics in the MetricStore; the widgets read the store.
#pragma once

#include <string>

#include "extra_sources.h"
#include "flat_game.h"
#include "game_clock.h"
#include "history.h"
#include "layout.h"
#include "metric_store.h"
#include "pc_link.h"
#include "process_scan.h"
#include "scheduler.h"
#include "sensors.h"
#include "widgets.h"

#include <vector>

class HideRules;
class VrOverlay;

class SensorBridge {
public:
    /**
     * @param sensors the sensors (discover() already called)
     * @param vr the overlay for frame timings and controllers, or nullptr when running without OpenVR
     * @param store where values go
     */
    SensorBridge(Sensors& sensors, VrOverlay* vr, frame_perf_overlay::MetricStore& store);

    /** Registers one reader per source with the scheduler. */
    void registerSources(frame_perf_overlay::Scheduler& scheduler);

    /** @return the sensor sample, rebuilt from the store (N/A → NaN / false / empty), for --print */
    SensorSample sample() const;

    /** @return every widget type, for --print (reads every system source) */
    static std::vector<frame_perf_overlay::WidgetType> allWidgets();

    /** Takes the CPU / RAM items widgets' settings (rows, one row per name, Hide system) from the layout. */
    void setProcessOptions(const frame_perf_overlay::Layout& layout);
    /** The rules Hide system uses (nullptr = nothing is hidden). Not owned; must outlive the bridge. */
    void setHideRules(HideRules* rules) { processes_.setHideRules(rules); }
    /** The system slept for `seconds` and woke just now: games on the headset stood still. */
    void noteSleep(double now, double seconds) { sleepLog_.add(now, seconds); }
    std::vector<PcFrame> takePcFrames() { return pcLink_.takeFrames(); }
    const PcTop& pcTop() const { return pcLink_.top(); }
    /** The microphone's level on the PC. Read between the usual rounds too, so its picture moves evenly */
    PcMic pcMic(double now) {
        if (now - micAsked_ >= 1) micAsked_ = now, pcLink_.askForMic();
        pcLink_.poll(store_, now);
        return pcLink_.takeMic();
    }
    bool pcSendsFrames() const { return pcLink_.sendsFrames(); }
    void setPcHelperWarning(bool on) { pcLink_.setMissingWarning(on); }
    /** @return the process lists of the last scan, for WidgetContext::processes */
    const frame_perf_overlay::ProcessListsView& processLists() const { return processView_; }
private:
    /** The SceneApp source's reader (VREvent_SceneApplicationChanged makes it due: Scheduler::requestRead). */
    void refreshSceneApp(double now);
    Sensors& sensors_;
    VrOverlay* vr_;
    frame_perf_overlay::MetricStore& store_;
    ProcessScanner processes_;
    ProcessListOptions processOptions_;
    frame_perf_overlay::ProcessListsView processView_;

    void readFrameTiming(double now);
    void readSession(double now);
    // Session (Overview): which app the totals belong to, since when, and the last dropped count
    uint32_t sessionPid_ = 0;
    double sessionStart_ = 0.0;
    uint64_t lastDropped_ = 0;
    std::string pcGame_;       ///< the streamed game being timed, for PC helpers that don't send its time
    double pcGameStart_ = 0.0;
    double pcGameSeen_ = -1e9;
    FlatGameFinder flatGame_;
    SleepLog sleepLog_;
    void readControllers(double now);
    void readProcesses(double now, bool resumed);
    PcLink pcLink_;
    double micAsked_ = -1e9;
    AudioDevicesReader audio_;
};
