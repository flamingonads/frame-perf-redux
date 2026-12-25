// Voice alerts (redux): battery levels only on the way down, charger alerts only after steady changes, thermal
// limit after a held limit, and "charger too weak" from the stored-charge trend.
#include "power_alerts.h"

#include <cmath>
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
    check(said[0] == AlertSound::FrameBattery50 && said[1] == AlertSound::FrameBattery20 &&
              said[2] == AlertSound::FrameBattery10 && said[3] == AlertSound::FrameBattery5,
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
    check(said.size() == 1 && said[0] == AlertSound::FrameBattery10, "the next level down is spoken");
}

void wobbleDoesNotRepeat() {
    PowerAlerts a;
    double t = 0;
    run(a, t, {55});
    const auto said = run(a, t, {52, 50, 51, 50, 51, 52, 50, 49, 51, 50});
    check(said.size() == 1 && said[0] == AlertSound::FrameBattery50, "50 once despite wobble");
}

void briefDipIsIgnored() {
    PowerAlerts a;
    double t = 0;
    run(a, t, {55});
    check(run(a, t, {50, 55}, 4).empty(), "a 4 s dip is ignored");
}

void rechargeRearms() {
    PowerAlerts a;
    double t = 0;
    check(run(a, t, {25, 22, 20}).size() == 1, "20 spoken");
    check(run(a, t, {21, 22}, 10, 1).empty(), "a small climb does not re-arm");
    check(run(a, t, {20}).empty(), "so 20 is not repeated");
    check(run(a, t, {25, 30}, 10, 1).empty(), "charging to 30 says nothing");
    const auto said = run(a, t, {24, 20});
    check(said.size() == 1 && said[0] == AlertSound::FrameBattery20, "20 again after charging well above it");
}

void jumpSpeaksOnlyLowest() {
    PowerAlerts a;
    double t = 0;
    run(a, t, {60});
    const auto said = run(a, t, {8});
    check(said.size() == 1 && said[0] == AlertSound::FrameBattery10, "60 -> 8 says only 10");
    check(run(a, t, {7, 6}).empty(), "nothing more until 5");
}

void startJustAboveStillSpeaks() {
    // The app starting (after a headset restart) at 21 or 22 %: the 20 % warning is still to come
    for (double start : {21.0, 22.0}) {
        PowerAlerts a;
        double t = 0;
        const auto said = run(a, t, {start, 21, 20, 19, 10});
        check(said.size() == 2 && said[0] == AlertSound::FrameBattery20 && said[1] == AlertSound::FrameBattery10,
              "start just above 20 %: 20 is spoken, once");
    }
    PowerAlerts b;
    double t = 0;
    check(run(b, t, {20, 19}).empty(), "start at 20 %: already there, silent");
}

void lowKeepsOnlyTheLateWarnings() {
    using frame_perf_overlay::controllerTestSound;
    using frame_perf_overlay::spokenOnLow;
    check(!spokenOnLow(AlertSound::FrameBattery50) && spokenOnLow(AlertSound::FrameBattery20) &&
              spokenOnLow(AlertSound::FrameBattery10) && spokenOnLow(AlertSound::FrameBattery5),
          "headset on Low: 20, 10, 5");
    check(!spokenOnLow(AlertSound::ControllerBattery20) && spokenOnLow(AlertSound::ControllerBattery10) &&
              spokenOnLow(AlertSound::ControllerBattery5),
          "controllers on Low: 10, 5");
    check(!spokenOnLow(AlertSound::ControllerBatteryMedium) && spokenOnLow(AlertSound::ControllerBatteryLow),
          "NiMH on Low: red only");
    for (bool nimh : {false, true}) check(spokenOnLow(controllerTestSound(nimh, true)), "Test plays what Low speaks");
    check(controllerTestSound(false, false) == AlertSound::ControllerBattery20 &&
              controllerTestSound(true, false) == AlertSound::ControllerBatteryMedium,
          "Test on On as before");
}

