// Voice alerts (redux). See power_alerts.h.
#include "power_alerts.h"

#include "../core/thresholds.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace frame_perf_overlay {

const char* alertFileName(AlertSound sound) {
    switch (sound) {
        case AlertSound::FrameBattery50: return "FrameBattery50.mp3";
        case AlertSound::FrameBattery20: return "FrameBattery20.mp3";
        case AlertSound::FrameBattery10: return "FrameBattery10.mp3";
        case AlertSound::FrameBattery5: return "FrameBattery5.mp3";
        case AlertSound::ControllerBattery20: return "ControllerBattery20.mp3";
        case AlertSound::ControllerBattery10: return "ControllerBattery10.mp3";
        case AlertSound::ControllerBattery5: return "ControllerBattery5.mp3";
        case AlertSound::ControllerBatteryMedium: return "ControllerBatteryMedium.mp3";
        case AlertSound::ControllerBatteryLow: return "ControllerBatteryLow.mp3";
        case AlertSound::ChargerConnected: return "ChargerConnected.mp3";
        case AlertSound::ChargerDisconnected: return "ChargerDisconnected.mp3";
        case AlertSound::ThermalLimit: return "ThermalLimit.mp3";
        case AlertSound::WeakCharger: return "InsufficientChargingPower.mp3";
        case AlertSound::ChargerUnstable: return "ChargerConnectionUnstable.mp3";
        case AlertSound::TimerDone: return "TimerDone.mp3";
    }
    return "";
}

AlertKind alertKind(AlertSound sound) {
    switch (sound) {
        case AlertSound::FrameBattery50:
        case AlertSound::FrameBattery20:
        case AlertSound::FrameBattery10:
        case AlertSound::FrameBattery5: return AlertKind::HeadsetBattery;
        case AlertSound::ControllerBattery20:
        case AlertSound::ControllerBattery10:
        case AlertSound::ControllerBattery5:
        case AlertSound::ControllerBatteryMedium:
        case AlertSound::ControllerBatteryLow: return AlertKind::ControllerBattery;
        case AlertSound::ChargerConnected:
        case AlertSound::ChargerDisconnected: return AlertKind::Charger;
        case AlertSound::TimerDone:  // no switch of its own, the timer is started by hand
        case AlertSound::ThermalLimit: return AlertKind::Thermal;
        case AlertSound::WeakCharger: return AlertKind::WeakCharger;
        case AlertSound::ChargerUnstable: return AlertKind::UnstableCharger;
    }
    return AlertKind::HeadsetBattery;
}

bool spokenOnLow(AlertSound sound) {
    return sound != AlertSound::FrameBattery50 && sound != AlertSound::ControllerBattery20 &&
           sound != AlertSound::ControllerBatteryMedium;
}

AlertSound controllerTestSound(bool nimh, bool lowOnly) {
    if (nimh) return lowOnly ? AlertSound::ControllerBatteryLow : AlertSound::ControllerBatteryMedium;
    return lowOnly ? AlertSound::ControllerBattery10 : AlertSound::ControllerBattery20;
}

// ---- Battery levels ----

LevelWatcher::LevelWatcher(std::vector<std::pair<double, AlertSound>> levels, double holdSec, double rearmPoints)
    : levels_(std::move(levels)), holdSec_(holdSec), rearm_(rearmPoints) {
    reset();
}

void LevelWatcher::reset() {
    have_ = false;
    armed_.assign(levels_.size(), false);
    belowSince_.assign(levels_.size(), -1.0);
}

void LevelWatcher::update(double pct, double now, std::vector<AlertSound>& out) {
    if (std::isnan(pct)) return;
    if (!have_) {
        // Levels already passed at the first reading are not spoken
        have_ = true;
        for (size_t k = 0; k < levels_.size(); ++k) armed_[k] = pct > levels_[k].first;
        lastAt_ = now;
        return;
    }
    if (now - lastAt_ > kReadingGapSec) belowSince_.assign(levels_.size(), -1.0);
    lastAt_ = now;
    int lowest = -1;
    for (size_t k = 0; k < levels_.size(); ++k) {
        const double level = levels_[k].first;
        if (pct >= level + rearm_) {
            armed_[k] = true;  // charged well above it: may be spoken again on the next way down
            belowSince_[k] = -1;
            continue;
        }
        if (pct > level) {
            belowSince_[k] = -1;  // back above it (wobble): the hold starts again next time
            continue;
        }
        if (!armed_[k]) continue;
        if (belowSince_[k] < 0) belowSince_[k] = now;
        if (now - belowSince_[k] >= holdSec_) {
            armed_[k] = false;
            belowSince_[k] = -1;
            lowest = static_cast<int>(k);  // later k = lower level
        }
    }
    if (lowest >= 0) {
        // Several at once (after standby): only the lowest; the higher ones are spent too
        for (int k = 0; k < lowest; ++k) armed_[static_cast<size_t>(k)] = false;
        out.push_back(levels_[static_cast<size_t>(lowest)].second);
    }
}

