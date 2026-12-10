// Voice alerts (redux): battery levels only on the way down, charger alerts only after steady changes.
#include "power_alerts.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

using frame_perf_overlay::AlertSound;
using frame_perf_overlay::PowerAlerts;
using frame_perf_overlay::PowerReading;

namespace {

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

PowerReading bat(double pct, int powered = -1) {
    PowerReading r;
    r.batteryPct = pct;
    r.inputPowered = powered;
    return r;
}

/** Feeds one reading every 2 s from t, holding each % for `hold` seconds; collects what is spoken. */
std::vector<AlertSound> run(PowerAlerts& a, double& t, const std::vector<double>& pcts, double hold = 10,
                            int powered = -1) {
    std::vector<AlertSound> all;
    for (double p : pcts) {
        for (double end = t + hold; t < end; t += 2) {
            for (AlertSound s : a.update(bat(p, powered), t)) all.push_back(s);
        }
    }
    return all;
}

void dischargeSpeaksEachLevelOnce() {
    PowerAlerts a;
    double t = 0;
    const auto said = run(a, t, {62, 55, 51, 50, 49, 48, 30, 21, 20, 19, 11, 10, 9, 6, 5, 4, 3});
    check(said.size() == 4, "four levels on the way down");
    check(said[0] == AlertSound::Battery50 && said[1] == AlertSound::Battery20 && said[2] == AlertSound::Battery10 &&
              said[3] == AlertSound::Battery5,
          "50, 20, 10, 5 in order");
}

void chargingNeverSpeaks() {
    // Plugged in at 10 %: climbing through 20 and 50 says nothing
    PowerAlerts a;
    double t = 0;
    const auto said = run(a, t, {10, 11, 15, 19, 20, 21, 30, 49, 50, 51, 60, 80}, 10, 1);
    check(said.empty(), "nothing while charging up");
}

void startBelowLevelIsSilent() {
    PowerAlerts a;
    double t = 0;
    check(run(a, t, {18, 17, 16}).empty(), "levels passed before start are not spoken");
    const auto said = run(a, t, {11, 10});
    check(said.size() == 1 && said[0] == AlertSound::Battery10, "the next level down is spoken");
}

void wobbleDoesNotRepeat() {
    PowerAlerts a;
    double t = 0;
    const auto said = run(a, t, {52, 50, 51, 50, 51, 52, 50, 49, 51, 50});
    check(said.size() == 1 && said[0] == AlertSound::Battery50, "50 once despite wobble");
}

void briefDipIsIgnored() {
    // One odd reading below the level (shorter than the hold) is not a crossing
    PowerAlerts a;
    double t = 0;
    run(a, t, {55});
    const auto said = run(a, t, {50, 55}, 4);
    check(said.empty(), "a 4 s dip is ignored");
}

void rechargeRearms() {
    PowerAlerts a;
    double t = 0;
    check(run(a, t, {22, 20}).size() == 1, "20 spoken");
    check(run(a, t, {21, 22}, 10, 1).empty(), "a small climb does not re-arm");
    check(run(a, t, {20}).empty(), "so 20 is not repeated");
    check(run(a, t, {25, 30}, 10, 1).empty(), "charging to 30 says nothing");
    const auto said = run(a, t, {24, 20});
    check(said.size() == 1 && said[0] == AlertSound::Battery20, "20 again after charging well above it");
}

void jumpSpeaksOnlyLowest() {
    PowerAlerts a;
    double t = 0;
    run(a, t, {60});
    const auto said = run(a, t, {8});
    check(said.size() == 1 && said[0] == AlertSound::Battery10, "60 -> 8 says only 10");
    check(run(a, t, {7, 6}).empty(), "nothing more until 5");
}

std::vector<AlertSound> power(PowerAlerts& a, double& t, int powered, double seconds) {
    std::vector<AlertSound> all;
    for (double end = t + seconds; t < end; t += 2) {
        PowerReading r;
        r.inputPowered = powered;
        for (AlertSound s : a.update(r, t)) all.push_back(s);
    }
    return all;
}

void chargerStartsSilent() {
    PowerAlerts a;
    double t = 0;
    check(power(a, t, 1, 30).empty(), "plugged at start: learned silently");
    check(a.acceptedPower() == 1, "learned as powered");
}

void shortDropIgnored() {
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);
    check(power(a, t, 0, 2).empty(), "a 2 s drop (PD renegotiation) says nothing");
    check(power(a, t, 1, 20).empty(), "and nothing when it comes back");
}

void lossAndReturnSpoken() {
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);
    const auto lost = power(a, t, 0, 14);
    check(lost.size() == 1 && lost[0] == AlertSound::ChargerDisconnected, "lost after 1 s");
    check(power(a, t, 0, 60).empty(), "said once");
    const auto back = power(a, t, 1, 8);
    check(back.size() == 1 && back[0] == AlertSound::ChargerConnected, "back after 1 s");
}

void flappingIsQuiet() {
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);
    std::vector<AlertSound> all;
    for (int i = 0; i < 6; ++i) {  // a bad cable: 6 s off, 6 s on, over and over (72 s)
        for (AlertSound s : power(a, t, 0, 6)) all.push_back(s);
        for (AlertSound s : power(a, t, 1, 6)) all.push_back(s);
    }
    check(all.size() <= 12, "at most one alert per change");
    for (AlertSound s : power(a, t, 1, 40)) all.push_back(s);
    check(all.back() == AlertSound::ChargerConnected || a.acceptedPower() == 1, "ends on the true state");
}

void resetLearnsAgain() {
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);
    a.resetPower();  // standby; unplugged meanwhile
    check(power(a, t, 0, 30).empty(), "after standby the new state is learned silently");
}

void unknownIgnored() {
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);
    check(power(a, t, -1, 40).empty(), "unreadable input changes nothing");
    check(a.acceptedPower() == 1, "still powered");
}

}  // namespace

int main() {
    dischargeSpeaksEachLevelOnce();
    chargingNeverSpeaks();
    startBelowLevelIsSilent();
    wobbleDoesNotRepeat();
    briefDipIsIgnored();
    rechargeRearms();
    jumpSpeaksOnlyLowest();
    chargerStartsSilent();
    shortDropIgnored();
    lossAndReturnSpoken();
    flappingIsQuiet();
    resetLearnsAgain();
    unknownIgnored();
    std::puts("power alerts: ok");
    return 0;
}
