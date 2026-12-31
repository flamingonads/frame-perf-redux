#include "mic_levels.h"

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <ctime>

extern char** environ;

namespace {
double seconds() {
    timespec t {};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
}  // namespace

void PeakReader::add(const short* samples, size_t count, std::vector<float>& peaks) {
    for (size_t i = 0; i < count; ++i) {
        peak_ = std::max(peak_, std::abs(static_cast<int>(samples[i])));
        if (++count_ < kPerBin) continue;
        peaks.push_back(std::min(1.0f, peak_ / 32767.0f));
        count_ = peak_ = 0;
    }
}

void MicLevels::want(bool wanted) {
    if (child_ > 0 && (!wanted || done_)) end();
    if (!wanted || child_ > 0 || seconds() - startedAt_ < 2) return;  // one that ended by itself: again in a moment
    startedAt_ = seconds();
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0) return;
    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_adddup2(&files, ends[1], 1);
    posix_spawn_file_actions_addopen(&files, 2, "/dev/null", O_WRONLY, 0);
    const char* args[] = {"parec", "--raw", "--format=s16le", "--rate=8000", "--channels=1", "--latency-msec=40",
                          "--client-name=Frame Perf mic level", nullptr};
    pid_t pid = -1;
    const int failed = posix_spawnp(&pid, args[0], &files, nullptr, const_cast<char* const*>(args), environ);
    posix_spawn_file_actions_destroy(&files);
    ::close(ends[1]);
    if (failed != 0) {
        ::close(ends[0]);
        return;
    }
    child_ = pid;
    fd_ = ends[0];
    done_ = false;
    thread_ = std::thread([this] { run(fd_); });
}

void MicLevels::end() {
    ::kill(child_, SIGTERM);  // its end closes the pipe, which ends the thread
    if (thread_.joinable()) thread_.join();
    ::waitpid(child_, nullptr, 0);
    ::close(fd_);
    child_ = fd_ = -1;
    std::lock_guard<std::mutex> lock(mutex_);
    peaks_.clear();
}

void MicLevels::run(int fd) {
    PeakReader reader;
    short samples[PeakReader::kPerBin];
    size_t held = 0;  // bytes: a read can end in the middle of a sample
    for (;;) {
        const ssize_t got = ::read(fd, reinterpret_cast<char*>(samples) + held, sizeof(samples) - held);
        if (got <= 0) break;
        held += static_cast<size_t>(got);
        const size_t whole = held / 2;
        std::lock_guard<std::mutex> lock(mutex_);
        reader.add(samples, whole, peaks_);
        if (peaks_.size() > 200) peaks_.erase(peaks_.begin(), peaks_.end() - 200);
        if (held % 2 != 0) reinterpret_cast<char*>(samples)[0] = reinterpret_cast<char*>(samples)[held - 1];
        held %= 2;
    }
    done_ = true;
}

std::vector<float> MicLevels::take() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<float> out;
    out.swap(peaks_);
    return out;
}
