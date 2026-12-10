// Voice alerts (redux). See power_alerts.h.
#include "power_alerts.h"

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
        case AlertSound::Battery50: return "Battery50.mp3";
        case AlertSound::Battery20: return "Battery20.mp3";
        case AlertSound::Battery10: return "Battery10.mp3";
        case AlertSound::Battery5: return "Battery5.mp3";
        case AlertSound::ChargerConnected: return "ChargerConnected.mp3";
        case AlertSound::ChargerDisconnected: return "ChargerDisconnected.mp3";
    }
    return "";
}

// ---- Decisions ----

std::vector<AlertSound> PowerAlerts::update(const PowerReading& r, double now) {
    std::vector<AlertSound> out;
    if (!std::isnan(r.batteryPct)) updateBattery(r.batteryPct, now, out);
    if (r.inputPowered == 0 || r.inputPowered == 1) updatePower(r.inputPowered, now, out);
    return out;
}

void PowerAlerts::updateBattery(double pct, double now, std::vector<AlertSound>& out) {
    static constexpr AlertSound kSounds[] = {AlertSound::Battery50, AlertSound::Battery20, AlertSound::Battery10,
                                             AlertSound::Battery5};
    if (!haveBattery_) {
        // Levels already passed at start are not spoken
        haveBattery_ = true;
        for (size_t k = 0; k < kLevels.size(); ++k) armed_[k] = pct > kLevels[k];
        return;
    }
    int lowest = -1;
    for (size_t k = 0; k < kLevels.size(); ++k) {
        const double level = kLevels[k];
        if (pct >= level + kRearmPoints) {
            armed_[k] = true;  // charged well above it: may be spoken again on the next way down
            belowSince_[k] = -1;
            continue;
        }
        if (pct > level) {
            belowSince_[k] = -1;  // back above it (wobble): start the hold again next time
            continue;
        }
        if (!armed_[k]) continue;
        if (belowSince_[k] < 0) belowSince_[k] = now;
        if (now - belowSince_[k] >= kBatteryHoldSec) {
            armed_[k] = false;
            belowSince_[k] = -1;
            lowest = static_cast<int>(k);  // later k = lower level
        }
    }
    if (lowest >= 0) {
        // Several at once (after standby): only the lowest; the higher ones are spent too
        for (int k = 0; k < lowest; ++k) armed_[static_cast<size_t>(k)] = false;
        out.push_back(kSounds[lowest]);
    }
}

void PowerAlerts::updatePower(int powered, double now, std::vector<AlertSound>& out) {
    if (powered != candidate_) {
        candidate_ = powered;
        candidateSince_ = now;
    }
    const double hold = candidate_ == 1 ? kPowerBackSec : kPowerLostSec;
    if (accepted_ == -1) {
        // First state (start, or after standby): learned silently, but still only once it is steady
        if (now - candidateSince_ >= hold) accepted_ = announced_ = candidate_;
        return;
    }
    if (candidate_ != accepted_ && now - candidateSince_ >= hold) accepted_ = candidate_;
    if (accepted_ != announced_ && now - lastPowerAlert_ >= kPowerQuietSec) {
        announced_ = accepted_;
        lastPowerAlert_ = now;
        out.push_back(accepted_ == 1 ? AlertSound::ChargerConnected : AlertSound::ChargerDisconnected);
    }
}

void PowerAlerts::resetPower() {
    candidate_ = -1;
    accepted_ = -1;
    announced_ = -1;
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

}  // namespace

PowerInputReader::PowerInputReader(const std::string& root) {
    const std::string dir = root + "/sys/class/power_supply/";
    DIR* d = ::opendir(dir.c_str());
    if (d == nullptr) return;
    while (dirent* e = ::readdir(d)) {
        const std::string ps = e->d_name;
        if (ps.empty() || ps[0] == '.') continue;
        const std::string base = dir + ps;
        const std::string type = readSmall(base + "/type");
        // Same choices as Sensors: the battery by type, the charger by name, the USB-C port by name or type
        if (type == "Battery" && capacity_ < 0) {
            capacity_ = openRead(base + "/capacity");
        } else if (ps.find("charger") != std::string::npos && chargerOnline_ < 0) {
            chargerOnline_ = openRead(base + "/online");
        } else if ((ps.rfind("tcpm-source-psy", 0) == 0 || type == "USB") && sourceOnline_ < 0) {
            sourceOnline_ = openRead(base + "/online");
        }
    }
    ::closedir(d);
}

PowerInputReader::~PowerInputReader() {
    for (int fd : {chargerOnline_, sourceOnline_, capacity_}) {
        if (fd >= 0) ::close(fd);
    }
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
    return readLongFd(capacity_, v) ? static_cast<double>(v) : std::nan("");
}

// ---- Playback ----

AlertPlayer::AlertPlayer(std::string soundsDir) : dir_(std::move(soundsDir)) {}

AlertPlayer::~AlertPlayer() {
    if (child_ > 0) {
        ::kill(child_, SIGTERM);
        ::waitpid(child_, nullptr, 0);
    }
}

void AlertPlayer::play(AlertSound sound) {
    while (queue_.size() >= 3) queue_.pop_front();
    queue_.push_back(sound);
    tick();
}

void AlertPlayer::tick() {
    if (child_ > 0) {
        int status = 0;
        const pid_t r = ::waitpid(child_, &status, WNOHANG);
        if (r == 0) return;  // still playing
        child_ = -1;
    }
    while (!queue_.empty()) {
        const AlertSound sound = queue_.front();
        queue_.pop_front();
        const std::string file = dir_ + "/" + alertFileName(sound);
        if (::access(file.c_str(), R_OK) != 0) {
            std::fprintf(stderr, "[alerts] Missing %s\n", file.c_str());
            continue;
        }
        // pw-play goes to the default output (the headset speakers, or the earbuds when they are the default)
        const char* argv[] = {"pw-play", file.c_str(), nullptr};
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
        return;
    }
}

}  // namespace frame_perf_overlay
