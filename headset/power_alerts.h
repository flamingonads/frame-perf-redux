// Voice alerts (redux): headset battery 50 / 20 / 10 / 5 % and controller batteries 20 / 10 / 5 % while they run
// down, charger power lost / back, thermal limit held, and a charger too weak to keep the battery up.
// PowerAlerts is the pure decision logic (tested); PowerInputReader and AlertPlayer are the thin I/O around it.
#pragma once

#include <array>
#include <deque>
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
    ChargerConnected,
    ChargerDisconnected,
    ThermalLimit,
    WeakCharger,
};

/** The five switches on the Alerts page. */
enum class AlertKind { HeadsetBattery, ControllerBattery, Charger, Thermal, WeakCharger };

/** @return the sound's file name (in the sounds folder), e.g. "FrameBattery50.mp3" */
const char* alertFileName(AlertSound sound);
/** @return which switch the sound belongs to */
AlertKind alertKind(AlertSound sound);

constexpr double kNoReading = std::numeric_limits<double>::quiet_NaN();

/** What PowerAlerts needs from one reading. NaN / -1 = unknown (that part is left as it was). */
struct PowerReading {
    double batteryPct = kNoReading;  ///< the headset battery % as the panel shows it
    /** Whether power reaches the USB-C input at all: 1 yes, 0 no, -1 unknown. This is "is there a supply", never
     *  "is the battery taking charge" (a full or topping-up battery takes nothing while the supply is fine). */
    int inputPowered = -1;
    double leftPct = kNoReading;     ///< left controller battery %
    double rightPct = kNoReading;    ///< right controller battery %
    int throttled = -1;              ///< 1 while a CPU or GPU cooling device limits clocks (the "Thermal limit" pill)
    double chargeNowMah = kNoReading;  ///< the fuel gauge's stored charge (mAh), the "charger too weak" trend
};

/**
 * Speaks a battery level when the % goes down through it (at or below it for the hold time), never on the way
 * up. A level can be spoken again only after the % has climbed rearmPoints above it, so wobble never repeats it.
 * Levels already passed at the first reading are not spoken; several passed at once give only the lowest.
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
};

/**
 * Decides when to speak. Call update() about once a second while the headset is worn. Every alert is decided
 * even when its switch is off (the caller filters), so switching one on never speaks a stale change.
 *
 * Charger: decided only on whether power reaches the input, never on how much flows. A change must hold for
 * kPowerLostSec / kPowerBackSec, and at most one charger alert per kPowerQuietSec. The first state seen (start,
 * or after standby via resetPower) is learned silently.
 *
 * Thermal: spoken when the limit has held for kThermalHoldSec; again only after kThermalClearSec without it.
 *
 * Charger too weak: while power has been in for kWeakWindowSec straight and the battery is under kWeakBelowPct,
 * the stored charge has fallen by kWeakDropMah or more over the last kWeakWindowSec. The gauge's counter adds up
 * every in and out, so a charger that cycles above and below the draw but keeps up stays quiet. Spoken once per
 * plug-in; again only after unplugging or after the charge has risen kWeakDropMah over a window. Not checked near
 * full, where the charger lets the battery drift down on purpose (topping up).
 */
class PowerAlerts {
public:
    static constexpr double kPowerLostSec = 1.0;
    static constexpr double kPowerBackSec = 1.0;
    static constexpr double kPowerQuietSec = 1.0;
    static constexpr double kThermalHoldSec = 15.0;
    static constexpr double kThermalClearSec = 60.0;
    static constexpr double kWeakWindowSec = 180.0;
    static constexpr double kWeakDropMah = 6.0;  ///< about 1 W net drain over 3 min on this 8.8 V pack (to be tuned)
    static constexpr double kWeakBelowPct = 90.0;

    PowerAlerts();

    /**
     * @param r this reading
     * @param now monotonic seconds
     * @return the alerts to speak now, in order (usually none)
     */
    std::vector<AlertSound> update(const PowerReading& r, double now);

    /** Forget the charger state and the charge trend (after standby): the next state is learned silently. */
    void resetPower();

    /** @return the charger state accepted so far: 1 powered, 0 not, -1 not learned yet */
    int acceptedPower() const { return accepted_; }

private:
    void updatePower(int powered, double now, std::vector<AlertSound>& out);
    void updateThermal(int throttled, double now, std::vector<AlertSound>& out);
    void updateWeak(const PowerReading& r, double now, std::vector<AlertSound>& out);

    LevelWatcher headset_;
    LevelWatcher left_;
    LevelWatcher right_;

    int candidate_ = -1;        ///< latest raw input state
    double candidateSince_ = 0;
    int accepted_ = -1;         ///< state after the hold times
    int announced_ = -1;        ///< last state spoken (or learned silently)
    double lastPowerAlert_ = -1e9;

    double throttledSince_ = -1;  ///< since when the limit has held (-1: not now)
    double clearSince_ = -1;      ///< since when it has been off (-1: on, or never seen)
    bool thermalArmed_ = true;

    std::deque<std::pair<double, double>> charge_;  ///< (time, mAh) while powered
    bool weakArmed_ = true;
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

private:
    int chargerOnline_ = -1;  ///< fd of the charger's "online" (VBUS valid)
    int sourceOnline_ = -1;   ///< fd of the USB-C port's "online" (a partner supplies power)
    int capacity_ = -1;
    int chargeNow_ = -1;
    std::vector<int> cooling_;  ///< cur_state of the CPU and GPU cooling devices
};

/** Plays alert files one after another with pw-play, without blocking. */
class AlertPlayer {
public:
    /** @param soundsDir folder with the .mp3 files (no trailing slash) */
    explicit AlertPlayer(std::string soundsDir);
    ~AlertPlayer();
    AlertPlayer(const AlertPlayer&) = delete;
    AlertPlayer& operator=(const AlertPlayer&) = delete;

    /** Queues a sound (at most a few wait; older ones are dropped). */
    void play(AlertSound sound);
    /** Reaps a finished player and starts the next queued sound. Call on every loop. */
    void tick();

private:
    std::string dir_;
    std::deque<AlertSound> queue_;
    pid_t child_ = -1;
};

}  // namespace frame_perf_overlay