// ---- Decisions ----

namespace {
std::vector<std::pair<double, AlertSound>> controllerLevels() {
    return {{20, AlertSound::ControllerBattery20}, {10, AlertSound::ControllerBattery10},
            {5, AlertSound::ControllerBattery5}};
}
}  // namespace

int NimhLevel::update(double pct, double now) {
    if (std::isnan(pct)) return 0;
    const int target = nimhBars(pct);
    if (shown_ < 0) {
        shown_ = target;
        lastAt_ = now;
        return 0;
    }
    const bool gap = now - lastAt_ > kReadingGapSec;
    lastAt_ = now;
    int held = shown_;
    for (int bars = 3; bars >= 1; --bars) {
        double& since = belowSince_[bars];
        if (target > bars) since = -1;
        else if (since < 0 || gap) since = now;
        if (since >= 0 && now - since >= hold_ && bars < held) held = bars;
    }
    if (held < shown_) {
        shown_ = held;
        return shown_ <= 2 ? shown_ : 0;
    }
    const int up = nimhBars(pct - rearm_);
    if (up > shown_) shown_ = up;
    return 0;
}

PowerAlerts::PowerAlerts()
    : headset_({{50, AlertSound::FrameBattery50}, {20, AlertSound::FrameBattery20}, {10, AlertSound::FrameBattery10},
                {5, AlertSound::FrameBattery5}}),
      left_(controllerLevels(), 6.0, 5.0),
      right_(controllerLevels(), 6.0, 5.0),
      leftNimh_(6.0, 5.0),
      rightNimh_(6.0, 5.0) {}

std::vector<AlertSound> PowerAlerts::update(const PowerReading& r, double now) {
    std::vector<AlertSound> out;
    headset_.update(r.batteryPct, now, out);
    // Controllers: each on its own, so both running low gives one alert each. One that sleeps or is switched off
    // keeps its state (NaN changes nothing); fresh batteries read well above the margin and re-arm by themselves
    // Both sets follow the readings and only the chosen one is heard, so switching never speaks an old change
    std::vector<AlertSound> percent, nimh;
    left_.update(r.leftPct, now, percent);
    right_.update(r.rightPct, now, percent);
    for (const int dropped : {leftNimh_.update(r.leftPct, now), rightNimh_.update(r.rightPct, now)}) {
        if (dropped == 2) nimh.push_back(AlertSound::ControllerBatteryMedium);
        if (dropped == 1) nimh.push_back(AlertSound::ControllerBatteryLow);
    }
    const std::vector<AlertSound>& chosen = r.controllerNimh ? nimh : percent;
    out.insert(out.end(), chosen.begin(), chosen.end());
    trackCharger(r.chargerId);
    if (r.inputPowered == 0 || r.inputPowered == 1) {
        trackInput(r.inputPowered, now);
        updatePower(r.inputPowered, now, out);
    }
    if (r.throttled == 0 || r.throttled == 1) updateThermal(r.throttled, now, out);
    updateWeak(r, now, out);
    return out;
}

void PowerAlerts::trackInput(int powered, double now) {
    if (powered == 1) lastPowerSeen_ = now;
    if (lastRaw_ != -1 && powered != lastRaw_ && now >= wakeUntil_) {
        changes_.push_back(now);
        lastRawChange_ = now;
    }
    if (lastRaw_ == -1) lastRawChange_ = now;
    lastRaw_ = powered;
    while (!changes_.empty() && changes_.front() < now - kCycleWindowSec) changes_.pop_front();
    if (static_cast<int>(changes_.size()) >= kCycleChanges) cycling_ = true;
    if (cycling_ && now - lastRawChange_ >= kSteadySec) {
        cycling_ = false;  // steady again: the connected / disconnected alerts resume
        changes_.clear();
    }
}

