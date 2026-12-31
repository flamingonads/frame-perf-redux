#include "mic_control.h"
#include "outputs.h"

#include "extra_sources.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/eventfd.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

extern char** environ;

namespace {
double seconds() {
    timespec t {};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/** Starts pactl itself, with no shell in between (a shell cost more than the question). @return -1 when it fails */
pid_t startPactl(const std::string& args, int& fd) {
    static const std::vector<std::string> env = [] {
        std::vector<std::string> e {"LC_ALL=C"};  // the answers are read, so never translated
        for (char** v = environ; *v != nullptr; ++v)
            if (std::strncmp(*v, "LC_ALL=", 7) != 0) e.emplace_back(*v);
        return e;
    }();
    std::vector<std::string> words {"pactl"};
    std::istringstream split(args);
    for (std::string w; split >> w;) words.push_back(w);
    std::vector<char*> argv, envp;
    for (const std::string& w : words) argv.push_back(const_cast<char*>(w.c_str()));
    for (const std::string& v : env) envp.push_back(const_cast<char*>(v.c_str()));
    argv.push_back(nullptr);
    envp.push_back(nullptr);
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0) return -1;
    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_adddup2(&files, ends[1], 1);
    posix_spawn_file_actions_addopen(&files, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = -1;
    const int failed = posix_spawnp(&pid, argv[0], &files, nullptr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&files);
    ::close(ends[1]);
    if (failed != 0) {
        ::close(ends[0]);
        return -1;
    }
    fd = ends[0];
    return pid;
}

/** One question to the sound server; given up after 3 seconds */
std::string pactl(const std::string& args) {
    std::string out;
    int fd = -1;
    const pid_t pid = startPactl(args, fd);
    if (pid < 0) return out;
    const double until = seconds() + 3;
    char buffer[512];
    for (;;) {
        pollfd p {fd, POLLIN, 0};
        const int ready = ::poll(&p, 1, std::max(0, static_cast<int>((until - seconds()) * 1000)));
        if (ready < 0 && errno == EINTR) continue;
        const ssize_t got = ready > 0 ? ::read(fd, buffer, sizeof(buffer)) : -1;
        if (got > 0) out.append(buffer, static_cast<size_t>(got));
        else {
            if (got < 0) ::kill(pid, SIGKILL);
            break;
        }
    }
    ::close(fd);
    ::waitpid(pid, nullptr, 0);
    return out;
}

/** `pactl subscribe`: it says when something changed, so nothing has to be asked until then */
struct Watcher {
    pid_t pid = -1;
    int fd = -1;
    std::string held;

    bool alive() const { return pid > 0; }
    void start() { pid = startPactl("subscribe", fd); }
    void stop() {
        if (pid <= 0) return;
        ::kill(pid, SIGTERM);
        ::waitpid(pid, nullptr, 0);
        ::close(fd);
        pid = -1;
        fd = -1;
        held.clear();
    }
    /** To be called when there is something to read. @return whether the cards may show something else now */
    bool changed() {
        char buffer[1024];
        const ssize_t got = ::read(fd, buffer, sizeof(buffer));
        if (got <= 0) {
            stop();  // the sound server restarted: started again in a moment
            return true;
        }
        held.append(buffer, static_cast<size_t>(got));
        bool yes = false;
        for (size_t end; (end = held.find('\n')) != std::string::npos; held.erase(0, end + 1))
            yes = audioEvent(held.substr(0, end)) || yes;
        return yes;
    }
};

int percent(const std::string& text) {
    const size_t at = text.find('%');
    if (at == std::string::npos) return 0;
    size_t from = at;
    while (from > 0 && text[from - 1] >= '0' && text[from - 1] <= '9') --from;
    return std::atoi(text.substr(from, at - from).c_str());
}

struct Stream {
    std::string id;
    bool muted = false;
    int volume = 100;
    bool paused = false;
};

// The recording streams with a property: Android games all record through one named after the Android layer, and the
// streaming client's feed to the PC is named vrlink
std::vector<Stream> streams(const char* property) {
    std::vector<Stream> found;
    std::istringstream in(pactl("list source-outputs"));
    std::string line;
    Stream s;
    while (std::getline(in, line)) {
        if (line.rfind("Source Output #", 0) == 0) s = {line.substr(15), false, 100, false};
        else if (line.find("\tCorked: ") == 0) s.paused = line.find("yes") != std::string::npos;
        else if (line.find("\tMute: ") == 0) s.muted = line.find("yes") != std::string::npos;
        else if (line.find("\tVolume: ") == 0) s.volume = percent(line);
        else if (line.find(property) != std::string::npos) found.push_back(s);
    }
    return found;
}

std::vector<Stream> gameStreams() { return streams("application.name = \"Waydroid\""); }
std::vector<Stream> feedStreams() { return streams("node.name = \"vrlink\""); }

// The outputs by the names pactl knows them by
std::vector<std::string> sinks() { return outputsIn(pactl("list short sinks")); }

std::string defaultSink() {
    std::string name = pactl("get-default-sink");
    while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.pop_back();
    return name;
}

// As the Wi-Fi/Audio card names them
std::string describe(const std::string& list, const std::string& sink) {
    std::istringstream in(pactl("list " + list));
    std::string line;
    bool here = false;
    while (std::getline(in, line)) {
        if (line.find("\tName: ") == 0) here = line.substr(7) == sink;
        else if (here && line.find("\tDescription: ") == 0) return shortDeviceName(line.substr(14));
    }
    return shortDeviceName(sink);
}

std::string sinkName(const std::string& sink) {
    if (sink.find("platform-sound") != std::string::npos) return "Frame speaker";  // the headset's own speakers
    return describe("sinks", sink);
}

std::string sourceName() {
    std::string name = pactl("get-default-source");
    while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.pop_back();
    if (name.empty()) return name;
    if (name.find("platform-sound") != std::string::npos) return "Frame mic";
    return describe("sources", name);
}

void readOut(MicState& m) {
    const std::string sink = defaultSink();
    const std::string mute = pactl("get-sink-mute @DEFAULT_SINK@");
    m.outKnown = !sink.empty() && !mute.empty();
    if (!m.outKnown) return;
    m.outMuted = mute.find("yes") != std::string::npos;
    m.outVolume = percent(pactl("get-sink-volume @DEFAULT_SINK@"));
    const std::vector<std::string> all = sinks();
    m.outCount = nextOutput(all, sink).empty() ? 1 : std::max(2, static_cast<int>(all.size()));
    m.outName = sinkName(sink);
}

MicState read() {
    MicState m;
    const std::string mute = pactl("get-source-mute @DEFAULT_SOURCE@");
    m.known = !mute.empty();
    m.allMuted = mute.find("yes") != std::string::npos;
    m.allVolume = percent(pactl("get-source-volume @DEFAULT_SOURCE@"));
    const std::vector<Stream> game = gameStreams();
    m.game = !game.empty();
    if (m.game) {
        m.gameMuted = game.back().muted;
        m.gameVolume = game.back().volume;
        m.gameHears = !game.back().paused;
        m.gameGets = game.back().muted ? 0 : std::pow(game.back().volume / 100.0, 3);  // the sound server's own curve
    }
    const std::vector<Stream> feed = feedStreams();
    m.feed = !feed.empty();
    if (m.feed) {
        m.feedMuted = feed.back().muted;
        m.feedVolume = feed.back().volume;
    }
    if (m.known) m.inName = sourceName();
    readOut(m);
    return m;
}

void apply(const MicCommand& c) {
    const std::string value = c.mute ? std::string(c.value != 0 ? "1" : "0") : std::to_string(c.value) + "%";
    const std::string what = c.mute ? "mute " : "volume ";
    if (c.out) {
        if (!c.next) {
            pactl("set-sink-" + what + "@DEFAULT_SINK@ " + value);
            return;
        }
        const std::string next = nextOutput(sinks(), defaultSink());
        if (!next.empty()) pactl("set-default-sink " + next);
        return;
    }
    if (!c.game) {
        pactl("set-source-" + what + "@DEFAULT_SOURCE@ " + value);
    } else {
        for (const Stream& s : c.feed ? feedStreams() : gameStreams()) pactl("set-source-output-" + what + s.id + " " + value);
    }
}
}  // namespace

MicControl::MicControl() : wake_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {}

MicControl::~MicControl() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }
    wake();
    if (thread_.joinable()) thread_.join();
    if (wake_ >= 0) ::close(wake_);
}