void readingsAreFollowedWithEverySwitchOff() {
    using frame_perf_overlay::watchReadings;
    check(watchReadings(true, false) && watchReadings(true, true), "worn: always, the panel's icons need it");
    check(watchReadings(false, true) && !watchReadings(false, false), "standby: only for the charger alerts");
}

// ---- Controllers ----

std::vector<AlertSound> ctrl(PowerAlerts& a, double& t, double left, double right, double seconds) {
    std::vector<AlertSound> all;
    for (double end = t + seconds; t < end; t += 2) {
        PowerReading r;
        r.leftPct = left;
        r.rightPct = right;
        for (AlertSound s : a.update(r, t)) all.push_back(s);
    }
    return all;
}

void nimhSpeaksAtYellowAndRed() {
    PowerAlerts a;
    double t = 0;
    const auto run2 = [&](double pct) {
        std::vector<AlertSound> all;
        for (double end = t + 10; t < end; t += 2) {
            PowerReading r;
            r.leftPct = pct;
            r.controllerNimh = true;
            for (AlertSound s : a.update(r, t)) all.push_back(s);
        }
        return all;
    };
    run2(60);
    check(run2(40).empty(), "green says nothing");
    auto said = run2(37);
    check(said.size() == 1 && said[0] == AlertSound::ControllerBatteryMedium, "yellow");
    check(run2(20).empty(), "no % steps on NiMH");
    said = run2(17);
    check(said.size() == 1 && said[0] == AlertSound::ControllerBatteryLow, "red");
    check(run2(4).empty(), "nothing after red");
    check(a.leftNimhBars() == 1, "icon red too");
}

void nimhBoundaryMatchesIcon() {
    // A reading sitting on the yellow boundary (37 / 38 %, seen 19 Dec 2026): voice and icon change together
    PowerAlerts a;
    double t = 0;
    std::vector<AlertSound> said;
    const auto feed = [&](double pct, double secs) {
        for (double end = t + secs; t < end; t += 1) {
            PowerReading r;
            r.leftPct = pct;
            r.controllerNimh = true;
            for (AlertSound s : a.update(r, t)) said.push_back(s);
        }
    };
    feed(45, 5);
    check(a.leftNimhBars() == 3, "three green");
    for (int k = 0; k < 10; ++k) {
        feed(37, 2);
        feed(38, 2);
    }
    check(said.empty() && a.leftNimhBars() == 3, "short dips: still green, silent");
    feed(37.5, 7);
    check(said.size() == 1 && said[0] == AlertSound::ControllerBatteryMedium && a.leftNimhBars() == 2,
          "medium spoken exactly when it turns yellow");
    feed(38, 30);
    feed(37, 30);
    check(said.size() == 1 && a.leftNimhBars() == 2, "stays yellow on the boundary, said once");
    feed(44, 5);
    check(a.leftNimhBars() == 3, "clearly above: green again");
}

void nimhShortDipDoesNotSkipAStep() {
    // Just under the yellow boundary for a few seconds, then one second near empty: yellow, not red
    PowerAlerts a;
    double t = 0;
    std::vector<AlertSound> said;
    const auto feed = [&](double pct, double secs) {
        for (double end = t + secs; t < end; t += 1) {
            PowerReading r;
            r.leftPct = pct;
            r.controllerNimh = true;
            for (AlertSound s : a.update(r, t)) said.push_back(s);
        }
    };
    feed(45, 5);
    feed(37, 6);
    feed(10, 1);
    feed(37, 30);
    check(a.leftNimhBars() == 2, "one second near empty: two segments, not one");
    check(said.size() == 1 && said[0] == AlertSound::ControllerBatteryMedium, "medium only, once");
    feed(10, 7);
    check(a.leftNimhBars() == 1 && said.size() == 2 && said[1] == AlertSound::ControllerBatteryLow, "really low: low");
}

void standbyDoesNotCountAsHolding() {
    // One low reading, a minute without any (standby), the same reading: the 6 s start again
    PowerAlerts a;
    double t = 0;
    run(a, t, {25});
    check(a.update(bat(20), t).empty(), "first reading at 20");
    t += 60;
    check(a.update(bat(20), t).empty(), "right after standby: not yet");
    t += 2;
    check(run(a, t, {20}).size() == 1, "after 6 s: spoken");
}