void PowerAlerts::updatePower(int powered, double now, std::vector<AlertSound>& out) {
    if (powered != candidate_) {
        candidate_ = powered;
        candidateSince_ = now;
    }
    const double hold = candidate_ == 1 ? kPowerBackSec : kPowerLostSec;
    if (accepted_ == -1) {
        // First state (start, or after standby): learned silently, once it is steady
        if (now - candidateSince_ >= hold) accepted_ = announced_ = candidate_;
        return;
    }
    if (candidate_ != accepted_ && now - candidateSince_ >= hold) accepted_ = candidate_;
    // While it cycles, nothing is spoken here and the last spoken state is kept, so once it settles only a real
    // difference (it ended unplugged, or charging properly) is spoken
    if (cycling_) return;
    // Just woke: the input can blip; wait, then only a real change is spoken (announced_ is still the old state)
    if (now < wakeUntil_) return;
    if (wakePending_) {
        wakePending_ = false;
        if (accepted_ == 1 && now - lastPowerAlert_ >= kPowerQuietSec) {
            announced_ = 1;
            lastPowerAlert_ = now;
            out.push_back(AlertSound::ChargerConnected);
            return;
        }
    }
    if (accepted_ != announced_ && now - lastPowerAlert_ >= kPowerQuietSec) {
        announced_ = accepted_;
        lastPowerAlert_ = now;
        out.push_back(accepted_ == 1 ? AlertSound::ChargerConnected : AlertSound::ChargerDisconnected);
    }
}

void PowerAlerts::updateThermal(int throttled, double now, std::vector<AlertSound>& out) {
    // Nobody read it for a while (standby): what came before doesn't count towards the 15 s
    if (now - lastThermalAt_ > kReadingGapSec) throttledSince_ = -1;
    lastThermalAt_ = now;
    if (throttled == 1) {
        clearSince_ = -1;
        if (throttledSince_ < 0) throttledSince_ = now;
        if (thermalArmed_ && now - throttledSince_ >= kThermalHoldSec) {
            thermalArmed_ = false;
            out.push_back(AlertSound::ThermalLimit);
        }
        return;
    }
    throttledSince_ = -1;
    if (clearSince_ < 0) clearSince_ = now;
    if (now - clearSince_ >= kThermalClearSec) thermalArmed_ = true;
}

void PowerAlerts::updateWeak(const PowerReading& r, double now, std::vector<AlertSound>& out) {
    // Really unplugged (no power for a while): the next plug-in may warn again
    if (!cycling_ && now - lastPowerSeen_ >= kUnpluggedSec) lastWeak_ = -1e9;
    // A cycling charger: said at once, then once a minute while it keeps cutting out
    if (cycling_ && now - lastRawChange_ < 5.0 && now - lastUnstable_ >= kUnstableRepeatSec) {  // still cutting out
        lastUnstable_ = now;
        out.push_back(AlertSound::ChargerUnstable);
    }
    // The trend: only once the input has been steadily on for a while, so a fresh plug-in, a charger swap or a
    // fast charger still negotiating is not judged (a cycling one has its own alert), and the reading is usable
    const bool settled = lastRaw_ == 1 && now - lastRawChange_ >= kWeakSettleSec;
    if (!settled || std::isnan(r.chargeNowMah)) {
        charge_.clear();
        weakNow_ = false;
        return;
    }
    charge_.emplace_back(now, r.chargeNowMah);
    // Keep exactly one sample at or before the window's start
    while (charge_.size() >= 2 && charge_[1].first <= now - kWeakWindowSec) charge_.pop_front();
    if (charge_.front().first > now - kWeakWindowSec) return;  // not a full window yet
    const double change = r.chargeNowMah - charge_.front().second;
    if (change >= kWeakDropMah) lastWeak_ = -1e9;  // clearly gaining again: the next drop is news
    // Near full the charger lets the battery drift down on purpose (topping up), so no check there
    const bool nearFull = std::isnan(r.batteryPct) || r.batteryPct >= kWeakBelowPct;
    if (nearFull || change > -kWeakDropMah / 2.0) weakNow_ = false;
    else if (change <= -kWeakDropMah) weakNow_ = true;
    // Said at once, then every kWeakRepeatSec for as long as it keeps dropping
    if (now - lastWeak_ >= kWeakRepeatSec && !nearFull && change <= -kWeakDropMah) {
        lastWeak_ = now;
        out.push_back(AlertSound::WeakCharger);
    }
}

