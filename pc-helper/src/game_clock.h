// How long the streamed game has been running, for the panel's play time.
#pragma once

#include <windows.h>

#include <algorithm>
#include <cstdint>

namespace redux {

/** @return seconds since the process started, by the PC's clock; -1 when it can't be read */
inline double processAge(uint32_t pid) {
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return -1;
    FILETIME start{}, exit{}, kernel{}, user{}, now{};
    const bool ok = GetProcessTimes(p, &start, &exit, &kernel, &user) != 0;
    CloseHandle(p);
    if (!ok) return -1;
    GetSystemTimeAsFileTime(&now);
    const auto q = [](FILETIME f) { return static_cast<int64_t>((static_cast<uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime); };
    return std::max(0.0, static_cast<double>(q(now) - q(start)) / 1e7);
}

/** @return seconds the PC has been awake: stands still while it sleeps, and never jumps with the clock */
inline double awakeSec() {
    ULONGLONG t = 0;
    QueryUnbiasedInterruptTime(&t);
    return static_cast<double>(t) / 1e7;
}

/** Reads the game's start once and counts on from there, so PC sleep and clock changes don't add play time. */
class GameClock {
public:
    /** @param pid the game's process, 0 = none  @param age processAge or a stand-in  @return seconds, -1 = no game */
    template <class Age>
    double update(uint32_t pid, double awakeNow, Age age) {
        if (pid != pid_) {
            pid_ = pid;
            if (pid != 0) start_ = awakeNow - std::max(0.0, age(pid));  // unreadable: from now on
        }
        return pid == 0 ? -1 : awakeNow - start_;
    }

private:
    uint32_t pid_ = 0;
    double start_ = 0;
};

}  // namespace redux
