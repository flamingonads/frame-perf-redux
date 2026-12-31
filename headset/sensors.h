// Reading /proc and /sys (read only, never writes).
#pragma once

#include "sensor_math.h"
#include "wifi_link.h"

#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <vector>

/** NaN, for a value that couldn't be read. */
constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();

/**
 * One channel of the power sensors (power*_input of a max34417).
 */
struct PowerChannel {
    std::string chip;    ///< the hwmon's name (max34417_10 and so on)
    std::string label;   ///< power*_label (vph, apc0 and so on)
    double watts = kNoValue;
    double volts = kNoValue;  ///< in*_input with the same label, mV → V (NaN if the chip has none)
};

/** One cpufreq policy (a cluster of cores sharing a clock). */
struct ClusterClock {
    std::string policy;          ///< "policy0", ...
    double curMHz = kNoValue;
    double maxMHz = kNoValue;    ///< scaling_max_freq: lower than the hardware max under a Playtime cap
    double hwMaxMHz = kNoValue;  ///< cpuinfo_max_freq, the hardware max (read once)
};

/**
 * What one read gave. Values that couldn't be read are kNoValue (NaN).
 */
struct SensorSample {
    // CPU
    double cpuUsagePct = kNoValue;     ///< load of all cores
    double cpuMaxCorePct = kNoValue;   ///< load of the busiest core
    double cpuFreqMHz = kNoValue;      ///< the fastest cluster's clock now
    double cpuBigFreqMHz = kNoValue;   ///< cpu7's clock now (the big core)
    // GPU
    double gpuFreqMHz = kNoValue;
    double gpuMaxFreqMHz = kNoValue;
    // temperatures (C)
    double cpuTempC = kNoValue;        ///< the highest of cpu*-thermal / cpuss*-thermal
    double gpuTempC = kNoValue;        ///< the highest of gpuss-*-thermal
    double ddrTempC = kNoValue;
    double batteryTempC = kNoValue;
    double displayTempC = kNoValue;    ///< near the (left) display (iio vadc)
    double exhaustTempC = kNoValue;    ///< near the fan's exhaust (iio vadc)
    double heatsinkTempC = kNoValue;   ///< near the heatsink's fins (iio vadc)
    // thermal limits (a cooling_device with cur_state > 0)
    bool throttleCpu = false;
    bool throttleGpu = false;
    // Steam Link's direct link
    WifiInfo wifi;
    WifiAdapters adapters;  ///< both interfaces (wifi is the combined link picked from these)
    // power (W)
    double powerMainW = kNoValue;      ///< the main power rail (vph)
    double powerRailsW = kNoValue;     ///< the sum of every channel but vph (they branch off vph, so never add them to it)
    std::vector<PowerChannel> powerChannels;
    // battery
    double batteryPct = kNoValue;
    double batteryVoltageV = kNoValue;
    double batteryCurrentMa = kNoValue;  ///< current_now (with the driver's sign)
    std::string batteryStatus;           ///< Charging / Discharging / Not charging / Full
    bool chargerOnline = false;
    bool haveBattery = false;            ///< the battery's power_supply was found (else its values are "not found")
    bool haveCharger = false;            ///< the charger's power_supply was found
    // the rest
    double fanRpm = kNoValue;          ///< fan speed (fan1_input / 2)
    double memUsedGiB = kNoValue;
    double memTotalGiB = kNoValue;

    // The full (non-compact) rows and the new widgets. Strings are empty and ints -1 when unknown.
    std::vector<double> corePct;          ///< load per core, index = core number (NaN until the second read)
    std::vector<ClusterClock> clusters;   ///< per cpufreq policy, ascending
    double powerUnmeasuredW = kNoValue;   ///< vph − the measured rails (N/A if any rail failed to read)
    double npuTempC = kNoValue;           ///< nsph* zones, max
    double cameraTempC = kNoValue;        ///< camera* zones, max
    double videoTempC = kNoValue;
    double wifiTempC = kNoValue;          ///< vadc board spots
    double flashTempC = kNoValue;
    double nrfTempC = kNoValue;
    double connectorTempC = kNoValue;
    bool haveSource = false;              ///< the USB-C source power_supply (tcpm-source-psy-*)
    double batteryAvgCurrentMa = kNoValue;  ///< current_avg, + = into the battery
    double chargeNowMah = kNoValue;
    double chargeFullMah = kNoValue;
    double chargeDesignMah = kNoValue;
    std::string batteryHealth;
    long long batteryCycles = -1;
    std::string chargerStatusDetailed;    ///< raw status_detailed text
    int chargingEnable = -1;
    int chargingPause = -1;
    double setCurrentA = kNoValue;        ///< constant_charge_current
    double setCurrentMaxA = kNoValue;     ///< constant_charge_current_max
    bool sourceOnline = false;
    std::string usbType;                  ///< raw usb_type ("[PD] C PD_PPS")
    double sourceV = kNoValue;            ///< voltage_now of the USB-C source: the PD contract voltage
    double sourceAMax = kNoValue;         ///< current_max: the PD contract current
    double usbInV = kNoValue;             ///< vadc usb_sns (what arrives), only read while plugged in
    double usbInA = kNoValue;             ///< vadc iin_fb, only read while plugged in
    double uptimeS = kNoValue;            ///< /proc/uptime, includes suspend
    double selfCpuPct = kNoValue;         ///< own CPU, % of one core, since the previous readSelfCost()
    double selfRssMiB = kNoValue;
    double selfPowerW = kNoValue;         ///< estimate: own share of busy CPU × CPU rails (apc0-2)
};

