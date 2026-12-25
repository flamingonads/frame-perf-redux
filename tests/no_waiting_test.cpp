// Nothing outside the app may hold it up: a stuck audio system, a stuck sound player. And the search for a stream
// runs only when it's needed.
#include "extra_sources.h"
#include "power_alerts.h"
#include "stream_finder.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;
using frame_perf_overlay::AlertPlayer;
using frame_perf_overlay::AlertSound;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void sleepFor(double s) { std::this_thread::sleep_for(std::chrono::duration<double>(s)); }
bool waitUntil(const std::function<bool()>& done, double limit) {
    for (const double end = seconds() + limit; seconds() < end; sleepFor(0.01)) {
        if (done()) return true;
    }
    return done();
}

AudioDevices named(const std::string& name) {
    AudioDevices d;
    d.valid = true;
    d.outName = name;
    return d;
}

void quickAudioAnswerIsImmediate() {
    AudioDevicesReader reader([] { return named("Buds"); }, 2.0);
    const double t = seconds();
    check(reader.read().outName == "Buds" && reader.read().outName == "Buds", "answered in the same read");
    check(seconds() - t < 1.0, "without waiting out the limit");
}

void stuckAudioDoesNotHoldUpThePanel() {
    // Shared with the query's thread, which can outlive this function
    struct State {
        std::atomic<bool> stuck{false};
        std::atomic<int> started{0};
        std::atomic<int> finished{0};
    };
    const auto state = std::make_shared<State>();
    AudioDevicesReader reader(
        [state] {
            ++state->started;
            const bool was = state->stuck;
            while (state->stuck) sleepFor(0.01);
            ++state->finished;
            return was ? AudioDevices{} : named("Buds");  // a stuck pactl is stopped and gives nothing
        },
        0.2);
    check(reader.read().valid, "works at first");
    state->stuck = true;
    double t = seconds();
    check(reader.read().outName == "Buds", "stuck: the last answer stands for one interval");
    check(seconds() - t < 1.0, "a short wait at most");
    t = seconds();
    for (int k = 0; k < 50; ++k) check(!reader.read().valid, "still stuck: unknown, not an old name");
    check(seconds() - t < 1.0, "no wait at all while it is stuck");
    check(state->started == 2, "and no second query beside the stuck one");
    state->stuck = false;
    check(waitUntil([&] { return state->finished == 2; }, 5), "the stuck query ends");
    sleepFor(0.05);
    reader.read();
    check(waitUntil([&] { return reader.read().valid; }, 5), "back once the audio system answers");
}

/** A folder that is removed again. */
struct TempDir {
    fs::path path;
    TempDir() {
        std::string name = (fs::temp_directory_path() / "no-waiting-XXXXXX").string();
        path = ::mkdtemp(name.data());
    }
    ~TempDir() { fs::remove_all(path); }
};

void write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path) << text;
}

std::string readAll(const fs::path& path) {
    std::ifstream in(path);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

void stuckPlayerDoesNotSilenceLaterAlerts() {
    TempDir dir;
    // A pw-play that hangs on one clip, and doesn't listen to a polite stop
    write(dir.path / "bin/pw-play", "#!/bin/sh\necho \"$2\" >> '" + (dir.path / "log").string() +
                                        "'\ncase \"$2\" in *ThermalLimit*) trap '' TERM; while :; do sleep 0.1; done;; esac\n");
    ::chmod((dir.path / "bin/pw-play").c_str(), 0755);
    const std::string oldPath = std::getenv("PATH");
    ::setenv("PATH", ((dir.path / "bin").string() + ":" + oldPath).c_str(), 1);
    for (const char* clip : {"ThermalLimit.mp3", "FrameBattery10.mp3"}) write(dir.path / "sounds" / clip, "x");
    {
        AlertPlayer player((dir.path / "sounds").string(), 0.5);
        player.play(AlertSound::ThermalLimit);
        player.play(AlertSound::FrameBattery10);
        const auto played = [&] {
            player.tick();
            return readAll(dir.path / "log").find("FrameBattery10") != std::string::npos;
        };
        check(!waitUntil(played, 0.25), "one at a time while the first may still be playing");
        check(waitUntil(played, 5), "the stuck player is stopped and the next alert plays");
    }
    {
        auto player = std::make_unique<AlertPlayer>((dir.path / "sounds").string());
        player->play(AlertSound::ThermalLimit);
        sleepFor(0.2);
        const double t = seconds();
        player.reset();
        check(seconds() - t < 2.0, "quitting doesn't wait for a stuck player");
    }
    ::setenv("PATH", oldPath.c_str(), 1);
}

void streamSearchOnlyWhenNeeded() {
    TempDir proc;
    write(proc.path / "100/comm", "bash\n");
    write(proc.path / "200/comm", "vrlinkquery\n");
    StreamFinder finder(proc.path.string());
    double t = 1000;
    for (int k = 0; k < 100; ++k, t += 0.5) check(finder.update(false, t) == 0.0, "not needed");
    check(finder.searches() == 0, "not needed: no search at all");
    for (int k = 0; k < 40; ++k, t += 0.5) check(finder.update(true, t) == 0.0, "no stream");
    check(finder.searches() == 2, "20 s: two searches");
    write(proc.path / "300/comm", "vrlinkrunthread\n");
    double since = 0;
    for (int k = 0; k < 20 && since == 0; ++k, t += 0.5) since = finder.update(true, t);
    check(since > 0, "found within 10 s");
    const int before = finder.searches();
    for (int k = 0; k < 200; ++k, t += 0.5) check(finder.update(true, t) == since, "keeps its start");
    check(finder.searches() == before, "found: no more searches");
    fs::remove_all(proc.path / "300");
    for (int k = 0; k < 5; ++k, t += 0.5) since = finder.update(true, t);
    check(since == 0.0, "the stream ended: noticed within 2 s");
    check(finder.searches() == before + 1, "and looked for once more");
}

}  // namespace

int main() {
    quickAudioAnswerIsImmediate();
    stuckAudioDoesNotHoldUpThePanel();
    stuckPlayerDoesNotSilenceLaterAlerts();
    streamSearchOnlyWhenNeeded();
    if (failures == 0) std::printf("no-waiting-test: all passed\n");
    return failures == 0 ? 0 : 1;
}
