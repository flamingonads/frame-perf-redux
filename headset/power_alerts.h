// Voice alerts (redux): headset battery 50 / 20 / 10 / 5 % and controller batteries 20 / 10 / 5 % while they run
// down, charger power lost / back, thermal limit held, and a charger too weak to keep the battery up.
// PowerAlerts is the pure decision logic (tested); PowerInputReader and AlertPlayer are the thin I/O around it.
#pragma once

#include <algorithm>
#include <array>
#include <deque>
#include <utility>
#include <limits>
#include <string>
#include <sys/types.h>
#include <utility>
#include <vector>

namespace frame_perf_overlay {

/** One spoken alert; each has its own sound file. */
enum class AlertSound {
    FrameBattery50,
    FrameBattery20,
    FrameBattery10,
    FrameBattery5,
    ControllerBattery20,
    ControllerBattery10,
    ControllerBattery5,
    ControllerBatteryMedium,  ///< NiMH: the battery turned yellow
    ControllerBatteryLow,     ///< NiMH: it turned red
    ChargerConnected,
    ChargerDisconnected,
    ThermalLimit,
    WeakCharger,
    ChargerUnstable,  ///< the input keeps coming and going
    TimerDone,        ///< the countdown timer reached zero (a plain beep, contrib/sounds/TimerDone.mp3)
};

/** The six switches on the Alerts page. */
enum class AlertKind { HeadsetBattery, ControllerBattery, Charger, Thermal, WeakCharger, UnstableCharger, Countdown };

/** @return the sound's file name (in the sounds folder), e.g. "FrameBattery50.mp3" */
const char* alertFileName(AlertSound sound);
/** @return which switch the sound belongs to */
AlertKind alertKind(AlertSound sound);

/** @return whether a battery alert is still spoken with its switch on Low: the headset from 20 %, the controllers
 *  from 10 %, NiMH only at red. Other alerts have no Low and are always true. */
bool spokenOnLow(AlertSound sound);

/** @return what the Test button of a battery row plays: the first warning that its switch position speaks */
AlertSound controllerTestSound(bool nimh, bool lowOnly);

/** @return whether the readings are followed now. Worn: always, also with every switch off, since the panel shows
 *  what is decided here (the NiMH segments, the charger tile's yellow). In standby only for the charger alerts. */
inline bool watchReadings(bool worn, bool chargerAlertsOn) { return worn || chargerAlertsOn; }

/** Readings further apart than this don't belong together (standby, a controller asleep): what has to hold for some
 *  seconds starts counting again. */
constexpr double kReadingGapSec = 5.0;

constexpr double kNoReading = std::numeric_limits<double>::quiet_NaN();

/** What PowerAlerts needs from one reading. NaN / -1 = unknown (that part is left as it was). */
struct PowerReading {
    double batteryPct = kNoReading;  ///< the headset battery % as the panel shows it
    /** Whether power reaches the USB-C input at all: 1 yes, 0 no, -1 unknown. This is "is there a supply", never
     *  "is the battery taking charge" (a full or topping-up battery takes nothing while the supply is fine). */
    int inputPowered = -1;
    double leftPct = kNoReading;     ///< left controller battery %
    double rightPct = kNoReading;    ///< right controller battery %
    bool controllerNimh = false;     ///< NiMH cells: speak at yellow and red instead of 20 / 10 / 5 %
    int throttled = -1;              ///< 1 while a CPU or GPU cooling device limits clocks (the "Thermal limit" pill)
    double chargeNowMah = kNoReading;  ///< the fuel gauge's stored charge (mAh), the "charger too weak" trend
    /** The charger's USB-C PD identity (maker and product), empty when it gives none or the Frame isn't taking
     *  power. A different one is a different charger: its warnings start fresh. */
    std::string chargerId;
};

/**
 * Speaks a battery level when the % goes down through it (at or below it for the hold time), never on the way
 * up. A level can be spoken again only after the % has climbed rearmPoints above it, so wobble never repeats it.
 * At the first reading (app start) every level below the % is still to come, also one just below it (starting at
 * 21 % still speaks 20 %). Several passed at once give only the lowest.
 */
class LevelWatcher {
public:
    /** @param levels highest first, with their sounds */
    LevelWatcher(std::vector<std::pair<double, AlertSound>> levels, double holdSec = 6.0, double rearmPoints = 3.0);
    /** Adds the alert (if any) to out. Unknown readings (NaN) change nothing. */
    void update(double pct, double now, std::vector<AlertSound>& out);
    /** Forget everything (a controller switched off or swapped batteries): the next reading is a fresh start. */
    void reset();

private:
    std::vector<std::pair<double, AlertSound>> levels_;
    double holdSec_;
    double rearm_;
    bool have_ = false;
    std::vector<bool> armed_;
    std::vector<double> belowSince_;
    double lastAt_ = -1e9;  ///< the last known reading
};

/**
 * NiMH controller batteries as the panel's four segments, decided once for both the icon and the voice, so the
 * "medium" and "low" alerts are heard exactly when the icon turns yellow and red. A drop counts once the reading
 * has stayed below that boundary for holdSec (each boundary on its own, so a short dip further down never counts);
 * it goes back up only rearmPoints above the boundary, so a reading
 * that sits on a boundary (37 / 38 %) doesn't flicker. The first reading is taken silently.
 */
class NimhLevel {
public:
    explicit NimhLevel(double holdSec = 6.0, double rearmPoints = 5.0) : hold_(holdSec), rearm_(rearmPoints) {}
    /** @return the segment count it dropped to (2 or 1) when it just dropped, else 0. NaN changes nothing. */
    int update(double pct, double now);
    /** @return 1-4 segments, or -1 before the first reading */
    int bars() const { return shown_; }

private:
    double hold_, rearm_;
    int shown_ = -1;
    double belowSince_[4] = {-1, -1, -1, -1};  ///< [n]: since when the reading has been at n segments or fewer (1-3)
    double lastAt_ = -1e9;
};

/**
 * Decides when to speak. Call update() about once a second: while the headset is worn with every reading, in
 * standby with the charger input and identity only. Every alert is decided
 * even when its switch is off (the caller filters), so switching one on never speaks a stale change.
 *
 * Charger: decided only on whether power reaches the input, never on how much flows. A change must hold for
 * kPowerLostSec / kPowerBackSec, and at most one charger alert per kPowerQuietSec. The first state seen (start,
 * or after a gap in watching via resetPower) is learned silently.
 *
 * Thermal: spoken when the limit has held for kThermalHoldSec (standby doesn't count towards it); again only after kThermalClearSec without it.
 *
 * Charging problems, two ways, two alerts (one switch; one alert per plug-in):
 * - Cycling: power came and went kCycleChanges times within kCycleWindowSec (a charger that keeps shutting off and
 *   retrying, seen with a small charger: ~1 s on every 3.5 s, ~2 W): "charger connection unstable" at once, then once
 *   a minute for as long as it keeps cutting out (connected / disconnected stay muted meanwhile). While it cycles, the
 *   connected / disconnected alerts are held back; they resume once the input has been steady for kSteadySec, and
 *   then speak only if the steady state differs from the last one spoken.
 * - Trend ("insufficient charging power"): input steadily on (no change) for kWeakSettleSec before and through the window, the battery under kWeakBelowPct, and the stored charge
 *   fell by kWeakDropMah or more over kWeakWindowSec. The gauge's counter adds up every in and out, so a charger
 *   whose output swings above and below the draw but keeps up stays quiet. Not checked near full, where the
 *   charger lets the battery drift down on purpose (topping up).
 * Each is spoken at most once per plug-in (a charger can be weak first and start cutting out later): again only
 * after no power for kUnpluggedSec, or for the trend, after the charge rose kWeakDropMah over a window.
 */
class PowerAlerts {
public:
    static constexpr double kPowerLostSec = 1.0;
    static constexpr double kPowerBackSec = 1.0;
    static constexpr double kPowerQuietSec = 1.0;
    static constexpr double kThermalHoldSec = 15.0;
    static constexpr double kThermalClearSec = 60.0;
    static constexpr double kWeakWindowSec = 60.0;
    static constexpr double kWeakDropMah = 6.0;  ///< three of the gauge's 2 mAh steps in 60 s: about 3 W net drain
    static constexpr double kUnstableRepeatSec = 60.0;  ///< "unstable" again while it keeps cutting out
    static constexpr double kWeakRepeatSec = 300.0;  ///< "insufficient" again while the battery keeps dropping
    static constexpr double kWeakSettleSec = 30.0;  ///< input steadily on this long before the window starts
    static constexpr double kWeakBelowPct = 90.0;
    static constexpr int kCycleChanges = 3;
    static constexpr double kCycleWindowSec = 30.0;
    static constexpr double kSteadySec = 10.0;
    static constexpr double kUnpluggedSec = 10.0;
    /** Charger alerts wait this long after the headset wakes (wireless earbuds: the INZONE Buds' dongle
     *  comes back about 2 s after a wake and the buds later still, so a "connected" at 5 s went unheard) */
    static constexpr double kWakeHoldSec = 15.0;