/**
 * Finds the sensors once at start, then reads the same open files again and again.
 */
class Sensors {
public:
    Sensors() = default;
    ~Sensors();
    Sensors(const Sensors&) = delete;
    double steamVrBatteryPct_ = std::numeric_limits<double>::quiet_NaN();
    double steamVrBatteryAt_ = -1e9;  ///< monotonic seconds of the last setSteamVrBatteryPct()
    std::function<double()> steamVrBatterySource_;
    Sensors& operator=(const Sensors&) = delete;

    /**
     * Scans hwmon, thermal_zone, power_supply and so on, and opens the files to read.
     * This is the only scan (once, at start).
     * @param root a folder put in front (for the tests' made-up /sys and /proc, normally empty)
     */
    void discover(const std::string& root = "");

    // One reader per scheduler source (core/metric_registry.h SourceId). Each re-reads its open files and writes
    // only its own fields of the sample. How often they run is the scheduler's business (the intervals are in
    // core/metric_registry.cpp): power and the wireless link every 2 s, the battery and the iio temperatures every
    // 5 s, the rest every update

    /** /proc/stat → cpuUsagePct, cpuMaxCorePct, corePct (a delta: NaN on the first read after resetCpuBaseline()). */
    void readCpuUsage(SensorSample& sample);
    /** Forgets the /proc/stat baseline, so the next readCpuUsage() starts a fresh delta. */
    void resetCpuBaseline();
    /** cpufreq → cpuFreqMHz (fastest cluster), cpuBigFreqMHz, clusters. */
    void readCpuClocks(SensorSample& sample);
    /** devfreq → gpuFreqMHz, gpuMaxFreqMHz. */
    void readGpuClock(SensorSample& sample);
    /** /proc/meminfo → memUsedGiB, memTotalGiB. */
    void readMemory(SensorSample& sample);
    /** thermal_zone → cpuTempC, gpuTempC, ddrTempC, npuTempC, cameraTempC, videoTempC. */
    void readThermal(SensorSample& sample);
    /** iio vadc → displayTempC, exhaustTempC, heatsinkTempC, the Wi-Fi / flash / nRF / connector spots. */
    void readIioTemps(SensorSample& sample);
    /** cooling_device → throttleCpu, throttleGpu. */
    void readThrottle(SensorSample& sample);
    /** hwmon fan1_input → fanRpm. */
    void readFan(SensorSample& sample);
    /** max34417 → powerMainW, powerRailsW, powerUnmeasuredW, powerChannels (watts + volts). */
    void readPower(SensorSample& sample);
    /** power_supply battery + charger + USB-C source, vadc USB input → the battery / charger / source fields. */
    void readBattery(SensorSample& sample);
    /**
     * The headset battery % as SteamVR shows it (NaN: unknown). readBattery() reports it instead of the kernel's
     * capacity while it is fresh (set within the last 30 s), so the panel matches SteamVR.
     */
    void setSteamVrBatteryPct(double pct);
    /** Asks SteamVR for the headset battery % (NaN: unknown) at each battery read, so the % never comes from a
     *  stale value or the kernel while SteamVR has one. Set by SensorBridge; empty in tests and previews. */
    void setSteamVrBatterySource(std::function<double()> source) { steamVrBatterySource_ = std::move(source); }
    /** /proc/uptime → uptimeS. */
    void readUptime(SensorSample& sample);
    /**
     * Own cost → selfCpuPct, selfRssMiB, selfPowerW. CPU and power are a delta since the previous call: NaN on the
     * first call after resetSelfBaseline().
     * @param now monotonic seconds
     */
    void readSelfCost(SensorSample& sample, double now);
    /** Forgets the self-cost baseline. */
    void resetSelfBaseline();
    /**
     * nl80211 + statistics → wifi, adapters (rates are a delta since the previous call).
     * @param now monotonic seconds
     */
    void readWifi(SensorSample& sample, double now);
    /** Starts fresh byte-counter deltas (after a pause): the next readWifi gives no rates. */
    void resetWifiCounters();