void controllersEachSpeak() {
    PowerAlerts a;
    double t = 0;
    ctrl(a, t, 40, 40, 10);
    auto said = ctrl(a, t, 20, 40, 10);
    check(said.size() == 1 && said[0] == AlertSound::ControllerBattery20, "left at 20");
    said = ctrl(a, t, 20, 20, 10);
    check(said.size() == 1 && said[0] == AlertSound::ControllerBattery20, "right at 20 too");
    check(ctrl(a, t, 30, 30, 10).empty(), "fresh batteries say nothing");
    said = ctrl(a, t, 10, 30, 10);
    check(said.size() == 1 && said[0] == AlertSound::ControllerBattery10, "a jump to 10 says only 10");
}

void controllerSleepKeepsState() {
    PowerAlerts a;
    double t = 0;
    ctrl(a, t, 40, 40, 10);
    check(ctrl(a, t, 20, 40, 10).size() == 1, "left at 20");
    ctrl(a, t, std::nan(""), 40, 30);  // asleep
    check(ctrl(a, t, 21, 40, 10).empty() && ctrl(a, t, 20, 40, 10).empty(), "awake again at 20-21: not repeated");
    check(ctrl(a, t, 24, 40, 10).empty() && ctrl(a, t, 20, 40, 10).empty(), "a 4-point recovery under less load: not repeated");
}

void controllerStartJustAboveStillSpeaks() {
    PowerAlerts a;  // the app starting while a controller sits at 21 %: the 20 % warning is still to come
    double t = 0;
    check(ctrl(a, t, 21, 40, 10).empty(), "nothing at 21 %");
    const auto said = ctrl(a, t, 20, 40, 20);
    check(said.size() == 1 && said[0] == AlertSound::ControllerBattery20, "20 % spoken once");
    check(ctrl(a, t, 23, 40, 10).empty() && ctrl(a, t, 20, 40, 10).empty(), "a small recovery: not repeated");
}

// ---- Charger ----

std::vector<AlertSound> power(PowerAlerts& a, double& t, int powered, double seconds, double step = 1) {
    std::vector<AlertSound> all;
    for (double end = t + seconds; t < end; t += step) {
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

void lossAndReturnSpoken() {
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);
    const auto lost = power(a, t, 0, 3);
    check(lost.size() == 1 && lost[0] == AlertSound::ChargerDisconnected, "lost within 1-2 s");
    check(power(a, t, 0, 60).empty(), "said once");
    const auto back = power(a, t, 1, 3);
    check(back.size() == 1 && back[0] == AlertSound::ChargerConnected, "back within 1-2 s");
}

void wakeBlipIsQuiet() {
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);
    a.resumed(t);
    a.wake(t);
    // The input drops for 2 s and comes back as the headset wakes: no "disconnected", one "connected" after the hold
    auto said = power(a, t, 0, 2);
    auto more = power(a, t, 1, 30);
    said.insert(said.end(), more.begin(), more.end());
    check(said.size() == 1 && said[0] == AlertSound::ChargerConnected, "wake with power in: connected once");
    // Unplugged during wake for real: said once the hold ends
    a.resumed(t);
    a.wake(t);
    const auto off = power(a, t, 0, 20);
    check(off.size() == 1 && off[0] == AlertSound::ChargerDisconnected, "real change after wake: said once");
    // And the blips never add up to "unstable"
    PowerAlerts b;
    double u = 0;
    power(b, u, 1, 20);
    std::vector<AlertSound> all;
    for (int k = 0; k < 3; ++k) {
        b.resumed(u);
        b.wake(u);
        auto x = power(b, u, 0, 1);
        auto y = power(b, u, 1, 19);
        all.insert(all.end(), x.begin(), x.end());
        all.insert(all.end(), y.begin(), y.end());
    }
    check(all.size() == 3 && !b.cycling(), "repeated wakes: connected each time, never unstable");
    for (AlertSound s : all) check(s == AlertSound::ChargerConnected, "only connected");
    // Waking unplugged (and already said): silent
    PowerAlerts c;
    double v = 0;
    power(c, v, 1, 20);
    power(c, v, 0, 10);
    c.resumed(v);
    c.wake(v);
    check(power(c, v, 0, 20).empty(), "wake unplugged: silent");
}

