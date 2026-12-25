// How long a game has really been running (redux): since its process started, minus the time the headset slept
// (a game on the headset stands still while the system sleeps).
#pragma once

#include <string>
#include <vector>

/** @return seconds since the process started, system sleep included; -1 when unreadable or another user's */
double processAge(const std::string& procRoot, int pid);

/** The system's sleeps since the panel started. Times are on the monotonic clock, which stops during sleep. */
class SleepLog {
public:
    /** @param now when the wake was noticed  @param seconds how long the system slept */
    void add(double now, double seconds) { sleeps_.push_back({now, seconds}); }

    /** @return how much of the last `age` seconds (sleep included) the system was awake */
    double awake(double age, double now) const {
        double slept = 0.0;
        for (auto s = sleeps_.rbegin(); s != sleeps_.rend(); ++s) {
            if (age <= now - s->at + slept) break;  // started after this wake: this sleep and older ones don't count
            slept += s->seconds;
        }
        return age > slept ? age - slept : 0.0;
    }

private:
    struct Sleep {
        double at, seconds;
    };
    std::vector<Sleep> sleeps_;
};
