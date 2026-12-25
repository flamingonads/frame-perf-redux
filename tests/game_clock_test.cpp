// How long a game has been running: the sleep log, and process ages from the real /proc.
#include "game_clock.h"

#include <unistd.h>

#include <cmath>
#include <cstdio>

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("FAIL line %d: %s\n", __LINE__, #x); \
            ++failures; \
        } \
    } while (0)

static bool near(double a, double b) { return std::fabs(a - b) < 0.01; }

int main() {
    SleepLog log;
    CHECK(near(log.awake(500, 1000), 500));  // never slept
    log.add(1000, 3600);                     // an hour's sleep, awake again at 1000
    CHECK(near(log.awake(100, 1200), 100));  // started 100 s after waking
    // Started 300 s before falling asleep, looked at 200 s after waking
    CHECK(near(log.awake(300 + 3600 + 200, 1200), 500));
    log.add(1500, 60);
    CHECK(near(log.awake(300 + 3600 + 500 + 60 + 40, 1540), 840));  // both sleeps
    CHECK(near(log.awake(100 + 60 + 40, 1540), 140));               // only the second one
    CHECK(near(log.awake(30, 1540), 30));                           // neither

    const double age = processAge("/proc", getpid());
    CHECK(age >= 0 && age < 60);
    CHECK(processAge("/proc", 0) < 0);
    CHECK(processAge("/proc", 1) < 0);  // another user's process
    CHECK(processAge("/nowhere", getpid()) < 0);
    std::printf(failures == 0 ? "ok\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
