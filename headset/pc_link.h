// Redux PC link: the numbers the redux PC helper sends over UDP while SteamVR on the PC streams to the Frame.
// One JSON datagram about twice a second. Values go N/A a few seconds after the last one. While the stream goes on
// without them the PC parts stay and show the gap; once it has ended they go.
#pragma once

#include "metric_store.h"
#include "stream_finder.h"

#include <string>
#include <vector>

/** UDP port the headset listens on. */
constexpr int kPcLinkPort = 27871;

/** One frame the PC's compositor showed, for the benchmark. */
struct PcFrame {
    double at = 0;  ///< when its packet arrived, on poll()'s clock
    double intervalMs = 0, cpuMs = 0, gpuMs = 0;
    bool reprojected = false;
};

/**
 * Appends a packet's frames ("frames": interval, CPU and GPU in hundredths of a ms, reprojected; four per frame).
 * @return false if the packet has none: not a redux PC packet, or a helper too old to send them
 */
bool readPcFrames(const std::string& packet, double at, std::vector<PcFrame>& frames);

/**
 * Writes one packet's values into the store. Keys that are missing or null become N/A.
 * @return false if it isn't a redux PC packet (the values are left alone)
 */
bool applyPcPacket(const std::string& packet, frame_perf_overlay::MetricStore& store, double now);

/** Sets every PC and Streaming metric N/A: nothing streams. */
void setPcNa(frame_perf_overlay::MetricStore& store, frame_perf_overlay::Reason reason, double now);

/**
 * The numbers stopped but the stream goes on: what changes all the time goes N/A, and the game, its resolution and its
 * time stay (metric kPcHeld).
 * @param game a game ran on the PC
 */
void holdPc(frame_perf_overlay::MetricStore& store, bool game, double now);

/** The PC's busiest programs: CPU as % of one core, RAM in MiB. */
struct PcTop {
    std::vector<std::pair<std::string, double>> cpu, ram;
    bool ownMic = false;  ///< Windows records from a microphone of the PC's own
    bool old = false;     ///< the numbers stopped since, while the stream goes on
    unsigned version = 0;  ///< changes with every new list
};

/** The headset's microphone as it arrives on the PC, while a mic card asks for it. */
struct PcMic {
    std::vector<float> peaks;  ///< 0 to 1, one per 50 ms, since they were last taken
    int game = -1;             ///< 1 the game records it, 0 it doesn't, -1 no game
};

/** Takes the levels out of a packet. @return false if it is not one of those (the PC's numbers come in others) */
bool readPcMic(const std::string& packet, PcMic& mic);

/** Takes a packet's "top_cpu" / "top_ram" lists, when it has them (every other second). */
void readPcTop(const std::string& packet, PcTop& top);

class PcLink {
public:
    explicit PcLink(int port = kPcLinkPort, const std::string& procRoot = "/proc") : port_(port), stream_(procRoot) {}
    ~PcLink();
    PcLink(const PcLink&) = delete;
    PcLink& operator=(const PcLink&) = delete;

    /**
     * Drains the socket (the newest packet wins). Values expire kExpireSec after the last good packet arrived. What
     * queued up while nobody read it (standby) counts by when it arrived, not by when it is read.
     * Expired values are held (holdPc) while the stream goes on, for kMissingSec at most. They go at once when it ends,
     * which the helper itself only notices half a minute later.
     */
    void poll(frame_perf_overlay::MetricStore& store, double now);

    static constexpr double kExpireSec = 3.0;
    /** A stream counts as ended once its program is gone this long: one that reconnects starts it anew. */
    static constexpr double kStreamGoneSec = 2.0;

    /** The frames of every packet read since the last call, the ones the newest packet replaced included. */
    std::vector<PcFrame> takeFrames() {
        std::vector<PcFrame> out;
        out.swap(frames_);
        return out;
    }
    /** The newest lists, empty while the helper is away or too old to send them. */
    const PcTop& top() const { return top_; }
    /** The connected helper sends frames, so a benchmark can run on the PC. */
    bool sendsFrames() const { return active_ && sendsFrames_; }
    /** Asks the helper for the microphone's level, for the next three seconds. */
    void askForMic();
    PcMic takeMic() {
        PcMic out = mic_;
        mic_.peaks.clear();
        return out;
    }
    /** How long a stream may run without the helper before the panel says so. */
    static constexpr double kMissingSec = 30.0;

    /** How long the helper must say that no game runs before the game counts as closed. */
    static constexpr double kGameGoneSec = 3.0;

    /** The Alerts page's "PC helper warning" switch. */
    void setMissingWarning(bool on) { warnMissing_ = on; }

private:
    int port_;
    int fd_ = -1;
    double heard_ = -1e9;
    double heardBoot_ = -1e9;  ///< the same on the clock that runs on while the headset sleeps
    double lastOpenTry_ = -1e9;
    bool active_ = false;
    bool sendsFrames_ = false;
    std::vector<PcFrame> frames_;
    PcTop top_;
    PcMic mic_;
    unsigned helperAddress_ = 0;  ///< where its numbers come from, network order
    unsigned short helperPort_ = 0;
    bool warnMissing_ = true;
    bool gameRan_ = false;      ///< in the newest packet
    bool gameOn_ = false;       ///< a game runs on the PC (metric kPcGameOn)
    double noGameSince_ = -1.0; ///< since when the helper says there is none, -1 while there is
    bool held_ = false;         ///< the numbers stopped, the stream goes on
    StreamFinder stream_;
    double streamSince_ = 0.0;  ///< StreamFinder's answer
    bool streamSeen_ = false;   ///< found since the helper connected. Never found: only the numbers tell
    double streamGone_ = -1.0;  ///< since when it has been gone, -1 while it is there
    bool streamOver_ = false;
    double lastPoll_ = -1e9;
    double listeningSince_ = -1e9;  ///< the last time reading went on after a pause (standby)

    /** @param resumed the first poll after a pause @return true once the stream has ended and the helper still sends */
    bool watchStream(double now, bool resumed);
    void quiet(frame_perf_overlay::MetricStore& store, double now, bool expired);
    void updateMissing(frame_perf_overlay::MetricStore& store, double now);

    bool open(double now);
};
