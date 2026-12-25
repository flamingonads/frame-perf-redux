// Readers for the redux panel additions: GPU memory and the audio devices.
#pragma once

#include <functional>
#include <memory>
#include <string>

/** What the audio card shows: the default output and input. */
struct AudioDevices {
    bool valid = false;      ///< pactl answered
    std::string outName;     ///< shortened description ("INZONE Buds")
    double outVolPct = -1;   ///< average of the channels; -1 = unknown
    bool outMuted = false;
    bool outHeadphones = false;  ///< not the headset's own speakers
    std::string inName;
    double inVolPct = -1;
    bool inMuted = false;
};

/**
 * Memory the GPU holds right now (resident GEM objects in debugfs dri/N/gem), in GiB.
 * @return GiB, or NaN when the file can't be read
 */
double readGpuMemGib();

/**
 * Asks PipeWire (through pactl) for the default sink and source. Takes about 40 ms; gives up after 3 s.
 * @return the devices (valid = false if pactl failed)
 */
AudioDevices queryAudioDevices();

/**
 * The audio devices without ever holding up the panel: each query runs on its own thread. A quick answer (the usual
 * case) is returned at once; a slow one is picked up by the next read, and meanwhile the last answer stands.
 */
class AudioDevicesReader {
public:
    using Query = std::function<AudioDevices()>;
    explicit AudioDevicesReader(Query query = queryAudioDevices, double waitSec = 0.2);

    /** Called every 5 s. @return the devices (valid = false while the audio system doesn't answer) */
    AudioDevices read();

private:
    struct Job;
    Query query_;
    double waitSec_;
    std::shared_ptr<Job> job_;  ///< a query that hasn't answered yet
    AudioDevices last_;
};

/**
 * Shortens a device description for the panel: "INZONE Buds Analog Stereo" → "INZONE Buds",
 * "Built-in Audio Playback" → "Built-in".
 */
std::string shortDeviceName(std::string name);
