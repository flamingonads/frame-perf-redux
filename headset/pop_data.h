// What the pop-outs below the panel show: three minutes of power and network, the battery and charger, and an
// estimate of the power each process uses. The headset can't measure power per process: the CPU rails' watts are
// shared out by processor time and the GPU rail's by GPU time.
#pragma once

#include "process_scan.h"
#include "series.h"

#include <utility>
#include <cmath>
#include <deque>
#include <future>
#include <map>
#include <string>
#include <vector>

constexpr double kBelowGraphSec = 180;
constexpr int kUsageRows = 10;
constexpr double kUsageWindowSec = 30;  ///< the power users are averaged over this long, all the time

struct UsageRow {
    std::string name;
    double cpu = 0;    ///< % of one core
    double gpu = -1;   ///< % of the GPU's time, -1 = can't be read for this process
    double watts = 0;  ///< estimate
};

/** Readings for the power pop-out. NaN = couldn't be read */
struct PowerNow {
    double usedW = NAN, inW = NAN, inV = NAN, inA = NAN, offeredW = NAN, offeredV = NAN, offeredA = NAN;
    double batteryW = NAN, batteryPct = NAN, batteryV = NAN, fullMah = NAN, designMah = NAN, tempC = NAN, cycles = NAN;
};

/** The processes' share over the last kUsageWindowSec */
struct Usage {
    std::vector<UsageRow> rows;  ///< most power first, at most kUsageRows
    double usedW = NAN;          ///< the whole headset over the same time
    double sharedW = 0;          ///< what was shared out between all processes
    double seconds = 0;          ///< 0 = no figures yet
};

/** One reading of every process: what each used since the reading before */
struct UsageSample {
    struct Process {
        std::string name;
        double cpu = 0;   ///< % of one core
        double gpu = -1;  ///< % of the GPU's time, -1 = can't be read
    };
    double t = 0, dt = 0;  ///< dt 0 = nothing to compare with yet
    double cpuW = 0, gpuW = 0, usedW = 0;
    std::vector<Process> processes;
};

/** The samples' average, with the watts shared out */
Usage summarize(const std::deque<UsageSample>& samples);

/** Shares the watts out by time. Fills each row's watts, sorts and cuts to kUsageRows. @return the watts shared */
double shareWatts(std::vector<UsageRow>& rows, double cpuW, double gpuW);

/** Bytes received and sent so far, by interface */
using NetCounters = std::map<std::string, std::pair<unsigned long long, unsigned long long>>;

/**
 * Mbit/s down and up over dt seconds: the busiest interface, never the sum. The headset's two Wi-Fi interfaces
 * share one radio and each counts the same traffic.
 */
std::pair<double, double> busiestRate(const NetCounters& before, const NetCounters& after, double dt);

class PopData {
public:
    /** Call often. While the headset is worn: a point of each graph every 2 s and a reading of the processes every 3 s,
     *  so the pop-outs are already full when they open */
    void record(bool worn, double now);
    /** The two Wi-Fi links' signal in dBm, NaN without a connection. Before record() */
    void setSignals(double dongle, double home) { dbm_[0] = dongle, dbm_[1] = home; }

    const History& used() const { return used_; }
    const History& in() const { return in_; }
    const History& down() const { return down_; }
    const History& up() const { return up_; }
    const History& signal(int link) const { return signal_[link]; }  ///< 0 the dongle, 1 home Wi-Fi
    const PowerNow& power() const { return now_; }
    const Usage& usage() const { return usage_; }
    unsigned version() const { return version_; }  ///< changes when anything above does

private:
    void findPaths();
    bool found_ = false;
    std::string vph_, gfx_, apc_[3], usbV_, usbA_, battery_, source_;
    History used_, in_, down_, up_, signal_[2];
    double dbm_[2] = {NAN, NAN};
    PowerNow now_;
    Usage usage_;
    double nextRecord_ = 0, lastRecord_ = -1;
    NetCounters net_;
    unsigned version_ = 0;

    // The processes are read on a thread of their own, so the ball never waits for it. Only that thread touches
    // scanner_, gpuNs_ and lastScan_
    UsageSample scan(double now);
    ProcessScanner scanner_;
    std::map<std::string, unsigned long long> gpuNs_;  ///< per GPU client ("pid:client"), last reading
    double lastScan_ = -1, nextScan_ = 0;
    std::deque<UsageSample> samples_;
    std::future<UsageSample> scanning_;  ///< last, so it is waited for before the rest goes
};