    PowerAlerts();

    /**
     * @param r this reading
     * @param now monotonic seconds
     * @return the alerts to speak now, in order (usually none)
     */
    std::vector<AlertSound> update(const PowerReading& r, double now);

    /** Forget the charger state and the charge trend (after standby): the next state is learned silently. */
    void resetPower();
    /** The headset just woke from standby: its USB-C input can drop and come back for a moment, so charger
     *  connected / disconnected wait kWakeHoldSec and the blip doesn't count towards "unstable". Then "charger
     *  connected" is said if power is in (on every wake), or "disconnected" if it was
     *  unplugged meanwhile and that wasn't said yet. */
    void wake(double now) {
        wakeUntil_ = now + kWakeHoldSec;
        // Only after real sleep: a few seconds of standby (headset taken off and put back on) says nothing
        wakePending_ = now - lastResume_ <= kResumeWakeSec;
        lastWake_ = now;
    }
    /** The system just came back from sleep (suspend): the USB-C input dropped while it slept and is still
     *  renegotiating, so charger alerts wait kWakeHoldSec, then speak only a real change. No announcement: the
     *  headset may stay in standby. Noticed together with the wake (in either order), it is that wake's sleep. */
    void resumed(double now) {
        wakeUntil_ = std::max(wakeUntil_, now + kWakeHoldSec);
        lastResume_ = now;
        if (now - lastWake_ <= kSameWakeSec) wakePending_ = true;
    }
    /** A wake this soon after coming back from sleep counts as waking from sleep (the announcement) */
    static constexpr double kResumeWakeSec = 30.0;
    static constexpr double kSameWakeSec = 2.0;
    /** @return the last charger identity seen (empty if none yet) */
    const std::string& chargerId() const { return chargerId_; }

