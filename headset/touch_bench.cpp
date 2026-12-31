#include "touch_bench.h"

#include "sane_ms.h"

#include <algorithm>

void Benchmark::start(double now) {
    reset();
    state_ = State::Running;
    startedAt_ = now;
}

void Benchmark::stop(double now) {
    if (state_ != State::Running) return;
    ran_ = std::min(now - startedAt_, kBenchSec);
    state_ = State::Done;
}

void Benchmark::reset() {
    state_ = State::Idle;
    ran_ = intervalSum_ = 0;
    cpu_.clear();
    gpu_.clear();
    reprojected_ = 0;
}

void Benchmark::add(const BenchFrame& f) {
    if (state_ != State::Running || f.intervalMs <= 0) return;
    if (!saneMs(f.intervalMs) || !saneMs(f.cpuMs) || !saneMs(f.gpuMs)) return;
    intervalSum_ += f.intervalMs;
    cpu_.push_back(static_cast<float>(f.cpuMs));
    gpu_.push_back(static_cast<float>(f.gpuMs));
    reprojected_ += f.reprojected;
}

void Benchmark::tick(double now) {
    if (state_ == State::Running && now - startedAt_ >= kBenchSec) stop(now);
}

double Benchmark::seconds(double now) const {
    return state_ == State::Running ? std::min(now - startedAt_, kBenchSec) : ran_;
}

BenchResult Benchmark::result() const {
    BenchResult r;
    r.frames = static_cast<int>(cpu_.size());
    if (r.frames == 0) return r;
    r.fps = 1000.0 * r.frames / intervalSum_;
    r.reprojectedPct = 100.0 * reprojected_ / r.frames;
    auto figures = [](const std::vector<float>& v, double& avg, double& high, double& low) {
        double sum = 0;
        high = low = v.front();
        for (float ms : v) {
            sum += ms;
            high = std::max(high, static_cast<double>(ms));
            low = std::min(low, static_cast<double>(ms));
        }
        avg = sum / v.size();
    };
    figures(cpu_, r.cpuAvg, r.cpuHigh, r.cpuLow);
    figures(gpu_, r.gpuAvg, r.gpuHigh, r.gpuLow);
    return r;
}