void resumeDropIsQuiet() {
    // 19 Dec 2026: the input drops as the Frame sleeps; back from sleep it reads "no power" for a moment
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);
    a.resumed(t);
    auto said = power(a, t, 0, 3);
    check(said.empty(), "resume: no disconnected");
    a.wake(t);  // picked up a second later
    auto more = power(a, t, 1, 20);
    said.insert(said.end(), more.begin(), more.end());
    check(said.size() == 1 && said[0] == AlertSound::ChargerConnected, "then connected once, after the hold");
    // Resumed but left in standby with power in: nothing
    PowerAlerts b;
    double u = 0;
    power(b, u, 1, 20);
    b.resumed(u);
    auto x = power(b, u, 0, 2);
    auto y = power(b, u, 1, 30);
    check(x.empty() && y.empty(), "resume in standby: silent");
}

void wakeNoticedBeforeTheSleepStillAnnounces() {
    // The app can notice the wake and the end of the sleep in one pass, the wake first
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);
    a.wake(t);
    a.resumed(t);
    const auto said = power(a, t, 1, 30);
    check(said.size() == 1 && said[0] == AlertSound::ChargerConnected, "connected, once");
}

void shortStandbyIsQuiet() {
    // 19 Dec 2026, 22:55: 4 s of standby without sleep (taken off, put back on) said "connected"
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);
    a.wake(t);
    check(power(a, t, 1, 30).empty(), "wake without sleep: silent");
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

// ---- Thermal ----

std::vector<AlertSound> heat(PowerAlerts& a, double& t, int throttled, double seconds) {
    std::vector<AlertSound> all;
    for (double end = t + seconds; t < end; t += 1) {
        PowerReading r;
        r.throttled = throttled;
        for (AlertSound s : a.update(r, t)) all.push_back(s);
    }
    return all;
}

void thermalAfterHold() {
    PowerAlerts a;
    double t = 0;
    check(heat(a, t, 1, 10).empty(), "10 s of limit says nothing");
    check(heat(a, t, 0, 5).empty(), "it clears");
    auto said = heat(a, t, 1, 20);
    check(said.size() == 1 && said[0] == AlertSound::ThermalLimit, "15 s held: spoken");
    check(heat(a, t, 1, 120).empty(), "once while it holds");
    heat(a, t, 0, 30);
    check(heat(a, t, 1, 30).empty(), "not again after only 30 s clear");
    heat(a, t, 0, 70);
    said = heat(a, t, 1, 20);
    check(said.size() == 1, "again after a minute clear");
}

void thermalHoldStartsAgainAfterStandby() {
    PowerAlerts a;
    double t = 0;
    check(heat(a, t, 1, 5).empty(), "5 s of limit");
    t += 600;  // standby: nobody reads it
    check(heat(a, t, 1, 14).empty(), "back from standby: silent for the first 15 s");
    check(heat(a, t, 1, 5).size() == 1, "then spoken");
}

// ---- Charger too weak ----

/** Powered, at pct, charge changing by mahPerMin; one reading per second. */
std::vector<AlertSound> charging(PowerAlerts& a, double& t, double& mah, double mahPerMin, double seconds,
                                 double pct = 60, bool cycle = false) {
    std::vector<AlertSound> all;
    for (double end = t + seconds; t < end; t += 1) {
        PowerReading r;
        r.inputPowered = 1;
        r.batteryPct = pct;
        // A cycling charger: +-2.5 W around the draw every 4 s (about +-5 mAh/min swings) on top of the trend
        const double swing = cycle ? (static_cast<long>(t) / 4 % 2 == 0 ? 5.0 : -5.0) : 0.0;
        mah += (mahPerMin + swing) / 60.0;
        r.chargeNowMah = mah;
        for (AlertSound s : a.update(r, t)) all.push_back(s);
    }
    return all;
}