    /** @return the charger state accepted so far: 1 powered, 0 not, -1 not learned yet */
    int acceptedPower() const { return accepted_; }
    /** @return the NiMH segments the panel shows for each controller (-1 unknown) */
    int leftNimhBars() const { return leftNimh_.bars(); }
    int rightNimhBars() const { return rightNimh_.bars(); }
    /** @return true while the input keeps coming and going */
    bool cycling() const { return cycling_; }
    /** @return the charger can't keep up right now: cutting out, or the charge clearly dropping over the window
     *  (clears once the drop is under half the threshold). Shown as the charger tile's yellow. */
    bool chargerShort() const { return cycling_ || weakNow_; }

private:
    void trackInput(int powered, double now);
    void updatePower(int powered, double now, std::vector<AlertSound>& out);
    void updateThermal(int throttled, double now, std::vector<AlertSound>& out);
    void updateWeak(const PowerReading& r, double now, std::vector<AlertSound>& out);
    void trackCharger(const std::string& id);

    LevelWatcher headset_;
    LevelWatcher left_;
    LevelWatcher right_;
    NimhLevel leftNimh_;
    NimhLevel rightNimh_;

    int candidate_ = -1;        ///< latest raw input state
    double candidateSince_ = 0;
    int accepted_ = -1;         ///< state after the hold times
    int announced_ = -1;        ///< last state spoken (or learned silently)
    double lastPowerAlert_ = -1e9;
    double wakeUntil_ = -1e9;   ///< charger alerts held until then (after waking)
    bool wakePending_ = false;  ///< say "connected" once the wake hold ends, if power is in
    double lastResume_ = -1e9;  ///< when the system last came back from sleep
    double lastWake_ = -1e9;