void PowerAlerts::trackCharger(const std::string& id) {
    // No identity (between connections, a plain charger, the Frame giving power): nothing to compare
    if (id.empty()) return;
    if (!chargerId_.empty() && id != chargerId_) {
        // A different charger: what the last one did doesn't count against it
        changes_.clear();
        cycling_ = false;
        lastUnstable_ = -1e9;
        lastWeak_ = -1e9;
        weakNow_ = false;
        charge_.clear();
    }
    chargerId_ = id;
}

void PowerAlerts::resetPower() {
    candidate_ = -1;
    accepted_ = -1;
    announced_ = -1;
    charge_.clear();
    weakNow_ = false;
    lastRaw_ = -1;
    changes_.clear();
    cycling_ = false;
}

// ---- sysfs ----

namespace {

int openRead(const std::string& path) { return ::open(path.c_str(), O_RDONLY | O_CLOEXEC); }

std::string readSmall(const std::string& path) {
    const int fd = openRead(path);
    if (fd < 0) return "";
    char buf[64];
    const ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
    ::close(fd);
    if (n <= 0) return "";
    std::string s(buf, static_cast<size_t>(n));
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

bool readLongFd(int fd, long long& v) {
    if (fd < 0) return false;
    char buf[32];
    const ssize_t n = ::pread(fd, buf, sizeof(buf) - 1, 0);
    if (n <= 0) return false;
    buf[n] = '\0';
    char* end = nullptr;
    v = std::strtoll(buf, &end, 10);
    return end != buf;
}

std::vector<std::string> listDir(const std::string& dir) {
    std::vector<std::string> names;
    DIR* d = ::opendir(dir.c_str());
    if (d == nullptr) return names;
    while (dirent* e = ::readdir(d)) {
        if (e->d_name[0] != '.') names.emplace_back(e->d_name);
    }
    ::closedir(d);
    return names;
}

}  // namespace

PowerInputReader::PowerInputReader(const std::string& root) : root_(root) {
    const std::string dir = root + "/sys/class/power_supply/";
    for (const std::string& ps : listDir(dir)) {
        const std::string base = dir + ps;
        const std::string type = readSmall(base + "/type");
        // Same choices as Sensors: the battery by type, the charger by name, the USB-C port by name or type
        if (type == "Battery" && capacity_ < 0) {
            capacity_ = openRead(base + "/capacity");
            chargeNow_ = openRead(base + "/charge_now");
        } else if (ps.find("charger") != std::string::npos && chargerOnline_ < 0) {
            chargerOnline_ = openRead(base + "/online");
        } else if ((ps.rfind("tcpm-source-psy", 0) == 0 || type == "USB") && sourceOnline_ < 0) {
            sourceOnline_ = openRead(base + "/online");
        }
    }
    // The thermal limit: the same cooling devices as Sensors (the panel's "Thermal limit" pill)
    const std::string thermal = root + "/sys/class/thermal/";
    for (const std::string& dev : listDir(thermal)) {
        if (dev.rfind("cooling_device", 0) != 0) continue;
        const std::string type = readSmall(thermal + dev + "/type");
        const bool cpu = type.rfind("cpufreq-cpu", 0) == 0;
        const bool gpu = type.rfind("devfreq-", 0) == 0 && type.find("gpu") != std::string::npos;
        if (!cpu && !gpu) continue;
        const int fd = openRead(thermal + dev + "/cur_state");
        if (fd >= 0) cooling_.push_back(fd);
    }
}

PowerInputReader::~PowerInputReader() {
    for (int fd : {chargerOnline_, sourceOnline_, capacity_, chargeNow_}) {
        if (fd >= 0) ::close(fd);
    }
    for (int fd : cooling_) ::close(fd);
}

int PowerInputReader::inputPowered() const {
    // The charger's "online" is the input being valid (VBUS present): power is reaching the headset, whether or not
    // the battery takes any. The port's own "online" is only a fallback when there is no charger file.
    long long v = 0;
    if (readLongFd(chargerOnline_, v)) return v != 0 ? 1 : 0;
    if (readLongFd(sourceOnline_, v)) return v != 0 ? 1 : 0;
    return -1;
}

double PowerInputReader::kernelBatteryPct() const {
    long long v = 0;
    return readLongFd(capacity_, v) ? static_cast<double>(v) : kNoReading;
}

double PowerInputReader::chargeNowMah() const {
    long long v = 0;
    return readLongFd(chargeNow_, v) ? static_cast<double>(v) / 1000.0 : kNoReading;  // µAh -> mAh
}

int PowerInputReader::throttled() const {
    if (cooling_.empty()) return -1;
    bool any = false, read = false;
    for (int fd : cooling_) {
        long long v = 0;
        if (!readLongFd(fd, v)) continue;
        read = true;
        any = any || v > 0;
    }
    return read ? (any ? 1 : 0) : -1;
}

// ---- Playback ----

namespace {
double steadySeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}  // namespace

AlertPlayer::AlertPlayer(std::string soundsDir, double maxPlaySec)
    : dir_(std::move(soundsDir)), maxPlaySec_(maxPlaySec) {}

AlertPlayer::~AlertPlayer() {
    if (child_ <= 0) return;
    // Give it a moment to end by itself, but never wait for one that is stuck: quitting must not hang
    ::kill(child_, SIGTERM);
    for (int k = 0; k < 20; ++k) {
        if (::waitpid(child_, nullptr, WNOHANG) != 0) return;
        ::usleep(10000);
    }
    ::kill(child_, SIGKILL);
    ::waitpid(child_, nullptr, WNOHANG);
}

void AlertPlayer::play(AlertSound sound, int volumePct) {
    while (queue_.size() >= 3) queue_.pop_front();
    queue_.emplace_back(sound, volumePct);
    tick();
}

void AlertPlayer::tick() {
    stopped_.erase(std::remove_if(stopped_.begin(), stopped_.end(),
                                  [](pid_t pid) { return ::waitpid(pid, nullptr, WNOHANG) != 0; }),
                   stopped_.end());
    if (child_ > 0) {
        int status = 0;
        const pid_t r = ::waitpid(child_, &status, WNOHANG);
        if (r == 0) {
            if (steadySeconds() - childSince_ < maxPlaySec_) return;  // still playing
            std::fprintf(stderr, "[alerts] pw-play is stuck, stopping it\n");
            ::kill(child_, SIGKILL);
            stopped_.push_back(child_);
        }
        child_ = -1;
    }
    while (!queue_.empty()) {
        const AlertSound sound = queue_.front().first;
        const int volumePct = queue_.front().second;
        queue_.pop_front();
        const std::string file = dir_ + "/" + alertFileName(sound);
        if (::access(file.c_str(), R_OK) != 0) {
            std::fprintf(stderr, "[alerts] Missing %s\n", file.c_str());
            continue;
        }
        // pw-play goes to the default output (the headset speakers, or the earbuds when they are the default)
        char level[24];
        std::snprintf(level, sizeof(level), "--volume=%.2f", volumePct / 100.0);
        const char* argv[] = {"pw-play", level, file.c_str(), nullptr};
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
        pid_t pid = -1;
        const int err = posix_spawnp(&pid, "pw-play", &actions, nullptr, const_cast<char**>(argv), environ);
        posix_spawn_file_actions_destroy(&actions);
        if (err != 0) {
            std::fprintf(stderr, "[alerts] Can't start pw-play: %s\n", std::strerror(err));
            continue;
        }
        std::fprintf(stderr, "[alerts] Playing %s\n", alertFileName(sound));
        child_ = pid;
        childSince_ = steadySeconds();
        return;
    }
}

std::string PowerInputReader::chargerId() const {
    // Only while the Frame takes power: a partner it powers (a phone, a power bank the wrong way) isn't a charger
    if (readSmall(root_ + "/sys/class/typec/port0/power_role").find("[sink]") == std::string::npos) return "";
    const std::string id = root_ + "/sys/class/typec/port0-partner/identity/";
    const std::string header = readSmall(id + "id_header");
    if (header.empty() || header == "0x00000000") return "";
    return header + "/" + readSmall(id + "product");
}

}  // namespace frame_perf_overlay
