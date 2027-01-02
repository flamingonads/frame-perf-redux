// The benchmark tool: a 60 second frame benchmark. Pure logic, fed one compositor frame at a time.
#pragma once

#include <vector>

constexpr double kBenchSec = 60.0;

struct BenchFrame {
    double intervalMs = 0;  ///< time since the app's previous frame
    double cpuMs = 0, gpuMs = 0;
    bool reprojected = false;
};

struct BenchResult {
    int frames = 0;
    double fps = 0, reprojectedPct = 0;
    double cpuAvg = 0, cpuHigh = 0, cpuLow = 0;
    double gpuAvg = 0, gpuHigh = 0, gpuLow = 0;
};

class Benchmark {
public:
    enum class State { Idle, Running, Done };
    void start(double now);
    void stop(double now);  ///< ends early and keeps what was measured
    void reset();
    void add(const BenchFrame& frame);
    void tick(double now);  ///< ends the run after kBenchSec
    State state() const { return state_; }
    double seconds(double now) const;  ///< how long the run has lasted, or did last
    BenchResult result() const;
    /** Every frame's times, for the graphs */
    const std::vector<float>& cpu() const { return cpu_; }
    const std::vector<float>& gpu() const { return gpu_; }

private:
    State state_ = State::Idle;
    double startedAt_ = 0, ran_ = 0, intervalSum_ = 0;
    std::vector<float> cpu_, gpu_;
    int reprojected_ = 0;
};