    /**
     * The sensors that were found (for --print).
     * @return several lines of text for people
     */
    std::string describe() const;

private:
    friend struct SensorsTestAccess;

    /** A read-only file that stays open. */
    struct Source {
        std::string path;
        std::string name;  ///< the name, for display and sorting
        int fd = -1;
    };

    std::vector<Source> cpuTemps_;
    std::vector<Source> gpuTemps_;
    Source ddrTemp_;
    std::vector<Source> cpuFreqs_;     ///< policy*/scaling_cur_freq
    Source cpuBigFreq_;
    Source gpuFreq_;
    double gpuMaxFreqMHz_ = kNoValue;
    std::vector<Source> powers_;       ///< name = "chip/label"
    Source fan_;
    Source batCapacity_, batVoltage_, batCurrent_, batTemp_, batStatus_;
    Source chargerOnline_;
    Source procStat_;
    Source memInfo_;
    Source displayTemp_, exhaustTemp_, heatsinkTemp_;  ///< iio temperature (m°C)
    std::vector<Source> cpuCooling_;                   ///< cur_state of a cooling_device (cpufreq-cpu*)
    std::vector<Source> gpuCooling_;                   ///< cur_state of a cooling_device (devfreq-*gpu)
    WifiLink wifiLink_;

    sensor_math::CpuTicks prevTicks_;  ///< /proc/stat's last read, keyed by cpuN id (empty = no baseline)

    // The full (non-compact) rows' files
    std::vector<Source> powerVolts_;    ///< in*_input matching powers_[i] by label (fd -1 if none)
    std::vector<Source> cpuMaxFreqs_;   ///< policy*/scaling_max_freq, same index as cpuFreqs_
    std::vector<double> cpuHwMaxMHz_;   ///< policy*/cpuinfo_max_freq, read once at discover()
    std::vector<Source> npuTemps_, cameraTemps_, videoTemps_;
    Source wifiTemp_, flashTemp_, nrfTemp_, connectorTemp_;
    Source batCurrentAvg_, batChargeNow_, batChargeFull_, batChargeDesign_, batHealth_, batCycles_;
    Source chgStatusDetailed_, chgEnable_, chgPause_, chgCc_, chgCcMax_;
    Source srcOnline_, srcUsbType_, srcVoltage_, srcCurrentMax_;
    Source usbInV_, usbInA_;
    Source uptime_, selfStatm_;
    std::vector<size_t> cpuRailIdx_;    ///< indexes into powers_ of apc0-2 (the CPU rails), for the self-cost estimate
    bool haveSelfPrev_ = false;
    double prevSelfCpuSec_ = 0.0;
    double prevSelfAt_ = 0.0;
    uint64_t prevSysBusy_ = 0;

    /**
     * Opens a file read-only and makes a Source of it.
     * @param path the path
     * @param name the name
     * @return a Source with fd = -1 if it can't be opened
     */
    static Source openSource(const std::string& path, const std::string& name);

    /**
     * Reads an open file again from the start.
     * @param source the file to read
     * @param buffer where it goes
     * @param size the buffer's size
     * @return the bytes read, -1 on failure
     */
    static long readRaw(const Source& source, char* buffer, size_t size);

    /**
     * Reads a file that holds one whole number.
     * @param source the file to read
     * @param value where it goes
     * @return true if it was read
     */
    static bool readLong(const Source& source, long long& value);

    /**
     * Reads a one-line text file (without the line break at the end).
     * @param source the file to read
     * @return the text, empty on failure
     */
    static std::string readText(const Source& source);

    /**
     * The highest of several temperature files in C (they hold m°C).
     * @param sources the temperature files
     * @return the maximum, NaN if none can be read
     */
    static double maxTempC(const std::vector<Source>& sources);

    /**
     * Is any of these cooling devices limiting (cur_state > 0)?
     * @param sources the cur_state files
     * @return true if any is above 0
     */
    static bool anyCooling(const std::vector<Source>& sources);

    /** Closes every open file. */
    void closeAll();
};
