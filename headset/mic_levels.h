// How loud the headset's own microphone is, for the voice bars on the mic cards: what every app on the headset can hear, so
// silence while it is muted. A recorder of its own runs only while a mic card is on screen. No sound is kept.
#pragma once

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

/** Peaks (0 to 1) of 16-bit sound, one per 50 ms; what is left over waits for the next call */
class PeakReader {
public:
    static constexpr int kRate = 8000, kPerBin = kRate / 20;
    void add(const short* samples, size_t count, std::vector<float>& peaks);

private:
    int count_ = 0, peak_ = 0;
};

class MicLevels {
public:
    ~MicLevels() { want(false); }
    void want(bool wanted);
    /** The peaks since the last call */
    std::vector<float> take();

private:
    void run(int fd);
    void end();
    std::thread thread_;
    std::mutex mutex_;
    std::vector<float> peaks_;
    std::atomic<bool> done_ {false};  ///< the recorder ended by itself
    int child_ = -1, fd_ = -1;
    double startedAt_ = -1e9;
};
