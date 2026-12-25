// Redux PC link: the numbers the redux PC helper sends over UDP while SteamVR on the PC streams to the Frame.
// One JSON datagram about twice a second. Values go N/A a few seconds after the last one, which hides the PC column.
#pragma once

#include "metric_store.h"
#include "stream_finder.h"

#include <string>

/** UDP port the headset listens on. */
constexpr int kPcLinkPort = 27871;

/**
 * Writes one packet's values into the store. Keys that are missing or null become N/A.
 * @return false if it isn't a redux PC packet (the values are left alone)
 */
bool applyPcPacket(const std::string& packet, frame_perf_overlay::MetricStore& store, double now);

/** Sets every PC and Streaming metric N/A. */
void setPcNa(frame_perf_overlay::MetricStore& store, frame_perf_overlay::Reason reason, double now);

class PcLink {
public:
    explicit PcLink(int port = kPcLinkPort) : port_(port) {}
    ~PcLink();
    PcLink(const PcLink&) = delete;
    PcLink& operator=(const PcLink&) = delete;

    /**
     * Drains the socket (the newest packet wins). Values expire kExpireSec after the last good packet arrived. What
     * queued up while nobody read it (standby) counts by when it arrived, not by when it is read.
     */
    void poll(frame_perf_overlay::MetricStore& store, double now);

    static constexpr double kExpireSec = 3.0;
    /** How long a stream may run without the helper before the panel says so. */
    static constexpr double kMissingSec = 30.0;

    /** The Alerts page's "PC helper warning" switch. */
    void setMissingWarning(bool on) { warnMissing_ = on; }

private:
    int port_;
    int fd_ = -1;
    double heard_ = -1e9;
    double heardBoot_ = -1e9;  ///< the same on the clock that runs on while the headset sleeps
    double lastOpenTry_ = -1e9;
    bool active_ = false;
    bool warnMissing_ = true;
    StreamFinder stream_;

    void updateMissing(frame_perf_overlay::MetricStore& store, double now);

    bool open(double now);
};