void MicControl::wake() {
    const uint64_t one = 1;
    if (::write(wake_, &one, sizeof(one)) < 0) return;  // only fails when a wake is waiting already
}

void MicControl::want(bool wanted) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (wanted == wanted_) return;
    wanted_ = wanted;
    if (wanted && !thread_.joinable()) thread_ = std::thread([this] { run(); });
    wake();
}

void MicControl::send(const MicCommand& c) {
    std::lock_guard<std::mutex> lock(mutex_);
    // Shown at once. A slider sends many levels: only the newest waits
    if (c.next) {
        // The new device's name and level come with the next reading
    } else if (c.mute) {
        (c.out ? state_.outMuted : c.feed ? state_.feedMuted : c.game ? state_.gameMuted : state_.allMuted) = c.value != 0;
    } else {
        (c.out ? state_.outVolume : c.feed ? state_.feedVolume : c.game ? state_.gameVolume : state_.allVolume) = c.value;
    }
    const auto level = [](const MicCommand& m) { return !m.mute && !m.next; };
    if (!queue_.empty() && level(c) && level(queue_.back()) && queue_.back().game == c.game && queue_.back().feed == c.feed && queue_.back().out == c.out)
        queue_.back() = c;
    else queue_.push_back(c);
    wake();
}

MicState MicControl::state() {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

void MicControl::run() {
    constexpr double kGap = 0.25;    // the closest two readings come, so a dragged slider is not followed by a queue
    constexpr double kSettle = 0.08;  // one change often raises several events
    constexpr double kLook = 15;     // a reading now and then anyway, in case an event was missed
    constexpr double kBlind = 0.7;   // with nothing watching: as often as before there was a watcher
    Watcher watcher;
    double readAt = 0, lastRead = -1e9, startedAt = -1e9;
    std::unique_lock<std::mutex> lock(mutex_);
    while (!quit_) {
        if (!queue_.empty()) {
            const MicCommand c = queue_.front();
            queue_.pop_front();
            lock.unlock();
            apply(c);
            readAt = seconds();
            lock.lock();
            continue;
        }
        const bool wanted = wanted_;
        lock.unlock();
        double wait = -1;
        if (!wanted) {
            watcher.stop();
            startedAt = -1e9;
            readAt = 0;  // at once when someone looks again
        } else {
            if (!watcher.alive() && seconds() - startedAt >= 2) {
                watcher.start();
                startedAt = seconds();
                // Twice: once at once, and once when the watcher is surely listening
                readAt = 0;
                lastRead = -1e9;
            }
            const double regular = lastRead + (!watcher.alive() ? kBlind : lastRead < startedAt + 1 ? 1 : kLook);
            const double due = std::max(lastRead + kGap, std::min(readAt, regular));
            const double now = seconds();
            if (now >= due) {
                const MicState m = read();
                readAt = 1e18;
                lastRead = now;
                lock.lock();
                if (queue_.empty()) state_ = m;  // a reading older than a waiting change says nothing
                continue;
            }
            wait = due - now;
        }
        pollfd fds[2] = {{wake_, POLLIN, 0}, {watcher.fd, POLLIN, 0}};
        ::poll(fds, watcher.alive() ? 2 : 1, wait < 0 ? -1 : static_cast<int>(wait * 1000) + 1);
        uint64_t drained;
        if (fds[0].revents != 0 && ::read(wake_, &drained, sizeof(drained)) < 0) drained = 0;
        if (watcher.alive() && fds[1].revents != 0 && watcher.changed()) readAt = std::min(readAt, seconds() + kSettle);
        lock.lock();
    }
    lock.unlock();
    watcher.stop();
}
