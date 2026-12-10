// Voice alerts (redux): battery 50 / 20 / 10 / 5 % while it runs down, and charger power lost / back.
// PowerAlerts is the pure decision logic (tested); PowerInputReader and AlertPlayer are the thin I/O around it.
#pragma once

#include <array>
#include <deque>
#include <limits>
#include <string>
#include <sys/types.h>
#include <vector>

namespace frame_perf_overlay {

/** One spoken alert; each has its own sound file. */
enum class AlertSound { Battery50, Battery20, Battery10, Battery5, ChargerConnected, ChargerDisconnected };

/** @return the sound's file name (in the sounds folder), e.g. "Battery50.mp3" */
const char* alertFileName(AlertSound sound);

/** What PowerAlerts needs from one reading. */
struct PowerReading {
    double batteryPct = std::numeric_limits<double>::quiet_NaN();///< the headset battery % as the panel shows it (NaN: unknown)
    /** Whether power reaches the USB-C input at all: 1 yes, 0 no, -1 unknown. This is "is there a supply", never
     *  "is the battery taking charge" (a full or topping-up battery takes nothing while the supply is fine). */
    int inputPowered = -1;
};

/**
 * Decides when to speak. Call update() every couple of seconds while the headset is worn.
 *
 * Battery: a level is spoken when the % goes down through it (at or below it for kBatteryHoldSec), never on the
 * way up. It can be spoken again only after the % has climbed kRearmPoints above it (charging), so wobble around
 * a level never repeats it. Levels already passed when the app starts are not spoken. If several levels are
 * passed at once (after standby), only the lowest is spoken.
 *
 * Charger: decided only on whether power reaches the input, never on how much flows. "Disconnected" needs the
 * input gone for kPowerLostSec straight, "connected" needs it back for kPowerBackSec. The first state seen (start,
 * or after standby via resetPower) is learned silently. At most one charger alert per kPowerQuietSec; a change
 * held back by that is spoken afterwards only if it still stands.
 */
class PowerAlerts {
public:
    static constexpr std::array<double, 4> kLevels {50, 20, 10, 5};
    static constexpr double kRearmPoints = 3.0;
    static constexpr double kBatteryHoldSec = 6.0;
    static constexpr double kPowerLostSec = 1.0;
    static constexpr double kPowerBackSec = 1.0;
    static constexpr double kPowerQuietSec = 1.0;

    /**
     * @param r this reading
     * @param now monotonic seconds
     * @return the alerts to speak now, in order (usually none)
     */
    std::vector<AlertSound> update(const PowerReading& r, double now);

    /** Forget the charger state (after standby), so the next state is learned without speaking. */
    void resetPower();

    /** @return the charger state accepted so far: 1 powered, 0 not, -1 not learned yet */
    int acceptedPower() const { return accepted_; }

private:
    void updateBattery(double pct, double now, std::vector<AlertSound>& out);
    void updatePower(int powered, double now, std::vector<AlertSound>& out);

    bool haveBattery_ = false;
    std::array<bool, 4> armed_ {};               ///< the level may be spoken
    std::array<double, 4> belowSince_ {-1, -1, -1, -1};  ///< since when the % has been at or below it (-1: not)

    int candidate_ = -1;        ///< latest raw input state
    double candidateSince_ = 0;
    int accepted_ = -1;         ///< state after the hold times
    int announced_ = -1;        ///< last state spoken (or learned silently)
    double lastPowerAlert_ = -1e9;
};

/** Reads the charger input and kernel battery % from sysfs (a few tiny files, opened once). */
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

private:
    int chargerOnline_ = -1;  ///< fd of the charger's "online" (VBUS valid)
    int sourceOnline_ = -1;   ///< fd of the USB-C port's "online" (a partner supplies power)
    int capacity_ = -1;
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
    /** Reaps a finished player and starts the next queued sound. Call on every tick. */
    void tick();

private:
    std::string dir_;
    std::deque<AlertSound> queue_;
    pid_t child_ = -1;
};

}  // namespace frame_perf_overlay
