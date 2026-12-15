// Redux PC link: the numbers the redux PC helper sends over UDP while SteamVR on the PC streams to the Frame.
// One JSON datagram about twice a second. Values go N/A a few seconds after the last one, which hides the PC column.
#pragma once

#include "metric_store.h"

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
    PcLink() = default;
    ~PcLink();
    PcLink(const PcLink&) = delete;
    PcLink& operator=(const PcLink&) = delete;

    /** Drains the socket (the newest packet wins). Values expire kExpireSec after the last good packet. */
    void poll(frame_perf_overlay::MetricStore& store, double now);

    static constexpr double kExpireSec = 3.0;
    /** How long a stream may run without the helper before the panel says so. */
    static constexpr double kMissingSec = 30.0;

    /** The Alerts page's "PC helper warning" switch. */
    void setMissingWarning(bool on) { warnMissing_ = on; }

private:
    int fd_ = -1;
    double heard_ = -1e9;
    double lastOpenTry_ = -1e9;
    bool active_ = false;
    bool warnMissing_ = true;
    double streamSince_ = 0.0;   ///< when vrlink was first seen; 0 = not streaming
    double lastStreamLook_ = -1e9;

    void updateMissing(frame_perf_overlay::MetricStore& store, double now);

    bool open(double now);
};