void cyclingChargerThatKeepsUpIsQuiet() {
    PowerAlerts a;
    double t = 0, mah = 1500;
    check(charging(a, t, mah, 0.0, 900, 60, true).empty(), "cycling but breaking even: quiet for 15 min");
    check(charging(a, t, mah, -4.0, 900, 60, true).empty(), "a slow 4 mAh/min drift: quiet");
}


void weakChargerSpokenOnce() {
    PowerAlerts a;
    double t = 0, mah = 1500;
    check(charging(a, t, mah, -8.0, 85).empty(), "nothing before 30 s settled + a full 60 s window");
    auto said = charging(a, t, mah, -8.0, 20);
    check(said.size() == 1 && said[0] == AlertSound::WeakCharger, "8 mAh/min down: spoken after 30 + 60 s");
    check(a.chargerShort(), "and shown as short (the tile turns yellow)");
    check(charging(a, t, mah, -8.0, 600).size() == 2, "then every 5 min while it keeps dropping");
    power(a, t, 0, 40);  // unplugged for real
    check(!a.chargerShort(), "unplugged: not short");
    power(a, t, 1, 2);
    said = charging(a, t, mah, -8.0, 110);
    check(said.size() == 1, "again on the next plug-in");
}

/** The small charger seen on 10 Dec: on for about 1 s, off for 3, over and over. */
std::vector<AlertSound> cycle(PowerAlerts& a, double& t, double seconds) {
    std::vector<AlertSound> all;
    for (double end = t + seconds; t < end; t += 1) {
        PowerReading r;
        r.inputPowered = static_cast<long>(t) % 4 == 0 ? 1 : 0;
        for (AlertSound s : a.update(r, t)) all.push_back(s);
    }
    return all;
}

int count(const std::vector<AlertSound>& v, AlertSound s) {
    int n = 0;
    for (AlertSound x : v) n += x == s ? 1 : 0;
    return n;
}

void cyclingChargerSpokenOnce() {
    PowerAlerts a;
    double t = 0;
    power(a, t, 0, 20);  // on battery, learned
    const auto said = cycle(a, t, 120);
    check(count(said, AlertSound::ChargerUnstable) == 2 && count(said, AlertSound::WeakCharger) == 0, "a cycling charger for 2 min: unstable twice");
    check(count(said, AlertSound::ChargerConnected) <= 1 && count(said, AlertSound::ChargerDisconnected) <= 1,
          "no connected / disconnected chatter while it cycles");
    check(a.cycling(), "seen as cycling");
    // Unplugged: steady off
    const auto after = power(a, t, 0, 20);
    check(count(after, AlertSound::ChargerUnstable) == 0, "nothing more once unplugged");
    check(!a.cycling(), "steady again after 10 s");
    // A good charger later: connected, and a cycling one after a real unplug warns again
    power(a, t, 0, 20);
    const auto good = power(a, t, 1, 20);
    check(count(good, AlertSound::ChargerConnected) == 1, "a good charger: connected");
    power(a, t, 0, 40);
    check(count(cycle(a, t, 60), AlertSound::ChargerUnstable) == 1, "a new plug-in of the bad charger warns again");
}

void cyclingFromChargingThenSettles() {
    PowerAlerts a;
    double t = 0;
    power(a, t, 1, 20);  // charging, learned
    const auto said = cycle(a, t, 60);
    check(count(said, AlertSound::ChargerUnstable) == 1, "unstable once");
    check(count(said, AlertSound::ChargerConnected) == 0, "no connected while it cycles");
    // It recovers and charges steadily: was last spoken as... whatever it was, nothing more if it ends powered
    const auto settled = power(a, t, 1, 30);
    check(count(settled, AlertSound::ChargerUnstable) == 0, "no repeat when it settles");
}