    double throttledSince_ = -1;  ///< since when the limit has held (-1: not now)
    double lastThermalAt_ = -1e9;  ///< the last thermal reading
    double clearSince_ = -1;      ///< since when it has been off (-1: on, or never seen)
    bool thermalArmed_ = true;

    int lastRaw_ = -1;               ///< last readable input state
    double lastRawChange_ = -1e9;    ///< when it last changed
    double lastPowerSeen_ = -1e9;    ///< when power was last seen at the input
    std::deque<double> changes_;     ///< times of input changes in the last kCycleWindowSec
    bool cycling_ = false;

    std::deque<std::pair<double, double>> charge_;  ///< (time, mAh) while a charger is present
    std::string chargerId_;       ///< the charger's identity, as last seen
    bool weakNow_ = false;        ///< the charge is clearly dropping on a settled charger
    double lastWeak_ = -1e9;      ///< when "insufficient charging power" was last said
    double lastUnstable_ = -1e9;  ///< when "charger connection unstable" was last said
};

/** Reads the charger input, the kernel battery %, the stored charge and the thermal limit from sysfs. */
class PowerInputReader {
public:
    /** @param root prefix for /sys (tests) */
    explicit PowerInputReader(const std::string& root = "");
    ~PowerInputReader();
    PowerInputReader(const PowerInputReader&) = delete;
    PowerInputReader& operator=(const PowerInputReader&) = delete;

    /** @return 1 power at the USB-C input, 0 none, -1 unknown */
    int inputPowered() const;
    /** @return the kernel's battery %, NaN if unreadable */
    double kernelBatteryPct() const;
    /** @return the fuel gauge's stored charge in mAh, NaN if unreadable */
    double chargeNowMah() const;
    /** @return 1 if a CPU or GPU cooling device limits clocks, 0 if none, -1 if there are none to read */
    int throttled() const;
    /** @return the USB-C PD charger's identity ("id_header/product"), empty if the Frame isn't taking power or
     *  the charger gives none (plain USB-C chargers) */
    std::string chargerId() const;

private:
    std::string root_;
    int chargerOnline_ = -1;  ///< fd of the charger's "online" (VBUS valid)
    int sourceOnline_ = -1;   ///< fd of the USB-C port's "online" (a partner supplies power)
    int capacity_ = -1;
    int chargeNow_ = -1;
    std::vector<int> cooling_;  ///< cur_state of the CPU and GPU cooling devices
};

/** Plays alert files one after another with pw-play, without blocking. A player that hangs is stopped, so it can't
 *  hold up the alerts after it. */
class AlertPlayer {
public:
    /**
     * @param soundsDir folder with the .mp3 files (no trailing slash)
     * @param maxPlaySec a player still running after this long is stuck (the longest clip takes 4.4 s)
     */
    explicit AlertPlayer(std::string soundsDir, double maxPlaySec = 15.0);
    ~AlertPlayer();
    AlertPlayer(const AlertPlayer&) = delete;
    AlertPlayer& operator=(const AlertPlayer&) = delete;

    /** Queues a sound (at most a few wait; older ones are dropped). */
    void play(AlertSound sound, int volumePct = 100);
    /** Reaps a finished player and starts the next queued sound. Call on every loop. */
    void tick();

private:
    std::string dir_;
    std::deque<std::pair<AlertSound, int>> queue_;  ///< sound, volume %
    double maxPlaySec_;
    pid_t child_ = -1;
    double childSince_ = 0;
    std::vector<pid_t> stopped_;  ///< killed players still to be reaped
};

}  // namespace frame_perf_overlay