void weakThenCyclingSaysBoth() {
    PowerAlerts a;
    double t = 0, mah = 1500;
    auto said = charging(a, t, mah, -8.0, 100);
    check(count(said, AlertSound::WeakCharger) == 1, "weak first");
    said = cycle(a, t, 30);
    check(count(said, AlertSound::ChargerUnstable) == 1, "then it starts cutting out: unstable too");
    check(count(cycle(a, t, 60), AlertSound::ChargerUnstable) == 1, "unstable again a minute later");
    check(count(cycle(a, t, 300), AlertSound::ChargerUnstable) == 5, "and once a minute after that");
}

void swapToFastChargerIsQuiet() {
    // Seen live: a cycling charger, swapped for a fast one that dips 8 mAh while it negotiates, then gains
    PowerAlerts a;
    double t = 0, mah = 300;
    cycle(a, t, 30);
    power(a, t, 0, 3);
    auto said = charging(a, t, mah, -16.0, 30);
    for (auto s : charging(a, t, mah, 6.0, 300)) said.push_back(s);
    check(count(said, AlertSound::WeakCharger) == 0, "a fast charger settling after a swap: no insufficient");
}

std::vector<AlertSound> cycleAs(PowerAlerts& a, double& t, double seconds, const std::string& id) {
    std::vector<AlertSound> all;
    for (double end = t + seconds; t < end; t += 1) {
        PowerReading r;
        r.inputPowered = static_cast<long>(t) % 4 == 0 ? 1 : 0;
        if (r.inputPowered == 1) r.chargerId = id;
        for (AlertSound s : a.update(r, t)) all.push_back(s);
    }
    return all;
}

void newChargerStartsFresh() {
    PowerAlerts a;
    double t = 0;
    power(a, t, 0, 20);
    check(count(cycleAs(a, t, 30, "A"), AlertSound::ChargerUnstable) == 1, "charger A cutting out: unstable");
    power(a, t, 0, 3);  // swapped within seconds
    check(count(cycleAs(a, t, 15, "B"), AlertSound::ChargerUnstable) == 1, "charger B cutting out: unstable at once");
    power(a, t, 0, 3);
    check(count(cycleAs(a, t, 15, "B"), AlertSound::ChargerUnstable) == 0, "the same charger again: no early repeat");
}

void nearFullIsQuiet() {
    PowerAlerts a;
    double t = 0, mah = 2800;
    check(charging(a, t, mah, -7.0, 600, 97).empty(), "topping up near full drifts down on purpose: quiet");
}

}  // namespace

int main() {
    dischargeSpeaksEachLevelOnce();
    chargingNeverSpeaks();
    startBelowLevelIsSilent();
    startJustAboveStillSpeaks();
    lowKeepsOnlyTheLateWarnings();
    readingsAreFollowedWithEverySwitchOff();
    wobbleDoesNotRepeat();
    briefDipIsIgnored();
    rechargeRearms();
    jumpSpeaksOnlyLowest();
    controllersEachSpeak();
    nimhShortDipDoesNotSkipAStep();
    standbyDoesNotCountAsHolding();
    nimhSpeaksAtYellowAndRed();
    nimhBoundaryMatchesIcon();
    controllerSleepKeepsState();
    controllerStartJustAboveStillSpeaks();
    chargerStartsSilent();
    lossAndReturnSpoken();
    resetLearnsAgain();
    wakeBlipIsQuiet();
    resumeDropIsQuiet();
    shortStandbyIsQuiet();
    wakeNoticedBeforeTheSleepStillAnnounces();
    unknownIgnored();
    thermalAfterHold();
    thermalHoldStartsAgainAfterStandby();
    cyclingChargerThatKeepsUpIsQuiet();
    weakChargerSpokenOnce();
    nearFullIsQuiet();
    cyclingChargerSpokenOnce();
    cyclingFromChargingThenSettles();
    weakThenCyclingSaysBoth();
    swapToFastChargerIsQuiet();
    newChargerStartsFresh();
    std::puts("power alerts: ok");
    return 0;
}
