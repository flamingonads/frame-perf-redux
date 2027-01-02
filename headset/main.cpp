// Frame Perf Overlay: shows the Steam Frame's state (frame times, temperatures, power and so on) on a small panel.
// It only reads. No writing to sysfs, no sudo, no camera access.
#include <cairo.h>
#include "touch_card.h"
#include "autostart.h"
#include "config.h"
#include "draw.h"
#include "fake_noise.h"
#include "dump_metrics.h"
#include "grid_renderer.h"
#include "hide_rules.h"
#include "i18n.h"
#include "json.h"
#include "layout.h"
#include "layout_authority.h"
#include "metric_store.h"
#include "paths.h"
#include "profile_store.h"
#include "scheduler.h"
#include "sensor_bridge.h"
#include "pc_link.h"
#include "power_alerts.h"
#include "sensors.h"
#include "settings_panel.h"
#include "theme.h"
#include "update_check.h"  // vendor/frame-updater/cpp
#include "vr_overlay.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/eventfd.h>
#include <sys/file.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <thread>
#include <vector>

// The version comes from project(VERSION) in CMakeLists.txt
#ifndef FRAME_PERF_OVERLAY_VERSION
#define FRAME_PERF_OVERLAY_VERSION "unknown"
#endif

namespace {

volatile std::sig_atomic_t gStopRequested = 0;
volatile std::sig_atomic_t gToggleRequested = 0;  ///< SIGUSR1 (sent by a second launch): show / hide the panel
volatile std::sig_atomic_t gDumpRequested = 0;    ///< SIGUSR2 (sent by --debug-dump): write the debug dump
int gWakeFd = -1;  ///< eventfd the signal handlers poke, so poll() in the main loop returns at once

/** Exit code when the user quits from the dashboard (systemd's RestartPreventExitStatus=). */
constexpr int kExitCodeUserQuit = 3;

constexpr int kThumbnailSize = 256;              ///< dashboard thumbnail side (px)
constexpr double kGrabPollSec = 1.0 / 60.0;      ///< while the laser drags the pinned panel
constexpr double kSettingsPollSec = 0.05;        ///< input deadline while the pointer is active on the dashboard tab
constexpr double kSettingsIdlePollSec = 0.1;     ///< input deadline while the tab is visible but idle
constexpr double kSettingsActiveHoldSec = 3.0;   ///< the pointer counts as active this long after its last event
constexpr double kMetricsTickSec = 0.5;          ///< metrics deadline: events, config, demand, due sources (2 Hz)
constexpr double kAutostartRefreshSec = 3.0;     ///< re-read the autostart state this often while the tab is visible
constexpr double kPlacementCoalesceSec = 0.02;   ///< do a placement check this early if we're awake anyway

/** Command line. */
struct Options {
    enum class Mode {
        Overlay, Print, DumpPng, DumpSettingsPng, DumpFrameTimings, DebugDump, ContrastReport, Help, Version,
        DumpMetrics,
    };
    DumpMetricsOptions dumpMetrics;  // --dump-metrics
    Mode mode = Mode::Overlay;
    std::string configPath;
    std::string pngPath;
    std::string thumbnailPngPath;
    int thumbnailSize = 256;  ///< side of the --thumbnail-png image (px)
    int printCount = 5;
    double dumpSeconds = 4.0;
    double timingSeconds = 5.0;
    bool timingSecondsGiven = false;
    bool secondsGiven = false;
    bool fakeThrottle = false;
    std::string fakePower;  ///< --fake-power: "battery", "charging" or "weak" (in-game values)
    bool previewQuit = false;            ///< --dump-settings-png: draw the "press again to quit" state
    bool forceSettingsVisible = false;   ///< diagnostics: run as if the dashboard tab were visible
    std::string previewAutostart;        ///< --dump-settings-png: draw autostart in this state
    std::string previewUpdate;           ///< --dump-settings-png: draw the update check in this state
    std::string previewPage;             ///< --dump-settings-png: placement (default), layout, profiles, alerts or options
    int previewSelectColumn = -1;        ///< --dump-settings-png --preview-page layout: tap this card first
    int previewSelectIndex = -1;
    bool fakeFrames = false;
    bool fakeFlat = false;  ///< --fake-flat: with --fake-frames, a flat game instead of a VR one
    bool fakePc = false;  ///< --fake-pc: the redux PC column with made-up numbers
    bool fakePcIdle = false;  ///< --fake-pc-idle: the same with no game running on the PC
    bool fakeWarnings = false;
    double fakeFps = 0.0;
    std::string fakeHelperVersion;  ///< --fake-helper-version V (none: sends no version)
    double fakeGapFrom = -1, fakeGapTo = -1;  ///< --fake-latency-gap A B: no latency between these seconds
    double fakeHoldFrom = -1, fakeHoldTo = -1;  ///< --fake-pc-gap A B: no PC numbers between these seconds
    bool fakeNoHelper = false;  ///< --fake-no-helper: streaming with no PC helper
    std::string fakeWifi;  ///< non-empty: fake the wireless link (dBm, "home:dBm" or "none")
    std::string tools;       ///< --dump-png: also draw the tools, with the hidden tray "open" or "closed"
    std::string layoutPath;  ///< --dump-png: draw this layout (a JSON file: a layout object or a whole config)
    int benchCount = 20;     ///< --dump-png: renders to time at the end
    bool verbose = false;
};

void onSignal(int /*signal*/) {
    gStopRequested = 1;
    const uint64_t one = 1;
    if (gWakeFd >= 0) (void)!::write(gWakeFd, &one, sizeof(one));
}

void onToggleSignal(int /*signal*/) {
    gToggleRequested = 1;
    const uint64_t one = 1;
    if (gWakeFd >= 0) (void)!::write(gWakeFd, &one, sizeof(one));
}

void onDumpSignal(int /*signal*/) {
    gDumpRequested = 1;
    const uint64_t one = 1;
    if (gWakeFd >= 0) (void)!::write(gWakeFd, &one, sizeof(one));
}

/** SIGTERM / SIGINT stop cleanly, SIGUSR1 toggles the panel, SIGUSR2 writes the debug dump. */
void installSignalHandlers() {
    gWakeFd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    const auto install = [](int signal, void (*handler)(int)) {
        struct sigaction action {};
        action.sa_handler = handler;
        sigemptyset(&action.sa_mask);
        sigaction(signal, &action, nullptr);
    };
    install(SIGUSR1, onToggleSignal);
    install(SIGUSR2, onDumpSignal);
    install(SIGTERM, onSignal);
    install(SIGINT, onSignal);
}

/** @return monotonic seconds */
double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

/** @return CPU time used by this thread, seconds (for --verbose) */
double cpuSeconds() {
    struct timespec ts {};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) / 1e9;
}

/**
 * Sleeps in one poll() until the timeout or a signal.
 * @param seconds timeout; +infinity waits until something happens
 */
void waitForWake(double seconds) {
    if (gStopRequested || gToggleRequested || gDumpRequested) return;
    struct pollfd fds[1] = {{gWakeFd, POLLIN, 0}};
    int timeoutMs = -1;
    if (std::isfinite(seconds)) timeoutMs = static_cast<int>(std::ceil(std::max(0.0, seconds) * 1000.0));
    const int n = ::poll(fds, 1, timeoutMs);
    uint64_t value = 0;
    if (n > 0 && (fds[0].revents & POLLIN)) (void)!::read(gWakeFd, &value, sizeof(value));
}

/** Waits until the time is up or a stop is requested (for --print and --dump-png). */
void sleepInterruptible(double seconds) {
    const double end = nowSeconds() + seconds;
    while (!gStopRequested) {
        const double left = end - nowSeconds();
        if (left <= 0) break;
        waitForWake(left);
        gToggleRequested = 0;
        gDumpRequested = 0;
    }
}

/** @return local time as "YYYY-MM-DD HH:MM:SS" */
std::string localTimeText() {
    const std::time_t t = std::time(nullptr);
    std::tm tm {};
    localtime_r(&t, &tm);
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &tm);
    return buffer;
}

/** @return the value with the given decimals, "--" for NaN */
std::string fmt(double value, int decimals) {
    if (std::isnan(value)) return "--";
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
    return buffer;
}

void printUsage() {
    std::printf(
        "Usage: fp-redux [options]\n"
        "  (none)               run as a SteamVR overlay (waits for SteamVR if it isn't running)\n"
        "  --print [--count N]  without OpenVR, print the readings every second, N times (default 5), and exit\n"
        "  --dump-png PATH      without OpenVR, render the panel to a PNG and exit\n"
        "      --layout FILE    draw this layout instead of the config's (a layout object, or a whole config)\n"
        "      --bench N        then time N more renders and print the average and max (default 20)\n"
        "      --seconds S      collect readings for S seconds first (default 4) so the graphs have data\n"
        "      --fake-frames    fill in fake frame timings and controllers (to check the look)\n"
        "      --fake-flat      with --fake-frames: a flat game on the virtual screen\n"
        "      --fake-pc        fill in a fake PC and stream (the redux PC column)\n"
        "      --fake-pc-idle   the same with no game running on the PC\n"
        "      --fake-warnings  fake bad values (thermal limit, weak signal, low battery) to check warning colours\n"
        "      --fake-fps N     fake the app's fps around N, to see what a drop looks like\n"
        "      --fake-helper-version V  with --fake-pc: the helper's version (none: an old helper that sends none)\n"
        "      --fake-no-helper  streaming with no PC helper: the notice in place of the PC card\n"
        "      --fake-latency-gap A B  with --fake-pc: no latency between second A and second B\n"
        "      --fake-pc-gap A B  with --fake-pc: no numbers from the PC between second A and second B\n"
        "      --fake-wifi D    fake the dongle link (D = signal in dBm, none = not connected, home:D = home Wi-Fi)\n"
        "      --tools S        also draw the tools, with the side panel open or closed\n"
        "      --fake-throttle  fake SteamVR throttling the app to half rate (36 fps at 72 Hz, 50%% reprojection)\n"
        "      --fake-power P   fake in-game power: battery (on battery), charging (USB-C PD charger) or weak (a charger giving less than the draw)\n"
        "  --dump-settings-png PATH  without OpenVR, render the dashboard tab to a PNG and exit\n"
        "      --thumbnail-png PATH  also write the dashboard thumbnail (same image as the launcher icon)\n"
        "      --thumbnail-size N    side of that thumbnail (default 256)\n"
        "      --preview-quit   draw the \"press again to quit\" state\n"
        "      --preview-autostart S  draw autostart in this state (enabled / disabled / notinstalled / busy / failed)\n"
        "      --preview-update S     draw the update check in this state (uptodate / checking / available / manual /\n"
        "                             confirm / installing / installed / checkfailed / installfailed; default uptodate)\n"
        "      --preview-page P       placement (default), layout, profiles, alerts or options\n"
        "      --preview-select C,I   with --preview-page layout: select the card at column C, index I (from 0)\n"
        "  --config PATH        config file (default ~/.config/frame-perf-overlay/config.json)\n"
        "  --verbose            while running as an overlay, log the values every few seconds\n"
        "  --force-settings-visible  diagnostics: run as if the dashboard tab were visible (to measure the cost)\n"
        "  --debug-dump         print the running instance's debug dump (sources, reference counts, read counters,\n"
        "                       every metric with its status) and exit\n"
        "  --dump-metrics [--count N]  without the overlay, read every enabled widget's sources once a second and\n"
        "                       print the metrics and read counters N times (default 5)\n"
        "      --widgets LIST   enabled widgets by number, e.g. 1,4,9 (default all)\n"
        "      --vr             also connect to SteamVR as a Background app (frame timing, controllers)\n"
        "  --contrast-report    print the WCAG contrast ratio of every text/background colour pair\n"
        "  --dump-frame-timings [S]  diagnostics: connect to SteamVR and print raw frame timings for S seconds\n"
        "                       (default 5). Read-only (Background app type), so it can run next to the overlay\n"
        "  --version            print the version and exit\n");
}

bool parseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool hasNext = i + 1 < argc;
        if (arg == "--print") {
            options.mode = Options::Mode::Print;
        } else if (arg == "--count" && hasNext) {
            options.printCount = std::max(1, std::atoi(argv[++i]));
        } else if (arg == "--dump-png" && hasNext) {
            options.mode = Options::Mode::DumpPng;
            options.pngPath = argv[++i];
        } else if (arg == "--dump-settings-png" && hasNext) {
            options.mode = Options::Mode::DumpSettingsPng;
            options.pngPath = argv[++i];
        } else if (arg == "--dump-frame-timings") {
            options.mode = Options::Mode::DumpFrameTimings;
            if (hasNext && argv[i + 1][0] != '-') {
                options.timingSeconds = std::fmax(0.5, std::atof(argv[++i]));
                options.timingSecondsGiven = true;
            }
        } else if (arg == "--debug-dump") {
            options.mode = Options::Mode::DebugDump;
        } else if (arg == "--dump-metrics") {
            options.mode = Options::Mode::DumpMetrics;
        } else if (arg == "--widgets" && hasNext) {
            if (!parseWidgetList(argv[++i], options.dumpMetrics.widgets)) {
                std::fprintf(stderr, "--widgets wants widget numbers, e.g. 1,4,9\n");
                return false;
            }
        } else if (arg == "--vr") {
            options.dumpMetrics.vr = true;
        } else if (arg == "--thumbnail-png" && hasNext) {
            options.thumbnailPngPath = argv[++i];
        } else if (arg == "--thumbnail-size" && hasNext) {
            options.thumbnailSize = std::max(16, std::min(1024, std::atoi(argv[++i])));
        } else if (arg == "--seconds" && hasNext) {
            options.dumpSeconds = std::fmax(0.0, std::atof(argv[++i]));
            options.secondsGiven = true;
        } else if (arg == "--fake-frames") {
            options.fakeFrames = true;
        } else if (arg == "--fake-no-helper") {
            options.fakeNoHelper = true;
        } else if (arg == "--fake-latency-gap" && i + 2 < argc) {
            options.fakeGapFrom = std::atof(argv[++i]);
            options.fakeGapTo = std::atof(argv[++i]);
        } else if (arg == "--fake-pc-gap" && i + 2 < argc) {
            options.fakeHoldFrom = std::atof(argv[++i]);
            options.fakeHoldTo = std::atof(argv[++i]);
        } else if (arg == "--fake-flat") {
            options.fakeFlat = true;
        } else if (arg == "--fake-pc-idle") {
            options.fakePc = options.fakePcIdle = true;
        } else if (arg == "--fake-pc") {
            options.fakePc = true;
        } else if (arg == "--fake-helper-version" && hasNext) {
            options.fakeHelperVersion = argv[++i];
        } else if (arg == "--fake-fps" && hasNext) {
            options.fakeFps = std::fmax(1.0, std::atof(argv[++i]));
        } else if (arg == "--preview-autostart" && hasNext) {
            options.previewAutostart = argv[++i];
        } else if (arg == "--preview-update" && hasNext) {
            options.previewUpdate = argv[++i];
        } else if (arg == "--preview-page" && hasNext) {
            options.previewPage = argv[++i];
        } else if (arg == "--preview-select" && hasNext) {
            if (std::sscanf(argv[++i], "%d,%d", &options.previewSelectColumn, &options.previewSelectIndex) != 2) {
                std::fprintf(stderr, "--preview-select wants COLUMN,INDEX (from 0)\n");
                return false;
            }
        } else if (arg == "--contrast-report") {
            options.mode = Options::Mode::ContrastReport;
        } else if (arg == "--force-settings-visible") {
            options.forceSettingsVisible = true;
        } else if (arg == "--preview-quit") {
            options.previewQuit = true;
        } else if (arg == "--fake-throttle") {
            options.fakeThrottle = true;
        } else if (arg == "--fake-power" && hasNext) {
            options.fakePower = argv[++i];
        } else if (arg == "--fake-wifi" && hasNext) {
            options.fakeWifi = argv[++i];
        } else if (arg == "--tools" && hasNext) {
            options.tools = argv[++i];
        } else if (arg == "--layout" && hasNext) {
            options.layoutPath = argv[++i];
        } else if (arg == "--bench" && hasNext) {
            options.benchCount = std::max(1, std::atoi(argv[++i]));
        } else if (arg == "--fake-warnings") {
            options.fakeWarnings = true;
        } else if (arg == "--config" && hasNext) {
            options.configPath = argv[++i];
        } else if (arg == "--verbose") {
            options.verbose = true;
        } else if (arg == "--version") {
            options.mode = Options::Mode::Version;
        } else if (arg == "--help" || arg == "-h") {
            options.mode = Options::Mode::Help;
        } else {
            std::fprintf(stderr, "Unknown argument: %s\n", arg.c_str());
            return false;
        }
    }
    if (options.configPath.empty()) options.configPath = defaultConfigPath();
    // Also accept --dump-frame-timings --seconds S
    if (options.mode == Options::Mode::DumpFrameTimings && options.secondsGiven && !options.timingSecondsGiven) {
        options.timingSeconds = std::fmax(0.5, options.dumpSeconds);
    }
    return true;
}

/** Loads the fonts named in the config (FontSet falls back to fontconfig's Noto Sans CJK JP). */
void loadFonts(FontSet& fonts, const Config& config) {
    fonts.load(config.fontPath, config.boldFontPath);
}

/** Prints one sample for --print. */
void printSample(const SensorSample& s) {
    std::printf("  CPU      usage %s%% (max core %s%%)  fastest cluster %s MHz\n", fmt(s.cpuUsagePct, 1).c_str(),
                fmt(s.cpuMaxCorePct, 1).c_str(), fmt(s.cpuFreqMHz, 0).c_str());
    // No GPU load here: it comes from SteamVR's frame timing, which --print doesn't read
    std::printf("  GPU      %s MHz (max %s MHz)\n", fmt(s.gpuFreqMHz, 0).c_str(), fmt(s.gpuMaxFreqMHz, 0).c_str());
    std::printf("  Temp     CPU %s °C  GPU %s °C  DDR %s °C  battery %s °C\n", fmt(s.cpuTempC, 1).c_str(),
                fmt(s.gpuTempC, 1).c_str(), fmt(s.ddrTempC, 1).c_str(), fmt(s.batteryTempC, 1).c_str());
    std::printf("           display %s °C  exhaust %s °C  heatsink %s °C   thermal limit CPU %s / GPU %s\n",
                fmt(s.displayTempC, 1).c_str(), fmt(s.exhaustTempC, 1).c_str(), fmt(s.heatsinkTempC, 1).c_str(),
                s.throttleCpu ? "yes" : "no", s.throttleGpu ? "yes" : "no");
    if (!s.wifi.interfaceUp) {
        std::printf("  Wireless no interface (neither the dongle AP nor a home Wi-Fi station)\n");
    } else if (!s.wifi.connected) {
        std::printf("  Wireless not connected (no peer on the dongle, not on home Wi-Fi)\n");
    } else {
        // The dongle's peer is the PC; home Wi-Fi's is the access point
        std::printf("  %s rx %s Mbps  tx %s Mbps  link tx %s / rx %s Mbps  signal %s dBm\n",
                    s.wifi.homeWifi ? "Wi-Fi   " : "Dongle  ", fmt(s.wifi.rxMbps, 2).c_str(),
                    fmt(s.wifi.txMbps, 2).c_str(), fmt(s.wifi.txLinkMbps, 1).c_str(),
                    fmt(s.wifi.rxLinkMbps, 1).c_str(), fmt(s.wifi.signalDbm, 0).c_str());
    }
    std::printf("  Power    vph %s W  rails %s W\n", fmt(s.powerMainW, 3).c_str(), fmt(s.powerRailsW, 3).c_str());
    std::printf("  Fan      %s rpm\n", fmt(s.fanRpm, 0).c_str());
    std::printf("  Battery  %s%%  %s V  %s mA  %s (charger %s)\n", fmt(s.batteryPct, 0).c_str(),
                fmt(s.batteryVoltageV, 3).c_str(), fmt(s.batteryCurrentMa, 0).c_str(), s.batteryStatus.c_str(),
                s.chargerOnline ? "online" : "offline");
    std::printf("  Memory   %s / %s GiB\n", fmt(s.memUsedGiB, 2).c_str(), fmt(s.memTotalGiB, 2).c_str());
}

/** Demand for the offline modes (--print, --dump-png): someone is "looking" at the terminal / PNG. */
frame_perf_overlay::DemandInputs offlineDemand() {
    frame_perf_overlay::DemandInputs demand;
    demand.hudShown = true;
    demand.hmdInUse = true;
    return demand;
}

/** --print: print the readings a few times without OpenVR. */
int runPrint(const Options& options) {
    Sensors sensors;
    sensors.discover();
    std::printf("== Sensors found ==\n%s\n", sensors.describe().c_str());
    frame_perf_overlay::MetricStore store;
    frame_perf_overlay::Scheduler scheduler;
    SensorBridge bridge(sensors, nullptr, store);
    bridge.registerSources(scheduler);
    scheduler.setEnabledWidgets(SensorBridge::allWidgets());
    scheduler.setDemand(offlineDemand());
    scheduler.runDue(nowSeconds());  // CPU usage baseline
    // Reads every source at least once per print (some run every 2 or 5 s, like on the panel)
    for (int i = 1; i <= options.printCount && !gStopRequested; ++i) {
        sleepInterruptible(1.0);
        scheduler.runDue(nowSeconds());
        std::printf("== [%d/%d] %s ==\n", i, options.printCount, localTimeText().c_str());
        printSample(bridge.sample());
        std::fflush(stdout);
    }
    return 0;
}

/** Fake frame timings to check the look. fps > 0 holds the app's fps around that value. */
FrameStats fakeFrameStats(double t, double fps) {
    FrameStats f;
    f.valid = true;
    f.haveTimes = true;
    f.displayHz = 90.0;
    f.targetMs = 1000.0 / 90.0;
    // Around 90 unless given, with an occasional small dip
    const double spike = fakeSpike(t, 1, 11.0);
    f.appFps = fps > 0 ? fps + 1.5 * fakeWander(t, 2) : 89.7 + 0.3 * fakeWander(t, 2) - 7.0 * spike;
    f.gpuMs = 8.0 + 0.9 * fakeWander(t, 3) + 4.5 * spike;
    f.gpuMaxMs = f.gpuMs + 1.0;
    f.cpuMs = 5.0 + 0.6 * fakeWander(t, 4) + 3.0 * fakeSpike(t, 5, 17.0);
    f.cpuMaxMs = f.cpuMs + 0.8;
    f.frames = 45;
    f.reprojectedPct = f.gpuMs > f.targetMs ? 12.0 : 0.0;
    if (fps > 0) {
        // A dropping-fps picture: heavy GPU, lots of reprojection
        f.gpuMs = 14.5 + 0.8 * fakeWander(t, 3) + 4.0 * spike;
        f.reprojectedPct = 100.0 * (1.0 - fps / 90.0);
    }
    f.dropped = 0;
    f.gpuBusyPct = estimateGpuBusyPct(f.gpuMs, f.appFps);
    return f;
}

/** Puts fake frame stats into the store, the way SensorBridge::readFrameTiming does. */
void storeFakeFrame(frame_perf_overlay::MetricStore& st, const FrameStats& f, double now) {
    using namespace frame_perf_overlay::metric;
    st.setF32(kFrameAppFps, f.appFps, now);
    st.setF32(kFrameDisplayHz, f.displayHz, now);
    st.setF32(kFrameGpuMs, f.gpuMs, now);
    st.setF32(kFrameCpuMs, f.cpuMs, now);
    st.setF32(kFrameGpuMaxMs, f.gpuMaxMs, now);
    st.setF32(kFrameCpuMaxMs, f.cpuMaxMs, now);
    st.setF32(kFrameReprojectedPct, f.reprojectedPct, now);
    st.setI32(kFrameDropped, static_cast<int32_t>(f.dropped), now);
    st.setEnum(kFrameThrottled, static_cast<uint32_t>(f.throttledFrames), now);
    st.setI32(kFrameCount, static_cast<int32_t>(f.frames), now);
    st.setF32(kGpuBusyPct, estimateGpuBusyPct(f.gpuMs, f.appFps), now);
}

/** Fake controller batteries (left charging). low = the low-battery picture (right hand not connected). */
void storeFakeControllers(frame_perf_overlay::MetricStore& st, bool low, double now) {
    using namespace frame_perf_overlay::metric;
    st.setF32(kCtrlLeftPct, low ? 8.0 : 80.0, now);
    st.setEnum(kCtrlLeftCharging, 1, now);
    if (low) {
        st.setNa(kCtrlRightPct, frame_perf_overlay::Reason::NotConnected, now);
        st.setNa(kCtrlRightCharging, frame_perf_overlay::Reason::NotConnected, now);
    } else {
        st.setF32(kCtrlRightPct, 75.0, now);
        st.setEnum(kCtrlRightCharging, 0, now);
    }
}

/** Replaces some readings with bad values to check the warning colours. */
void storeFakeWarnings(frame_perf_overlay::MetricStore& st, double now) {
    using namespace frame_perf_overlay::metric;
    st.setEnum(kThrottleCpu, 1, now);
    st.setEnum(kThrottleGpu, 1, now);
    st.setF32(kGpuBusyPct, 97.0, now);
    st.setF32(kTempCpuC, 86.0, now);
    st.setF32(kBatteryPct, 12.0, now);
    st.setEnum(kBatteryStatus, static_cast<uint32_t>(frame_perf_overlay::BatteryStatus::Discharging), now);
    st.setEnum(kBatteryChargerOnline, 0, now);
    st.setEnum(kBatteryPlugged, 0, now);
    st.setI32(kBatteryTimeToEmptyS, 25 * 60, now);
    st.setEnum(kNetInterfaceUp, 1, now);
    st.setEnum(kNetConnected, 1, now);
    st.setEnum(kNetHomeWifi, 0, now);
    st.setF32(kNetSignalDbm, -81.0, now);
    st.setF32(kNetRxMbps, 42.5, now);
    st.setF32(kNetTxMbps, 1.2, now);
    st.setF32(kNetTxLinkMbps, 288.2, now);
    st.setF32(kNetRxLinkMbps, 216.1, now);
}

/** In-game power, with values measured on the Frame: on battery, charging from a 45 W USB-C PD charger, or on a
 *  weak charger (a 5 V phone charger) that gives less than the headset draws, so the battery still runs down. */
void storeFakePower(frame_perf_overlay::MetricStore& st, const std::string& mode, double now) {
    using namespace frame_perf_overlay::metric;
    using frame_perf_overlay::BatteryStatus;
    if (mode == "weak") {
        st.setF32(kPowerVphW, 11.8, now);
        st.setF32(kBatteryPct, 71.0, now);
        st.setEnum(kBatteryStatus, static_cast<uint32_t>(BatteryStatus::Discharging), now);
        st.setEnum(kBatteryPlugged, 1, now);
        st.setEnum(kBatteryChargerOnline, 1, now);
        st.setText(kBatteryChargerMode, "Slow", now);
        st.setText(kBatteryUsbType, "C", now);
        st.setF32(kBatteryInputW, 9.6, now);
        st.setF32(kBatteryPowerW, -2.2, now);
        return;
    }
    const bool charging = mode == "charging";
    st.setF32(kPowerVphW, charging ? 10.4 : 11.6, now);
    st.setF32(kBatteryPct, charging ? 54.0 : 68.0, now);
    st.setEnum(kBatteryStatus, static_cast<uint32_t>(charging ? BatteryStatus::Charging : BatteryStatus::Discharging), now);
    st.setEnum(kBatteryPlugged, charging ? 1 : 0, now);
    st.setEnum(kBatteryChargerOnline, charging ? 1 : 0, now);
    st.setText(kBatteryChargerMode, charging ? "Fast" : "Unplugged", now);
    if (charging) {
        st.setText(kBatteryUsbType, "PD", now);
        st.setF32(kBatteryPdOfferedW, 45.0, now);
        st.setF32(kBatteryInputW, 19.8, now);
        st.setF32(kBatteryPowerW, 8.6, now);
        st.setI32(kBatteryTimeToFullS, 62 * 60, now);
    } else {
        st.setF32(kBatteryPowerW, -11.6, now);
        st.setI32(kBatteryTimeToEmptyS, 84 * 60, now);
    }
}

/** Fakes SteamVR throttling the app to half rate (values seen in Half-Life: Alyx). */
void applyFakeThrottle(FrameStats& frame, double t) {
    frame.displayHz = 72.0;
    frame.targetMs = 1000.0 / 72.0;
    frame.appFps = 36.0 - (std::fmod(t, 6.0) < 0.5 ? 2.0 : 0.0);
    frame.gpuMs = 22.0 + 1.0 * fakeWander(t, 3) + 5.0 * fakeSpike(t, 1, 11.0);
    frame.cpuMs = 4.4 + 0.4 * fakeWander(t, 4) + 2.0 * fakeSpike(t, 5, 17.0);
    frame.reprojectedPct = 50.0;
    frame.dropped = 0;
    frame.throttledFrames = 1;
}

/** Fakes the link: "-65" (dongle), "home:-47" (home Wi-Fi) or "none" / "home:none" (not connected). */
void storeFakeWifi(frame_perf_overlay::MetricStore& st, const std::string& value, double now) {
    using namespace frame_perf_overlay::metric;
    const bool home = value.rfind("home:", 0) == 0;
    const std::string rest = value.substr(home ? 5 : 0);
    st.setEnum(kNetInterfaceUp, 1, now);
    st.setEnum(kNetConnected, rest == "none" ? 0 : 1, now);
    st.setEnum(kNetHomeWifi, home ? 1 : 0, now);
    if (rest == "none") return;
    st.setF32(kNetSignalDbm, std::atof(rest.c_str()), now);
    st.setF32(kNetRxMbps, 187.4, now);
    st.setF32(kNetTxMbps, 2.1, now);
    st.setF32(kNetTxLinkMbps, 1152.8, now);
    st.setF32(kNetRxLinkMbps, 960.7, now);
}

/** Makes the update checker's settings (the script is in ~/.local/share/frame-perf-overlay/, put there by install.sh). */
frame_updater::UpdaterConfig makeUpdaterConfig() {
    frame_updater::UpdaterConfig cfg;
    cfg.script = paths::dataHome() + "/frame-perf-overlay/frame-update.sh";
    cfg.app = "frame-perf-overlay";
    cfg.repo = "flamingonads/frame-perf-redux";  // the fork's releases, not the original's
    cfg.currentVersion = FRAME_PERF_OVERLAY_VERSION;
    cfg.assetPattern = "frame-perf-overlay-{version}.tar.gz";
    return cfg;
}

/** A fake update-check state for --preview-update (unknown names give uptodate). */
frame_updater::UpdateStatus fakeUpdateStatus(const std::string& name) {
    using frame_updater::UpdateState;
    frame_updater::UpdateStatus s;
    s.current = FRAME_PERF_OVERLAY_VERSION;
    s.latest = FRAME_PERF_OVERLAY_VERSION;
    s.checkedAt = std::time(nullptr);
    if (name == "available" || name == "confirm") {
        s.state = UpdateState::Available;
        s.latest = std::string(FRAME_PERF_OVERLAY_VERSION) + "-preview";
        s.installable = true;
        s.url = "https://github.com/flamingonads/frame-perf-redux/releases/tag/v" + s.latest;
    } else if (name == "manual") {
        s.state = UpdateState::Available;
        s.latest = std::string(FRAME_PERF_OVERLAY_VERSION) + "-preview";
        s.installable = false;
        s.reason = "no-checksums";
    } else if (name == "checking") {
        s.state = UpdateState::Unknown;  // just started, no answer yet
        s.checking = true;
    } else if (name == "installing") {
        s.state = UpdateState::Installing;
        s.version = s.latest;
        s.step = "download";
    } else if (name == "installed") {
        s.state = UpdateState::Installed;
        s.version = s.latest;
    } else if (name == "checkfailed") {
        s.state = UpdateState::CheckFailed;
        s.error = "network";
    } else if (name == "installfailed") {
        s.state = UpdateState::InstallFailed;
        s.version = s.latest;
        s.error = "checksum-mismatch";
    } else {
        s.state = UpdateState::UpToDate;
    }
    return s;
}

/** NiMH segments per controller as the voice alerts decided them (-1 until known), so icon and voice agree */
int gNimhBars[2] = {-1, -1};
/** The Game mic card has nothing to control and is left out */
bool gGameMicIdle = false;

/** @return the panel's update interval (seconds): update_interval_ms, which the config clamps to 100-5000 ms */
double updateIntervalSec(const Config& config) {
    return std::max(100, config.updateIntervalMs) / 1000.0;
}

/** What the widgets draw with. */
frame_perf_overlay::WidgetContext widgetContext(const Config& config, const frame_perf_overlay::MetricStore& store,
                                                double now, const SensorBridge& bridge) {
    frame_perf_overlay::WidgetContext ctx;
    ctx.store = &store;
    ctx.processes = &bridge.processLists();
    ctx.thresholds = config.thresholds;
    ctx.controllerNimh = config.controllerNimh;
    setPanelColors({config.colorCpu, config.colorGpu, config.colorFrame});
    ctx.nimhBarsLeft = gNimhBars[0];
    ctx.nimhBarsRight = gNimhBars[1];
    ctx.gameMicIdle = gGameMicIdle;
    ctx.now = now;
    ctx.graphSeconds = config.graphSeconds;
    ctx.updateSec = updateIntervalSec(config);
    ctx.clockFormat = config.clockFormat;
    return ctx;
}

/** Applies a layout to the scheduler (a widget that isn't in it reads nothing, a compact General no full-card rows)
 *  and the process lists' settings. */
void applyLayout(const frame_perf_overlay::Layout& layout, frame_perf_overlay::Scheduler& scheduler,
                 SensorBridge& bridge) {
    scheduler.setEnabledWidgets(frame_perf_overlay::enabledWidgets(layout),
                                frame_perf_overlay::enabledCompact(layout));
    bridge.setProcessOptions(layout);
}

/** hide_rules.json, next to config.json ("--config config.json" has no folder: "."). */
std::string hideRulesPath(const std::string& configPath) {
    const size_t slash = configPath.find_last_of('/');
    return (slash == std::string::npos ? std::string(".") : configPath.substr(0, slash)) + "/hide_rules.json";
}

/** --layout: reads a layout file (a layout object, or a whole config with a "layout" key). */
bool loadLayoutFile(const std::string& path, frame_perf_overlay::Layout& layout) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "Can't read %s\n", path.c_str());
        return false;
    }
    const std::string textIn((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    JsonValue root;
    std::string error;
    std::vector<std::string> warnings;
    if (!parseJson(textIn, root, error)) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
        return false;
    }
    const JsonValue* object = root.get("layout") != nullptr ? root.get("layout") : &root;
    const bool ok = frame_perf_overlay::layoutFromJson(*object, layout, warnings, error);
    for (const std::string& w : warnings) std::fprintf(stderr, "[layout] %s\n", w.c_str());
    if (!ok) std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
    return ok;
}

/** --dump-png: collect readings without OpenVR, render the widget grid and write a PNG. */
int runDumpPng(const Options& options) {
    ConfigWatcher watcher(options.configPath);
    Config config = watcher.loadInitial();
    frame_perf_overlay::Layout layout = config.layout;
    if (!options.layoutPath.empty() && !loadLayoutFile(options.layoutPath, layout)) return 1;
    Sensors sensors;
    sensors.discover();
    FontSet fonts;
    loadFonts(fonts, config);
    frame_perf_overlay::GridRenderer renderer(fonts);
    renderer.setSlim();
    renderer.setLayout(layout);
    frame_perf_overlay::MetricStore store;
    frame_perf_overlay::Scheduler scheduler;
    SensorBridge bridge(sensors, nullptr, store);
    HideRules hideRules(hideRulesPath(options.configPath));  // read only here (no first-run write)
    bridge.setHideRules(&hideRules);
    bridge.registerSources(scheduler);
    applyLayout(layout, scheduler, bridge);
    scheduler.setUpdateInterval(updateIntervalSec(config));
    scheduler.setDemand(offlineDemand());

    scheduler.runDue(nowSeconds());  // CPU usage baseline
    const double interval = updateIntervalSec(config);
    const double start = nowSeconds();
    if (options.mode == Options::Mode::DumpPng) fakeCalmFrom = options.dumpSeconds - 4.0;
    const bool fake = options.fakeFrames || options.fakeWarnings || options.fakeFps > 0 || options.fakeThrottle;
    double renderMs = 0.0;
    do {
        sleepInterruptible(interval);
        const double t = nowSeconds();
        scheduler.runDue(t);
        if (fake) {
            FrameStats frame = fakeFrameStats(t - start, options.fakeFps);
            if (options.fakeThrottle) applyFakeThrottle(frame, t - start);
            storeFakeFrame(store, frame, t);
            storeFakeControllers(store, options.fakeWarnings, t);
            // A game session and its name (no SteamVR here)
            using namespace frame_perf_overlay::metric;
            store.setF32(kSessionReprojPct, options.fakeThrottle ? 27.0 : 0.4, t);
            store.setI32(kSessionDropped, options.fakeThrottle ? 85 : 3, t);
            store.setEnum(kSessionDropRecent, options.fakeThrottle ? 1 : 0, t);
            store.setI32(kSessionSeconds, 2520, t);
            store.setF32(kRenderW, 2160, t);
            store.setF32(kRenderH, 2160, t);
            store.setF32(kRenderVrPct, -1, t);  // Auto, as on the Frame
            store.setF32(kRenderGamePct, options.fakeThrottle ? 100 : 156, t);
            store.setText(kSceneAppName, options.fakeThrottle ? "The Elder Scrolls V: Skyrim VR" : "Half-Life: Alyx", t);
            if (options.fakeFlat) {
                for (uint16_t id : {kSceneAppName, kSceneAppKey, kSessionReprojPct, kSessionDropped})
                    store.setNa(id, frame_perf_overlay::Reason::NotConnected, t);
                store.setText(kFlatGameName, "GRIS", t);
            }
        }
        if (!options.fakePower.empty()) storeFakePower(store, options.fakePower, t);
        if (options.fakeWarnings) storeFakeWarnings(store, t);
        if (options.fakePc) {
            const double k = t - start;
            const bool slow = options.fakeThrottle || options.fakeFps > 0;
            const double hz = options.fakeThrottle ? 72.0 : 90.0;
            const double fps = options.fakeThrottle ? 36.0 - (std::fmod(k, 6.0) < 0.5 ? 2.0 : 0.0)
                               : options.fakeFps > 0 ? options.fakeFps + 2.0 * fakeWander(k, 11) : 90.0;
            const double spike = fakeSpike(k, 12, 16.0);
            const double gpuMs = options.fakeThrottle ? 22.0 + 1.0 * fakeWander(k, 13) + 5.0 * spike
                                 : slow ? 1000.0 / fps + 0.8 * fakeWander(k, 13) + 3.0 * spike
                                        : 8.1 + 1.1 * fakeWander(k, 13) + 4.5 * spike;
            const char* game = options.fakeThrottle ? "The Elder Scrolls V: Skyrim VR" : "Half-Life: Alyx";
            const std::string helperVer = options.fakeHelperVersion.empty() ? FRAME_PERF_OVERLAY_VERSION : options.fakeHelperVersion;
            const std::string verField = helperVer == "none" ? "" : ",\"ver\":\"" + helperVer + "\"";
            char packet[960];
            std::snprintf(packet, sizeof(packet),
                "{\"redux_pc\":1,\"cpu\":%.1f,\"gpu\":%.1f,\"gpu_fan\":1450,\"gpu_temp\":68,\"vram\":7.9,"
                "\"vram_total\":10,\"ram\":18.4,\"ram_total\":32,\"cpu_ms\":%.2f,\"gpu_ms\":%.2f,\"fps\":%.1f,"
                "\"hz\":%.0f,\"reproj\":%.1f,\"dropped\":%d,\"dropped_recent\":%d,\"cpu_name\":\"i5-13600K\","
                "\"gpu_name\":\"RTX 3080\",\"game\":\"%s\",\"lat_total\":%.1f,\"lat_p95\":76,"
                "\"lat_game\":3.1,\"lat_encode\":13.0,\"lat_send\":0.2,\"lat_network\":4.6,\"lat_decode\":6.4,"
                "\"lat_wait\":31.7,\"ping\":2.3,\"mbps\":148,\"render_w\":3036,\"render_h\":3036,\"vr_pct\":-1,\"vr_auto_pct\":150,"
                "\"game_pct\":%d%s}",
                34 + 6 * fakeWander(k, 14), slow ? 98.0 : 82 + 5 * fakeWander(k, 15), 5.2 + 0.7 * fakeWander(k, 16) + 3.0 * fakeSpike(k, 17, 19.0), gpuMs,
                fps, hz, options.fakeThrottle ? 50.0 : options.fakeFps > 0 ? 21.0 : 0.6, slow ? 85 : 4, slow ? 1 : 0, game,
                59 + 4 * fakeWander(k, 18) + 22.0 * fakeSpike(k, 12, 16.0),
                options.fakeThrottle ? 54 : 100, verField.c_str());
            applyPcPacket(packet, store, t);
            if (options.fakePcIdle) {
                using namespace frame_perf_overlay::metric;
                for (uint16_t id : {kPcFps, kPcGameSeconds, kPcCpuFrameMs, kPcGpuFrameMs, kPcReprojPct, kPcDropped,
                                    kPcGameName, kPcRenderW, kPcRenderH, kPcRenderVrPct, kPcRenderAutoPct,
                                    kPcRenderGamePct})
                    store.setNa(id, frame_perf_overlay::Reason::NotConnected, t);
                store.setEnum(kPcGameOn, 0, t);
            }
            if (k >= options.fakeGapFrom && k < options.fakeGapTo) {
                using namespace frame_perf_overlay::metric;
                for (int id = kStreamTotalMs; id <= kStreamMbps; ++id)
                    store.setNa(static_cast<uint16_t>(id), frame_perf_overlay::Reason::ReadFailed, t);
            }
            if (k >= options.fakeHoldFrom && k < options.fakeHoldTo) holdPc(store, !options.fakePcIdle, t);
        }
        if (options.fakeNoHelper) store.setEnum(frame_perf_overlay::metric::kPcHelperMissing, 1, t);
        if (!options.fakeWifi.empty()) storeFakeWifi(store, options.fakeWifi, t);
        const double r0 = nowSeconds();
        renderer.render(widgetContext(config, store, t, bridge));
        renderMs = (nowSeconds() - r0) * 1e3;
    } while (!gStopRequested && nowSeconds() - start < options.dumpSeconds);

    bool written = false;
    if (!options.tools.empty()) {
        // The panel with the tools' picture on top, as the two overlays sit in the headset
        frame_perf_overlay::GridRenderer tray(fonts);
        tray.setSlim();
        tray.setLayout(frame_perf_overlay::hiddenColumn(layout));
        tray.render(widgetContext(config, store, nowSeconds(), bridge));
        TouchCard card;
        card.loadFonts(config.fontPath, config.boldFontPath);
        card.setArrangement(renderer.geometry(), tray.geometry(), tray.surface(), 1);
        card.setMic({true, false, true, false, 80, 65, true, false, 70, 2, "Frame speaker", "Frame mic"}, 0);
        if (options.tools == "open") {
            const TouchCard::Rect r = card.rect(TouchCard::ArrowRight, TouchCard::Closed);
            const double top = card.height() - card.panelHeight();
            card.update(0, true, r.x + r.w / 2, r.y + r.h / 2, 0.05, config.widthM, 1, top);
            card.update(0, true, r.x + r.w / 2, r.y + r.h / 2, 0.0, config.widthM, 1, top);
        }
        cairo_surface_t* over = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, card.width(), card.height());
        card.draw(over, 5);
        cairo_surface_t* out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, card.width(), card.height());
        cairo_t* cr = cairo_create(out);
        cairo_set_source_rgb(cr, 0.02, 0.02, 0.03);
        cairo_paint(cr);
        cairo_set_source_surface(cr, renderer.surface(), kTouchPanelX, card.height() - card.panelHeight());
        cairo_paint(cr);
        cairo_set_source_surface(cr, over, 0, 0);
        cairo_paint(cr);
        cairo_destroy(cr);
        written = cairo_surface_write_to_png(out, options.pngPath.c_str()) == CAIRO_STATUS_SUCCESS;
        cairo_surface_destroy(out);
        cairo_surface_destroy(over);
    } else {
        written = renderer.writePng(options.pngPath);
    }
    if (!written) {
        std::fprintf(stderr, "Couldn't write the PNG: %s\n", options.pngPath.c_str());
        return 1;
    }
    const frame_perf_overlay::GridGeometry& g = renderer.geometry();
    std::printf("Wrote %s (%dx%d texture, layout %dx%d px, %d column%s, scale %.3f, %zu widgets)\n",
                options.pngPath.c_str(), g.textureWidth, g.textureHeight, g.width, g.height, g.columns,
                g.columns == 1 ? "" : "s", g.scale, g.slots.size());
    std::printf("Physical size at width_m %.2f: %.2f x %.2f m (head and wrist alike; width_m is one column)\n",
                config.widthM, config.widthM * g.columns,
                config.widthM * g.columns * g.textureHeight / std::max(1, g.textureWidth));
    // Redraw cost with live data: render (cairo) and convert (RGBA for the upload), per redraw
    double sumRender = 0.0, maxRender = 0.0, sumConvert = 0.0, maxConvert = 0.0;
    int changed = 0;
    for (int k = 0; k < options.benchCount; ++k) {
        renderer.markAllDirty();  // worst case: every widget redrawn
        const double t0 = nowSeconds();
        changed += renderer.render(widgetContext(config, store, t0 + 0.5 * k, bridge)) ? 1 : 0;
        const double t1 = nowSeconds();
        renderer.toRgba();
        const double t2 = nowSeconds();
        sumRender += t1 - t0;
        maxRender = std::max(maxRender, t1 - t0);
        sumConvert += t2 - t1;
        maxConvert = std::max(maxConvert, t2 - t1);
    }
    std::printf("Full redraw %.2f ms avg / %.2f max, RGBA convert (FRAME_PERF_RGBA_UPLOAD only) %.2f ms avg / %.2f max "
                "over %d redraws (%d changed); last live render %.2f ms; static layer built %llu time(s)\n",
                sumRender * 1e3 / options.benchCount, maxRender * 1e3, sumConvert * 1e3 / options.benchCount,
                maxConvert * 1e3, options.benchCount, changed, renderMs,
                static_cast<unsigned long long>(renderer.staticBuilds()));
    return 0;
}

/** --dump-settings-png: render the dashboard tab (and thumbnail) without OpenVR. */
int runDumpSettingsPng(const Options& options) {
    ConfigWatcher watcher(options.configPath);
    Config config = watcher.loadInitial();
    FontSet fonts;
    loadFonts(fonts, config);
    SettingsPanel panel(fonts);
    if (options.previewQuit) panel.armQuitForPreview();
    // Autostart: the real state (read-only), unless a preview state is given
    Autostart autostart;
    AutostartStatus autostartView = autostart.status();
    const std::string& preview = options.previewAutostart;
    if (preview == "enabled") autostartView = {AutostartStatus::State::Enabled, false, false};
    if (preview == "disabled") autostartView = {AutostartStatus::State::Disabled, false, false};
    if (preview == "notinstalled") autostartView = {AutostartStatus::State::NotInstalled, false, false};
    if (preview == "busy") autostartView = {AutostartStatus::State::Enabled, true, false};
    if (preview == "failed") autostartView = {AutostartStatus::State::Enabled, false, true};
    const frame_updater::UpdateStatus updateView = fakeUpdateStatus(options.previewUpdate);
    if (options.previewUpdate == "confirm") panel.armUpdateConfirmForPreview();
    if (options.previewPage == "placement") panel.showPage(SettingsPage::Placement);
    if (options.previewPage == "layout") panel.showPage(SettingsPage::Layout);
    if (options.previewPage == "alerts") panel.showPage(SettingsPage::Alerts);
    if (options.previewPage == "options" || options.previewPage == "colors" || options.previewPage == "ball") panel.showPage(SettingsPage::Options);
    if (options.previewPage == "colors") panel.openColorBox(1);
    if (options.previewPage == "ball") panel.openColorBox(3);
    ProfilesUiState profilesView;  // --preview-page profiles shows made-up profiles
    if (options.previewPage == "profiles") {
        panel.showPage(SettingsPage::Profiles);
        profilesView.items = {{"profile-1", "Standalone"}, {"profile-2", "Racing"}, {"profile-3", "Minimal"}};
        profilesView.activeId = "profile-2";
        profilesView.unsaved = true;
        profilesView.status = profileStatusText("saved-to", "Racing", "");
        panel.selectProfile("profile-2");
    }
    panel.render(config, autostartView, updateView, profilesView);
    if (options.previewPage == "layout" && options.previewSelectColumn >= 0) {
        // Tap a card so the palette shows its settings (the first render synced the editor's cards)
        for (const LayoutEditor::CardBox& card : panel.editor().cards()) {
            if (card.ref.column != options.previewSelectColumn || card.ref.index != options.previewSelectIndex) continue;
            const double x = card.rect.x + card.rect.w / 2, y = card.rect.y + card.rect.h / 2;
            panel.pointerDown(x, y, 0.0);
            panel.pointerUp(x, y);
            panel.render(config, autostartView, updateView, profilesView);
        }
    }
    if (!panel.writePng(options.pngPath)) {
        std::fprintf(stderr, "Couldn't write the PNG: %s\n", options.pngPath.c_str());
        return 1;
    }
    std::printf("Wrote %s (%dx%d)\n", options.pngPath.c_str(), panel.width(), panel.height());
    if (!options.thumbnailPngPath.empty()) {
        std::vector<uint8_t> rgba;
        renderThumbnail(fonts, options.thumbnailSize, rgba, options.thumbnailPngPath);
        std::printf("Wrote the thumbnail %s (%dx%d)\n", options.thumbnailPngPath.c_str(), options.thumbnailSize,
                    options.thumbnailSize);
    }
    return 0;
}

/**
 * --dump-frame-timings: connect as a Background app (fails instead of starting SteamVR) and print raw
 * frame timings. Creates no overlay and no Vulkan device, so it can run next to the resident instance.
 */
int runDumpFrameTimings(const Options& options) {
    VrOverlay vr;
    std::string message;
    if (!vr.connectReadOnly(message)) {
        std::fprintf(stderr, "[VR] Can't connect: %s\n", message.c_str());
        return 1;
    }
    vr.dumpFrameTimings(options.timingSeconds, gStopRequested);
    vr.shutdown();
    return 0;
}

/** Room pin: the actions that need the headset pose, and the first placement.
 *  @return true if config.detachedPose changed */
bool applyDetachedAction(SettingsAction action, Config& config, const VrOverlay& vr) {
    if (config.attachment != Attachment::Detached) return false;
    const bool place = action == SettingsAction::BringInFront || !config.detachedPose.valid;
    if (!place && action != SettingsAction::FaceMe) return false;
    vr::HmdMatrix34_t hmd {};
    if (!vr.devicePose(vr::k_unTrackedDeviceIndex_Hmd, hmd)) return false;  // no pose: try again next time
    const DetachedPose before = config.detachedPose;
    config.detachedPose = place ? placeInFront(hmd) : faceTowards(config.detachedPose, hmd.m[0][3], hmd.m[1][3], hmd.m[2][3]);
    return config.detachedPose != before;
}

/**
 * Applies a dashboard action to the config and to the panel, and saves the config file.
 * @param save false while a slider is being dragged: the caller saves once when it is let go
 * @return true if a setting changed (that ends a drag in progress)
 */
bool handleSettingsAction(SettingsAction action, Config& config, ConfigWatcher& watcher, VrOverlay& vr,
                          double angleStepDeg = 1.0, bool save = true) {
    bool changed = applySettingsAction(action, config, angleStepDeg);
    changed |= applyDetachedAction(action, config, vr);
    if (!changed) return false;
    vr.applyConfig(config);
    if (!save) return true;
    std::string error;
    // Through the watcher, so an unreadable file is kept as config.json.bad instead of being overwritten
    if (!watcher.save(config, error)) std::fprintf(stderr, "[config] Saving failed: %s\n", error.c_str());
    return true;
}

/** @return the single-instance lock file path */
std::string lockFilePath() {
    const std::string dir = paths::runtimeDir();
    if (dir == "/tmp") return "/tmp/frame-perf-overlay-" + std::to_string(::getuid()) + ".lock";
    return dir + "/frame-perf-overlay.lock";
}

/**
 * Takes the single-instance lock. On success writes our PID and keeps the file open (the OS releases the
 * lock when we exit). Otherwise returns the PID of the instance holding it.
 * @param lockFd the open lock file on success
 * @param holderPid the holder's PID on failure (0 if unreadable)
 * @return true if we hold the lock (or locking isn't possible, so just start)
 */
bool acquireInstanceLock(int& lockFd, pid_t& holderPid) {
    lockFd = -1;
    holderPid = 0;
    const std::string path = lockFilePath();
    const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) {
        std::fprintf(stderr, "[startup] Can't open the lock file %s; starting without the single-instance check\n",
                     path.c_str());
        return true;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) == 0) {
        const std::string pid = std::to_string(::getpid()) + "\n";
        if (::ftruncate(fd, 0) != 0 || ::pwrite(fd, pid.data(), pid.size(), 0) < 0) {
            std::fprintf(stderr, "[startup] Couldn't write our PID to the lock file\n");
        }
        lockFd = fd;
        return true;
    }
    // The holder may have just taken the lock and not written its PID yet: retry the read briefly
    for (int attempt = 0; attempt < 10 && holderPid <= 0; ++attempt) {
        char buffer[32] = {};
        const ssize_t n = ::pread(fd, buffer, sizeof(buffer) - 1, 0);
        if (n > 0) holderPid = static_cast<pid_t>(std::atol(buffer));
        if (holderPid <= 0) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    ::close(fd);
    return false;
}

/**
 * Whether we were started as our own systemd unit. INVOCATION_ID is inherited by children of Steam
 * (also a unit) started with +, so check whether our cgroup is this app's unit instead.
 */
bool runningAsService() {
    FILE* file = std::fopen("/proc/self/cgroup", "r");
    if (!file) return false;
    char* line = nullptr;
    size_t capacity = 0;
    bool found = false;
    while (::getline(&line, &capacity, file) >= 0) {
        // fp-redux.service since 1.1.0 (frame-perf-overlay.service before)
        if (std::strstr(line, "/fp-redux.service") || std::strstr(line, "/frame-perf-overlay.service")) {
            found = true;
            break;
        }
    }
    std::free(line);
    std::fclose(file);
    return found;
}

/** Handles a pending SIGUSR1 like the dashboard's On / Off. @return true if it toggled */
bool handleToggleRequest(Config& config, ConfigWatcher& watcher, VrOverlay& vr) {
    if (!gToggleRequested) return false;
    gToggleRequested = 0;
    handleSettingsAction(config.visible ? SettingsAction::ShowOff : SettingsAction::ShowOn, config, watcher, vr);
    std::fprintf(stderr, "[startup] A second launch asked to toggle: the panel is now %s\n",
                 config.visible ? "shown" : "hidden");
    return true;
}

/** @return a readable name for an EDeviceActivityLevel value */
const char* activityName(int level) {
    switch (level) {
        case -1: return "unknown";
        case 0: return "idle";
        case 1: return "user interaction";
        case 2: return "user interaction timeout";
        case 3: return "standby";
        case 4: return "idle timeout";
        default: return "?";
    }
}

/** @return whether the Alerts page has this kind of voice alert switched on */
bool alertEnabled(const Config& config, frame_perf_overlay::AlertKind kind) {
    using frame_perf_overlay::AlertKind;
    switch (kind) {
        case AlertKind::HeadsetBattery: return config.alertHeadsetBattery;
        case AlertKind::ControllerBattery: return config.alertControllerBattery;
        case AlertKind::Charger: return config.alertCharger;
        case AlertKind::Thermal: return config.alertThermal;
        case AlertKind::WeakCharger: return config.alertWeakCharger;
        case AlertKind::UnstableCharger: return config.alertUnstableCharger;
        case AlertKind::Countdown: return config.alertCountdown;
    }
    return false;
}

/** @return whether this alert is spoken with the switches as they are (the battery ones also have Low) */
bool alertSpoken(const Config& config, frame_perf_overlay::AlertSound sound) {
    using frame_perf_overlay::AlertKind;
    const AlertKind kind = frame_perf_overlay::alertKind(sound);
    const bool lowOnly = (kind == AlertKind::HeadsetBattery && config.alertHeadsetBatteryLowOnly) ||
                         (kind == AlertKind::ControllerBattery && config.alertControllerBatteryLowOnly);
    return alertEnabled(config, kind) && (!lowOnly || frame_perf_overlay::spokenOnLow(sound));
}

/** @return the level picked for this kind of voice alert, % */
int alertVolume(const Config& config, frame_perf_overlay::AlertKind kind) {
    using frame_perf_overlay::AlertKind;
    switch (kind) {
        case AlertKind::HeadsetBattery: return config.alertHeadsetBatteryVolume;
        case AlertKind::ControllerBattery: return config.alertControllerBatteryVolume;
        case AlertKind::Charger: return config.alertChargerVolume;
        case AlertKind::Thermal: return config.alertThermalVolume;
        case AlertKind::WeakCharger: return config.alertWeakChargerVolume;
        case AlertKind::UnstableCharger: return config.alertUnstableChargerVolume;
        case AlertKind::Countdown: return config.alertCountdownVolume;
    }
    return 100;
}

/** @return true unless the HMD reports standby (off-head reads standby; unknown counts as in use) */
bool hmdInUse(int activityLevel) {
    return activityLevel != 3;  // vr::k_EDeviceActivityLevel_Standby
}

/**
 * Writes the debug dump (signals, sources with reference and read counters, every metric) to
 * paths::debugDumpPath(), via a temp file + rename so a reader never sees half of it.
 */
void writeDebugDump(const frame_perf_overlay::Scheduler& scheduler, const frame_perf_overlay::MetricStore& store,
                    int activityLevel, bool settingsVisible, double now, const std::string& extra = "") {
    std::string text = "fp-redux " FRAME_PERF_OVERLAY_VERSION " debug dump, pid " +
                       std::to_string(::getpid()) + ", " + localTimeText() + "\n";
    text += "hmd activity level: " + std::to_string(activityLevel) + " (" + activityName(activityLevel) +
            "), dashboard tab visible: " + (settingsVisible ? "yes" : "no") + "\n\n";
    text += scheduler.dump(now);
    text += "\n";
    text += store.dump(now);
    if (!extra.empty()) text += "\n" + extra;
    const std::string path = paths::debugDumpPath();
    const std::string tmp = path + ".tmp";
    FILE* file = std::fopen(tmp.c_str(), "w");
    if (file == nullptr) {
        std::fprintf(stderr, "[debug] Can't write %s\n", tmp.c_str());
        return;
    }
    std::fwrite(text.data(), 1, text.size(), file);
    std::fclose(file);
    if (std::rename(tmp.c_str(), path.c_str()) != 0) std::fprintf(stderr, "[debug] Can't rename %s\n", tmp.c_str());
}

/** --debug-dump: ask the running instance for its dump (SIGUSR2) and print it. */
int runDebugDump() {
    int lockFd = -1;
    pid_t holderPid = 0;
    if (acquireInstanceLock(lockFd, holderPid)) {
        if (lockFd >= 0) ::close(lockFd);
        std::fprintf(stderr, "fp-redux isn't running\n");
        return 1;
    }
    if (holderPid <= 0) {
        std::fprintf(stderr, "fp-redux is running, but its PID couldn't be read from %s\n",
                     lockFilePath().c_str());
        return 1;
    }
    const std::string path = paths::debugDumpPath();
    std::remove(path.c_str());
    if (::kill(holderPid, SIGUSR2) != 0) {
        std::fprintf(stderr, "Couldn't signal PID %d: %s\n", static_cast<int>(holderPid), std::strerror(errno));
        return 1;
    }
    for (int i = 0; i < 30; ++i) {
        std::ifstream file(path);
        if (file) {
            std::printf("%s", std::string(std::istreambuf_iterator<char>(file), {}).c_str());
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    std::fprintf(stderr, "No dump from PID %d after 3 s (%s)\n", static_cast<int>(holderPid), path.c_str());
    return 1;
}

/** What the panel's redraws cost, for the debug dump. */
struct RenderStats {
    uint64_t redraws = 0;
    uint64_t uploads = 0;  ///< redraws whose pixels changed (submitted)
    uint64_t widgets = 0;  ///< widgets redrawn, summed (the rest kept their pixels)
    double renderWallMs = 0.0, renderCpuMs = 0.0, uploadCpuMs = 0.0;
    double maxRenderWallMs = 0.0;

    void add(double wallMs, double cpuMs, double uploadMs, bool changed, size_t widgetsRedrawn) {
        ++redraws;
        widgets += widgetsRedrawn;
        uploads += changed ? 1 : 0;
        renderWallMs += wallMs;
        renderCpuMs += cpuMs;
        uploadCpuMs += uploadMs;
        maxRenderWallMs = std::max(maxRenderWallMs, wallMs);
    }

    std::string text(const frame_perf_overlay::GridGeometry& g) const {
        char buffer[512];
        const double n = redraws > 0 ? static_cast<double>(redraws) : 1.0;
        const double u = uploads > 0 ? static_cast<double>(uploads) : 1.0;
        std::snprintf(buffer, sizeof(buffer),
                      "== Panel redraws ==\npanel %dx%d texture (layout %dx%d, scale %.3f, %d columns, %zu widgets)\n"
                      "redraws %llu, uploads %llu, widgets redrawn %.1f per redraw | render wall %.2f ms avg / %.2f max, render CPU %.2f ms avg | "
                      "submit CPU %.2f ms per upload\n",
                      g.textureWidth, g.textureHeight, g.width, g.height, g.scale, g.columns, g.slots.size(),
                      static_cast<unsigned long long>(redraws), static_cast<unsigned long long>(uploads),
                      static_cast<double>(widgets) / n,
                      renderWallMs / n, maxRenderWallMs, renderCpuMs / n, uploadCpuMs / u);
        return buffer;
    }
};

/**
 * Runs as the overlay. Waits for SteamVR, and exits quietly on SIGTERM.
 * If another instance runs, tells it to toggle the panel and exits at once (no VR_Init).
 *
 * The loop sleeps in one poll() with the timeout at the earliest of these deadlines:
 * - metrics (2 Hz): SteamVR events, config reload, "someone looking" signals,
 * - sources and the panel redraw: at update_interval_ms (the slower sources at their own intervals),
 * - input (50 / 100 ms): dashboard pointer events, only while the dashboard tab is visible,
 * - placement: the wrist fade (1/30 s while fading), only when attached to a hand.
 * Signals wake it through the same poll().
 */
int runOverlay(const Options& options) {
    int lockFd = -1;
    pid_t holderPid = 0;
    bool locked = acquireInstanceLock(lockFd, holderPid);
    if (!locked && runningAsService()) {
        // The service never toggles (Restart=always would toggle over and over). Wait for the manual one to exit
        std::fprintf(stderr, "[startup] Already running outside the service (PID %d). Waiting for it to exit\n",
                     static_cast<int>(holderPid));
        while (!locked && !gStopRequested) {
            waitForWake(2.0);
            gToggleRequested = 0;
            gDumpRequested = 0;
            locked = acquireInstanceLock(lockFd, holderPid);
        }
        if (!locked) return 0;
        std::fprintf(stderr, "[startup] The other instance exited; starting\n");
    }
    if (!locked) {
        if (holderPid > 0 && ::kill(holderPid, SIGUSR1) == 0) {
            std::fprintf(stderr, "[startup] Already running (PID %d). Toggled its panel; exiting\n",
                         static_cast<int>(holderPid));
            return 0;
        }
        std::fprintf(stderr, "[startup] Seems to be running already, but couldn't signal it (PID %d)\n",
                     static_cast<int>(holderPid));
        return 1;
    }

    ConfigWatcher watcher(options.configPath);
    Config config = watcher.loadInitial();
    if (!config.layoutInFile && !watcher.lastLoadFailed()) {
        // First run, or a config.json from before the widget grid: write the default layout (two columns, the fixed
        // panel's readings) so it can be edited. An unparsable file is left alone: the defaults run in memory and
        // the log says why
        std::string error;
        if (watcher.save(config, error)) {
            std::fprintf(stderr, "[config] Wrote the default layout to %s\n", watcher.path().c_str());
        } else {
            std::fprintf(stderr, "[config] Couldn't write the default layout: %s\n", error.c_str());
        }
    }
    Sensors sensors;
    sensors.discover();
    FontSet fonts;
    loadFonts(fonts, config);
    frame_perf_overlay::GridRenderer renderer(fonts);
    renderer.setSlim();
    renderer.setLayout(config.layout);
    frame_perf_overlay::GridRenderer tray(fonts);  // what is hidden, drawn like the panel
    tray.setSlim();
    tray.setLayout(frame_perf_overlay::hiddenColumn(config.layout));
    unsigned trayVersion = 1;
    SettingsPanel settings(fonts);
    Autostart autostart;  // autostart (systemd user unit): state and switching
    frame_updater::UpdateChecker updater(makeUpdaterConfig());
    std::uint64_t lastUpdaterRevision = updater.revision();
    VrOverlay vr;
    vr.setVerbose(options.verbose);

    // Registry + scheduler: nothing is read until the demand says someone is looking
    frame_perf_overlay::MetricStore store;
    frame_perf_overlay::Scheduler scheduler;
    SensorBridge bridge(sensors, &vr, store);
    vr.setPcMicSource([&bridge](double now) { return bridge.pcMic(now); });
    // Hide system's rules: the built-in list is written if the file is missing, an older file gets the newer
    // built-ins (seedOrUpgrade); edits are picked up live
    HideRules hideRules(hideRulesPath(options.configPath));
    {
        std::string error;
        if (!hideRules.seedOrUpgrade(error)) {
            std::fprintf(stderr, "[hide] Couldn't write %s: %s\n", hideRules.path().c_str(), error.c_str());
        }
    }
    bridge.setHideRules(&hideRules);
    bridge.registerSources(scheduler);
    applyLayout(config.layout, scheduler, bridge);  // a widget off in the layout reads nothing
    scheduler.setUpdateInterval(updateIntervalSec(config));  // the sources read every update follow update_interval_ms
    // Every live layout edit (the editor, the Profiles page) is a compare-and-set here
    LayoutAuthority layoutAuthority(
        config, [&watcher](const Config& c, std::string& error) { return watcher.save(c, error); },
        [&](const frame_perf_overlay::Layout& layout) {
            frame_perf_overlay::showLayout(layout, renderer, tray);
            applyLayout(layout, scheduler, bridge);
        });
    // Layout profiles, in profiles/ next to the config file. Read once here; written only on a button press
    const size_t configSlash = watcher.path().find_last_of('/');  // "--config config.json" has no folder: "."
    const std::string configDir = configSlash == std::string::npos ? "." : watcher.path().substr(0, configSlash);
    ProfileStore profiles(configDir + "/profiles");
    {
        std::vector<std::string> warnings;
        profiles.load(warnings);
        for (const std::string& w : warnings) std::fprintf(stderr, "[profiles] %s\n", w.c_str());
        std::fprintf(stderr, "[profiles] %zu profile(s) in %s, active \"%s\"\n", profiles.profiles().size(),
                     profiles.dir().c_str(), config.activeProfile.c_str());
        // A profile from before placement was remembered would never bring the panel back to where it was: the one in
        // use gets the placement it has now, once. Its layout stays as saved
        const Profile* active = profiles.find(config.activeProfile);
        if (active != nullptr && !active->hasPlacement) {
            const Placement placement = placementOf(config);
            const frame_perf_overlay::Layout layout = active->layout;
            const std::string id = active->id, name = active->name;
            std::string error;
            if (profiles.save(id, layout, error, &placement)) {
                std::fprintf(stderr, "[profiles] %s had no placement, it has the current one now\n", name.c_str());
            } else {
                std::fprintf(stderr, "[profiles] Couldn't add the placement to %s: %s\n", name.c_str(), error.c_str());
            }
        }
    }
    ProfilesUiState profilesUi;
    std::string profileStatus;  // the last action's result, shown on the page
    std::string pendingRename;  // the profile SteamVR's keyboard is open for
    /** Rebuilds the Profiles page's state. @return true if it changed (redraw) */
    const auto refreshProfilesUi = [&]() {
        ProfilesUiState next;
        for (const Profile& p : profiles.profiles()) next.items.push_back({p.id, p.name});
        const Profile* active = profiles.find(config.activeProfile);
        next.activeId = active != nullptr ? active->id : std::string();
        const Placement placement = placementOf(config);
        next.unsaved = profiles.unsaved(config.layout, config.activeProfile, &placement);
        next.maxProfiles = ProfileStore::kMaxProfiles;
        next.status = profileStatus;
        const bool same = next.activeId == profilesUi.activeId && next.unsaved == profilesUi.unsaved &&
                          next.status == profilesUi.status && next.items.size() == profilesUi.items.size() &&
                          std::equal(next.items.begin(), next.items.end(), profilesUi.items.begin(),
                                     [](const ProfilesUiState::Item& a, const ProfilesUiState::Item& b) {
                                         return a.id == b.id && a.name == b.name;
                                     });
        if (same) return false;
        next.revision = profilesUi.revision + 1;
        profilesUi = next;
        return true;
    };
    refreshProfilesUi();
    bool profilePlaced = false;  // Use moved the panel in this pass
    /** The Profiles page's buttons (Use, Save, ... on the selected / active profile). Writes only here */
    const auto handleProfileAction = [&](SettingsAction action, const std::string& selectedId) {
        std::string error;
        bool ok = false;
        const Profile* selected = profiles.find(selectedId);
        const std::string selectedName = selected != nullptr ? selected->name : std::string();
        /** The live layout -> target, through the same compare-and-set as an edit */
        const auto setLive = [&](const frame_perf_overlay::Layout& target, const std::string& activeAfter) {
            const std::string before = config.activeProfile;
            config.activeProfile = activeAfter;  // saved with the layout in one write
            const LayoutAuthority::Result r = layoutAuthority.trySetLayout(config.layout.version, target);
            if (!r.applied()) config.activeProfile = before;
            error = r.error;
            return r.applied();
        };
        switch (action) {
            case SettingsAction::ProfileNew: {
                std::string id;
                const Placement placement = placementOf(config);
                if (profiles.create(config.layout, id, error, &placement)) {
                    ok = true;
                    config.activeProfile = id;
                    if (!watcher.save(config, error)) std::fprintf(stderr, "[config] Saving failed: %s\n", error.c_str());
                    settings.selectProfile(id);
                    profileStatus = profileStatusText("saved-as", profiles.find(id)->name, "");
                } else {
                    profileStatus = profileStatusText("new-failed", "", error);
                }
                break;
            }
            case SettingsAction::ProfileUse:
                if (selected == nullptr) break;
                {
                    const Placement before = placementOf(config);
                    if (selected->hasPlacement) applyPlacement(selected->placement, config);
                    ok = setLive(selected->layout, selected->id);  // saves the config, placement included
                    if (!ok) applyPlacement(before, config);
                    else if (selected->hasPlacement) {
                        vr.applyConfig(config);
                        profilePlaced = true;  // ends a drag in progress
                    }
                }
                profileStatus = profileStatusText(ok ? "using" : "use-failed", selectedName, error);
                break;
            case SettingsAction::ProfileSave: {
                const Profile* active = profiles.find(config.activeProfile);
                if (active == nullptr) break;
                const std::string name = active->name;
                const Placement placement = placementOf(config);
                ok = profiles.save(active->id, config.layout, error, &placement);
                profileStatus = profileStatusText(ok ? "saved-to" : "save-failed", name, error);
                break;
            }
            case SettingsAction::ProfileRename:
                if (selected == nullptr) break;
                if (vr.showKeyboard(uiText().profileKeyboard, selectedName,
                                    static_cast<uint32_t>(ProfileStore::kMaxNameBytes), error)) {
                    pendingRename = selected->id;
                    profileStatus.clear();
                    ok = true;
                } else {
                    profileStatus = profileStatusText("keyboard-failed", "", error);
                }
                break;
            case SettingsAction::ProfileDelete:
                if (selected == nullptr) break;
                if (profiles.remove(selectedId, error)) {
                    ok = true;
                    profileStatus = profileStatusText("deleted", selectedName, "");
                    if (config.activeProfile == selectedId) {
                        config.activeProfile.clear();
                        if (!watcher.save(config, error)) std::fprintf(stderr, "[config] Saving failed: %s\n", error.c_str());
                    }
                } else {
                    profileStatus = profileStatusText("delete-failed", selectedName, error);
                }
                break;
            case SettingsAction::ProfileReset:  // saved profiles stay as they are until Save
                ok = setLive(frame_perf_overlay::reduxLayout(), config.activeProfile);
                profileStatus = profileStatusText(ok ? "reset" : "reset-failed", "", error);
                break;
            default: break;
        }
        if (!ok && selected == nullptr && action != SettingsAction::ProfileNew && action != SettingsAction::ProfileSave &&
            action != SettingsAction::ProfileReset) {
            profileStatus = profileStatusText("gone", "", "");
        }
        std::fprintf(stderr, "[profiles] %s\n", profileStatus.c_str());
        return ok;
    };
    std::fprintf(stderr, "[layout] version %u, %zu widget(s) in %zu column(s), panel %dx%d\n", config.layout.version,
                 frame_perf_overlay::enabledWidgets(config.layout).size(), config.layout.columns.size(),
                 renderer.geometry().textureWidth, renderer.geometry().textureHeight);

    // Wait for SteamVR
    std::string lastMessage;
    while (!gStopRequested) {
        std::string message;
        const VrOverlay::ConnectResult result =
            vr.connect(renderer.geometry().textureWidth, renderer.geometry().textureHeight, settings.width(),
                       settings.height(), message);
        if (result == VrOverlay::ConnectResult::Ok) break;
        if (message != lastMessage) {
            if (result == VrOverlay::ConnectResult::NotRunning) {
                std::fprintf(stderr, "[VR] SteamVR isn't running; waiting (retrying every 3 s)\n");
            } else {
                std::fprintf(stderr, "[VR] Connecting failed: %s (retrying in 3 s)\n", message.c_str());
            }
            lastMessage = message;
        }
        const double retryAt = nowSeconds() + 3.0;
        while (!gStopRequested && nowSeconds() < retryAt) {
            waitForWake(retryAt - nowSeconds());
            handleToggleRequest(config, watcher, vr);  // toggles still work while waiting
            if (gDumpRequested) {
                gDumpRequested = 0;
                writeDebugDump(scheduler, store, -1, false, nowSeconds());
            }
        }
    }
    if (gStopRequested) return 0;
    std::fprintf(stderr, "[VR] Connected to SteamVR\n");
    vr.applyConfig(config);
    if (vr.hasSettings()) {
        std::vector<uint8_t> thumbnail;
        renderThumbnail(fonts, kThumbnailSize, thumbnail);
        vr.submitThumbnail(thumbnail.data(), kThumbnailSize);
    }

    double nextPanel = nowSeconds();
    double nextMetricsTick = 0.0;
    double lastVerbose = 0.0;
    bool settingsDirty = true;
    bool settingsVisible = false;
    bool settingsWasVisible = false;
    double lastAutostartRefresh = 0.0;
    double lastPointerEvent = -1e9;  // last dashboard pointer event (poll faster while it's active)
    int activityLevel = -2;          // last HMD activity level we logged (-2 = none yet)
    bool userQuit = false;
    RenderStats renderStats;  // redraw cost, in the debug dump
    unsigned loopCount = 0;  // --verbose: loop iterations since the last log line
    int scrollEventsLogged = 0;  // scroll events logged since the dashboard opened
    VrEvents events;  // the event arrays are reused across loops
    // Voice alerts (redux): a few tiny sysfs files and SteamVR battery % every 1 s while the headset is worn,
    // whether or not the panel shows
    frame_perf_overlay::PowerAlerts powerAlerts;
    frame_perf_overlay::PowerInputReader powerInput;
    frame_perf_overlay::AlertPlayer alertPlayer(paths::dataHome() + "/" + paths::kAppName + "/sounds");
    double nextAlertTick = 0.0;
    bool alertsAwake = false;
    bool wasWorn = true;  // so starting the app is not taken as a wake
    double lastSlept = -1;  // CLOCK_BOOTTIME - CLOCK_MONOTONIC: grows by the time spent in system sleep
    bool sawSteamVrBattery = false;
    DetachedGrab grab;  // the laser holding the pinned panel
    const auto devicePose = [&vr](uint32_t device, vr::HmdMatrix34_t& pose) { return vr.devicePose(device, pose); };
    // After a drag ends, saves where the panel was last shown
    const auto saveReleasedPose = [&]() {
        vr.applyConfig(config);
        std::string error;
        if (!watcher.save(config, error)) std::fprintf(stderr, "[config] Saving failed: %s\n", error.c_str());
        settingsDirty = true;
    };
    // A color or slider being dragged shows at once and is saved when the drag ends, however it ends
    bool dragUnsaved = false;
    const auto saveDrag = [&]() {
        if (!dragUnsaved) return;
        std::string error;
        if (!watcher.save(config, error)) std::fprintf(stderr, "[config] Saving failed: %s\n", error.c_str());
        dragUnsaved = false;
    };
    while (!gStopRequested && !userQuit) {
        ++loopCount;
        bool settingChanged = false;  // a setting changed in this pass ends a drag (the setting wins)
        const double loopStart = nowSeconds();
        // Panel placement and fade (wrist fade, hide when tracking is lost, retry refused calls).
        // Done early if we're awake for something else anyway, to wake less often
        if (loopStart >= vr.nextPlacementAt() - kPlacementCoalesceSec) vr.updatePlacement(config, loopStart);

        // ---- Metrics deadline (2 Hz) ----
        // A toggle (SIGUSR1) is handled on whatever wake it caused: waitForWake() returns at once while the flag
        // is set, so leaving it for the next tick would spin
        settingsDirty |= handleToggleRequest(config, watcher, vr);
        const bool metricsTick = loopStart >= nextMetricsTick;
        if (metricsTick) {
            nextMetricsTick = loopStart + kMetricsTickSec;
            if (watcher.reloadIfChanged(config)) {
                vr.applyConfig(config);
                scheduler.setUpdateInterval(updateIntervalSec(config));
                nextPanel = std::min(nextPanel, loopStart);  // a new interval (or anything else) shows at once
                loadFonts(fonts, config);
                renderer.invalidateStatic();  // the fonts may have changed
                tray.invalidateStatic();
                // A hand-edited layout takes effect at once (widgets off stop their sources)
                if (frame_perf_overlay::showLayout(config.layout, renderer, tray)) {
                    applyLayout(config.layout, scheduler, bridge);
                    std::fprintf(stderr, "[layout] reloaded: version %u, %zu widget(s), panel %dx%d\n",
                                 config.layout.version, frame_perf_overlay::enabledWidgets(config.layout).size(),
                                 renderer.geometry().textureWidth, renderer.geometry().textureHeight);
                }
                settingsDirty = true;
            }
            // Update check: only goes to GitHub when the script's cache has expired
            updater.tick(config.updateCheck);
            if (updater.revision() != lastUpdaterRevision) {
                lastUpdaterRevision = updater.revision();
                settingsDirty = true;
            }
        }
        // ---- Input deadline: dashboard events only while the tab is visible; SteamVR events on the tick ----
        if (metricsTick || settingsVisible || vr.panelInteractive()) {
            vr.pollEvents(events, metricsTick || vr.panelInteractive());
        } else {
            events.clear();
        }
        // SteamVR itself quitting (VREvent_Quit) exits with 0. Close on the dashboard icon (VREvent_OverlayClosed)
        // is the user quitting, like Quit on the tab: exit code 3, so systemd doesn't restart us
        if (events.quit) break;
        // General's App row at once, but only while it's wanted (General on the panel, someone looking)
        if (events.sceneAppChanged) scheduler.requestRead(frame_perf_overlay::SourceId::SceneApp);
        // The keyboard opened by Rename on the Profiles page
        if (events.keyboardDone && !pendingRename.empty()) {
            std::string error;
            const std::string id = pendingRename;
            pendingRename.clear();
            profileStatus = profiles.rename(id, events.keyboardText, error)
                                ? profileStatusText("renamed", profiles.find(id)->name, "")
                                : profileStatusText("rename-failed", "", error);
            std::fprintf(stderr, "[profiles] %s\n", profileStatus.c_str());
            settingsDirty |= refreshProfilesUi();
        }
        if (events.keyboardClosed) pendingRename.clear();
        if (events.closeRequested) {
            std::fprintf(stderr, "[VR] Closed from the dashboard; exiting\n");
            userQuit = true;
            break;
        }
        if (metricsTick && !vr.steamVrAlive()) {
            std::fprintf(stderr, "[VR] vrserver is gone; exiting\n");
            break;
        }

        // Pointer on the dashboard tab
        if (!events.pointer.empty()) {
            lastPointerEvent = loopStart;
            // A press works on the layout as it is now (a file reload may have changed it)
            settingsDirty |= settings.syncLayout(config.layout);
        }
        for (const PointerInput& input : events.pointer) {
            switch (input.type) {
                case PointerInput::Type::Move: {
                    settingsDirty |= settings.pointerMove(input.x, input.y);
                    const SettingsAction drag = settings.takeDrag();
                    if (drag != SettingsAction::None) {
                        if (handleSettingsAction(drag, config, watcher, vr, settings.angleStepDeg(), false)) {
                            settingChanged = dragUnsaved = true;
                        }
                        settingsDirty = true;
                    }
                    break;
                }
                case PointerInput::Type::Scroll: {
                    const bool scrolled = settings.scroll(input.scrollDy);
                    settingsDirty |= scrolled;
                    if (scrollEventsLogged < 3) {  // the first few per dashboard open: sign and speed in the journal
                        ++scrollEventsLogged;
                        std::fprintf(stderr, "[editor] scroll event ydelta %+.3f -> %s (lanes offset %.0f px)\n",
                                     input.scrollDy, scrolled ? "scrolled" : "nothing to scroll",
                                     settings.editor().scrollY());
                    }
                    break;
                }
                case PointerInput::Type::Down: {
                    // The two-tap rule needs "unsaved" as of now, not as of the last draw
                    const Placement placement = placementOf(config);
                    settings.setProfilesUnsaved(profiles.unsaved(config.layout, config.activeProfile, &placement));
                    const SettingsAction action = settings.pointerDown(input.x, input.y, nowSeconds());
                    if (action == SettingsAction::Quit) {
                        std::fprintf(stderr, "[VR] Quit on the dashboard tab; exiting\n");
                        userQuit = true;
                    } else if (action == SettingsAction::AutostartOn || action == SettingsAction::AutostartOff) {
                        // Only starts systemctl --user enable / disable in a child (doesn't wait for it)
                        autostart.request(action == SettingsAction::AutostartOn);
                    } else if (action >= SettingsAction::AlertTestHeadset && action <= SettingsAction::AlertTestCountdown) {
                        using frame_perf_overlay::AlertSound;
                        static const AlertSound kTest[] = {AlertSound::FrameBattery20, AlertSound::ControllerBattery20,
                                                           AlertSound::ChargerDisconnected, AlertSound::ThermalLimit,
                                                           AlertSound::WeakCharger, AlertSound::ChargerUnstable,
                                                           AlertSound::TimerDone};
                        AlertSound test = kTest[static_cast<int>(action) - static_cast<int>(SettingsAction::AlertTestHeadset)];
                        if (action == SettingsAction::AlertTestControllers) {
                            test = frame_perf_overlay::controllerTestSound(
                                config.controllerNimh, config.alertControllerBattery && config.alertControllerBatteryLowOnly);
                        }
                        alertPlayer.play(test, alertVolume(config, frame_perf_overlay::alertKind(test)));
                    } else if (action == SettingsAction::UpdateCheckNow) {
                        updater.checkNow();  // works even with update_check off
                    } else if (action == SettingsAction::UpdateConfirmYes || action == SettingsAction::UpdateRetry) {
                        updater.install();  // returns at once; progress comes from the state file
                    } else if (action == SettingsAction::UpdateDismiss) {
                        updater.dismiss();
                    } else if (action >= SettingsAction::ProfileNew && action <= SettingsAction::ProfileReset) {
                        handleProfileAction(action, settings.selectedProfileId());
                        settingChanged |= profilePlaced;
                        profilePlaced = false;
                        refreshProfilesUi();
                        nextPanel = std::min(nextPanel, nowSeconds());  // a new layout shows on the panel now
                    } else {
                        settingChanged |= handleSettingsAction(action, config, watcher, vr, settings.angleStepDeg());
                    }
                    settingsDirty = true;
                    break;
                }
                case PointerInput::Type::Up: settingsDirty |= settings.pointerUp(input.x, input.y); break;
                case PointerInput::Type::Leave: settingsDirty |= settings.pointerLeave(); break;
            }
            // A color shows at once, and is saved when the pointer lets go
            int which = 0;
            unsigned rgb = 0;
            if (settings.takeColor(which, rgb)) {
                (which == 0 ? config.colorCpu : which == 1 ? config.colorGpu : which == 2 ? config.colorFrame : config.colorBall) = rgb;
                vr.applyConfig(config);
                dragUnsaved = settingsDirty = true;
                nextPanel = std::min(nextPanel, nowSeconds());
            }
            if (!settings.holding()) saveDrag();
            // An editor drop / palette / settings change goes through the compare-and-set
            uint32_t base = 0;
            frame_perf_overlay::Layout edited;
            if (settings.takeLayoutCommit(base, edited)) {
                const LayoutAuthority::Result r = layoutAuthority.trySetLayout(base, edited);
                settings.layoutCommitResult(r.applied() ? LayoutEditor::CommitOutcome::Applied
                                            : r.outcome == LayoutAuthority::Outcome::Stale
                                                ? LayoutEditor::CommitOutcome::Stale
                                                : LayoutEditor::CommitOutcome::Failed);
                std::fprintf(stderr, "[editor] layout edit on version %u: %s (now version %u)%s%s\n", base,
                             r.applied() ? "applied" : (r.outcome == LayoutAuthority::Outcome::Stale ? "stale" : "save failed"),
                             r.version, r.error.empty() ? "" : ": ", r.error.c_str());
                if (r.applied()) nextPanel = std::min(nextPanel, nowSeconds());  // show it on the panel now
                settingsDirty = true;
            }
        }
        if (userQuit) break;

        // ---- Room pin: press on the panel = grab; it follows the laser until release ----
        const bool wasGrabbing = grab.active();
        const uint32_t laserDevice = wasGrabbing ? vr.dashboardLaserDevice() : vr::k_unTrackedDeviceIndexInvalid;
        const GrabStep step = stepGrab(grab, events.grab, events.dashboardClosed || settingChanged,
                                       vr.panelInteractive() && config.attachment == Attachment::Detached, devicePose,
                                       config.detachedPose, laserDevice);  // in memory; saved on release
        if (!wasGrabbing && grab.active()) std::fprintf(stderr, "[room] grabbed with device %u\n", grab.device());
        if (events.dashboardClosed) vr.setPanelInteractive(false);
        if (step.released) saveReleasedPose();
        if (step.moved && config.attachment == Attachment::Detached) vr.setDetachedTransform(config.detachedPose);

        if (metricsTick) {
            settingsDirty |= settings.tick(loopStart);  // "press again to quit" expiry
            settingsDirty |= autostart.poll();          // reap systemctl if it finished
            // Whether the tab is actually visible (the dashboard being open isn't enough)
            const SettingsVisibility visibility = vr.settingsVisibility();
            const bool nowVisible = visibility.visible() || options.forceSettingsVisible;
            if (nowVisible != settingsVisible) {
                std::fprintf(stderr, "[dashboard] Tab %s (dashboard %s, tab %s, overlay %s%s)\n",
                             nowVisible ? "visible: polling the pointer every 100 ms (50 ms while active)" : "hidden",
                             visibility.dashboardVisible ? "open" : "closed",
                             visibility.activeTab ? "selected" : "not selected",
                             visibility.overlayVisible ? "visible" : "hidden",
                             options.forceSettingsVisible ? ", --force-settings-visible" : "");
            }
            if (settingsVisible && !nowVisible) {
                settingsDirty |= settings.pointerLeave();  // cancel an editor drag
                saveDrag();  // the tab closed in the middle of a drag
            }
            settingsVisible = nowVisible;
            if (!visibility.dashboardVisible) scrollEventsLogged = 0;
            // The pinned panel takes the laser only while the dashboard is open (never game input)
            const bool detached = config.attachment == Attachment::Detached;
            if (detached && !config.detachedPose.valid && applyDetachedAction(SettingsAction::None, config, vr)) {
                saveReleasedPose();  // first time in the room: put it in front once the headset is tracked
            }
            const bool interactive = visibility.dashboardVisible && detached && config.visible && config.detachedPose.valid;
            if (!interactive && grab.active()) {
                grab.end();
                saveReleasedPose();
            }
            vr.setPanelInteractive(interactive);
            // The Profiles page ("unsaved changes" after any edit)
            settingsDirty |= refreshProfilesUi();

            // "Someone looking": recomputes the reference counts whenever a signal changes
            const int level = vr.hmdActivityLevel();
            if (level != activityLevel) {
                std::fprintf(stderr, "[demand] HMD activity level %d (%s)\n", level, activityName(level));
                activityLevel = level;
            }
            // Shown = what the overlay really shows: off when hidden, and also while the wrist fade or lost tracking
            // hides it (placement keeps running, so it shows again by itself)
            const bool panelShown = vr.panelShown();
            frame_perf_overlay::DemandInputs demand;
            demand.hudShown = panelShown;
            demand.hmdInUse = hmdInUse(level);
            // Redraws start again (shown again, or the headset back from standby): fresh pixels now, not at the old
            // deadline
            const bool drawing = demand.hudShown && demand.hmdInUse;
            if (drawing && !(scheduler.demand().hudShown && scheduler.demand().hmdInUse)) {
                nextPanel = std::min(nextPanel, loopStart);
            }
            demand.editorOpen = settingsVisible;
            demand.backgroundGraphs = config.backgroundGraphs;
            if (frame_perf_overlay::recordingInBackground(demand) !=
                frame_perf_overlay::recordingInBackground(scheduler.demand())) {
                std::fprintf(stderr, "[demand] %s\n", frame_perf_overlay::recordingInBackground(demand)
                                                          ? "Recording the frame-time graphs in the background"
                                                          : "Background graph recording stopped");
            }
            if (someoneLooking(demand) != someoneLooking(scheduler.demand())) {
                std::fprintf(stderr, "[demand] %s\n", someoneLooking(demand)
                                                          ? "Someone is looking: reading sources"
                                                          : "Nobody is looking: all sources paused");
            }
            scheduler.setDemand(demand);
        }
        // Dashboard tab: draw only while visible and only when something changed
        if (metricsTick && settingsVisible) {
            // Re-read the autostart state when the tab appears and every few seconds (catches outside changes)
            const double t = nowSeconds();
            if (!settingsWasVisible || t - lastAutostartRefresh >= kAutostartRefreshSec) {
                lastAutostartRefresh = t;
                if (autostart.refresh()) {
                    const AutostartStatus::State autostartState = autostart.status().state;
                    std::fprintf(stderr, "[autostart] State changed: %s\n",
                                 autostartState == AutostartStatus::State::Enabled
                                     ? "enabled"
                                     : (autostartState == AutostartStatus::State::Disabled ? "disabled"
                                                                                           : "not installed"));
                    settingsDirty = true;
                }
            }
        }
        // A layout changed elsewhere (a file reload, a profile) redraws the open tab at once, and cancels an editor
        // drag made on the old version
        if (settingsVisible) settingsDirty |= settings.syncLayout(config.layout);
        if (settingsVisible && (settingsDirty || !settingsWasVisible)) {
            settings.render(config, autostart.status(), updater.status(), profilesUi);
            vr.submitSettings(settings.toRgba().data());
            settingsDirty = false;
        }
        settingsWasVisible = settingsVisible;

        // ---- Sources: only the due ones, and only while someone is looking ----
        const double c0 = cpuSeconds();
        scheduler.runDue(nowSeconds());
        const double c1 = cpuSeconds();

        // ---- Panel redraw (2 Hz at most). Only while it's shown and the headset is in use: nobody sees it
        // otherwise. The texture is converted and uploaded only when a pixel changed ----
        double now = nowSeconds();
        const double panelInterval = updateIntervalSec(config);
        if (now >= nextPanel) {
            if (scheduler.demand().hudShown && scheduler.demand().hmdInUse) {
                const double c2 = cpuSeconds();
                const double w2 = nowSeconds();
                const bool changed = renderer.render(widgetContext(config, store, now, bridge));
                if (tray.render(widgetContext(config, store, now, bridge))) ++trayVersion;
                const double c3 = cpuSeconds();
                const double w3 = nowSeconds();
                bool sent = false;
                if (changed) {
                    const frame_perf_overlay::GridGeometry& g = renderer.geometry();
                    sent = vr.submitPanel(renderer.pixels(), g.textureWidth, g.textureHeight, g.columns);
                }
                const double c5 = cpuSeconds();
                renderStats.add((w3 - w2) * 1e3, (c3 - c2) * 1e3, (c5 - c3) * 1e3, changed, renderer.lastRedrawn());
                if (options.verbose && now - lastVerbose >= 2.0) {
                    lastVerbose = now;
                    std::fprintf(stderr,
                                 "[values] loops %u | dashboard %s tab %s | %s | CPU ms: sources %.2f render %.2f "
                                 "convert+submit %.2f\n",
                                 loopCount, vr.dashboardOpen() ? "open" : "closed", settingsVisible ? "visible" : "hidden",
                                 changed ? (sent ? "uploaded" : "upload failed") : "unchanged, not uploaded",
                                 (c1 - c0) * 1e3, (c3 - c2) * 1e3, (c5 - c3) * 1e3);
                    loopCount = 0;
                }
            }
            else if (frame_perf_overlay::recordingInBackground(scheduler.demand())) {
                // Hidden but worn: the graphs keep filling, nothing is drawn or uploaded
                renderer.recordHistory(widgetContext(config, store, now, bridge));
                tray.recordHistory(widgetContext(config, store, now, bridge));
            }
            // Next redraw (don't try to catch up after a delay)
            nextPanel += panelInterval;
            if (nextPanel < now) nextPanel = now;
        }

        if (gDumpRequested) {
            gDumpRequested = 0;
            writeDebugDump(scheduler, store, activityLevel, settingsVisible, nowSeconds(),
                           renderStats.text(renderer.geometry()));
        }

        // ---- Voice alerts (redux) ----
        bridge.setPcHelperWarning(config.pcHelperWarning);
        // In standby only the charger is still watched, so plugging, unplugging and a connection that keeps
        // dropping are heard with the headset off. Battery, controller and heat alerts wait until it's worn
        const bool worn = hmdInUse(activityLevel);
        // Waking from standby: the charger input can drop and return for a moment, so charger alerts wait
        if (worn && !wasWorn) powerAlerts.wake(nowSeconds());
        {
            // Back from system sleep: the boot clock ran on while the monotonic one stood still. The charger
            // input dropped while it slept, so hold the charger alerts (before this second's reading)
            timespec mono{}, boot{};
            clock_gettime(CLOCK_MONOTONIC, &mono);
            clock_gettime(CLOCK_BOOTTIME, &boot);
            const double slept = (boot.tv_sec - mono.tv_sec) + (boot.tv_nsec - mono.tv_nsec) / 1e9;
            if (lastSlept >= 0 && slept - lastSlept > 1.0) {
                std::fprintf(stderr, "[alerts] Back from sleep (%.0f s): charger alerts wait\n", slept - lastSlept);
                powerAlerts.resumed(nowSeconds());
                bridge.noteSleep(nowSeconds(), slept - lastSlept);
            }
            lastSlept = slept;
        }
        wasWorn = worn;
        // Also with every switch off while worn: the panel shows the NiMH segments and the charger's yellow from here
        const bool watching =
            frame_perf_overlay::watchReadings(worn, config.alertCharger || config.alertUnstableCharger);
        if (watching) {
            // Nobody watched the charger until now, so it may have changed: its state is learned again silently
            if (!alertsAwake) powerAlerts.resetPower();
            alertsAwake = true;
            const double t = nowSeconds();
            if (t >= nextAlertTick) {
                nextAlertTick = t + 1.0;
                frame_perf_overlay::PowerReading reading;
                reading.inputPowered = powerInput.inputPowered();
                reading.chargerId = powerInput.chargerId();
                // The rest stays unknown in standby, which leaves those alerts as they were
                if (worn) {
                    // SteamVR's %, as the panel shows. The kernel's reads several points lower, so it is used only
                    // if SteamVR never gave one: switching between them would look like a sudden drop
                    const ControllerStatus controllers = vr.readControllers();
                    const double steamVr = controllers.hmdPct;
                    if (!std::isnan(steamVr)) sawSteamVrBattery = true;
                    reading.batteryPct = sawSteamVrBattery ? steamVr : powerInput.kernelBatteryPct();
                    if (controllers.left.present) reading.leftPct = controllers.left.pct;
                    if (controllers.right.present) reading.rightPct = controllers.right.pct;
                    reading.controllerNimh = config.controllerNimh;
                    reading.throttled = powerInput.throttled();
                    reading.chargeNowMah = powerInput.chargeNowMah();
                }
                if (!reading.chargerId.empty() && reading.chargerId != powerAlerts.chargerId()) {
                    std::fprintf(stderr, "[alerts] Charger %s\n", reading.chargerId.c_str());
                }
                // Every alert is decided; only the switched-on ones are spoken
                for (frame_perf_overlay::AlertSound s : powerAlerts.update(reading, t)) {
                    if (alertSpoken(config, s)) alertPlayer.play(s, alertVolume(config, frame_perf_overlay::alertKind(s)));
                }
                gNimhBars[0] = powerAlerts.leftNimhBars();
                gNimhBars[1] = powerAlerts.rightNimhBars();
                // The charger tile's yellow: decided here every second, looked at or not
                store.setEnum(frame_perf_overlay::metric::kBatteryChargerShort, powerAlerts.chargerShort() ? 1 : 0, t);
            }
        } else {
            alertsAwake = false;
        }
        alertPlayer.tick();

        // The tools, the pop-outs and the touch ball
        {
            auto read = [&](uint16_t id) {
                const frame_perf_overlay::MetricValue* v = store.get(id);
                return v != nullptr && v->ok;
            };
            namespace metric = frame_perf_overlay::metric;
            auto set = [&](uint16_t id) { return store.intOr(id, 0) != 0; };
            const bool noHelper = set(metric::kPcHelperMissing);
            vr.setPcStreaming(read(metric::kPcCpuPct) || read(metric::kPcGpuPct) || read(metric::kPcFps) ||
                              set(metric::kPcHeld) || noHelper, noHelper, set(metric::kPcGameOn));
            vr.addPcFrames(bridge.takePcFrames(), bridge.pcSendsFrames(), nowSeconds());
            vr.setPcTop(bridge.pcTop());
            const auto hasGameMic = [](const std::vector<frame_perf_overlay::WidgetInstance>& widgets) {
                return std::any_of(widgets.begin(), widgets.end(), [](const frame_perf_overlay::WidgetInstance& w) {
                    return w.type == frame_perf_overlay::WidgetType::MicGame;
                });
            };
            bool placed = hasGameMic(config.layout.hidden);
            for (const auto& column : config.layout.columns) placed = placed || hasGameMic(column.widgets);
            vr.setGameMicPlaced(placed);
            gGameMicIdle = vr.gameMicIdle();
        }
        vr.setArrangement(renderer.geometry(), tray.geometry(), tray.surface(), trayVersion);
        {
            const auto* h = renderer.history(frame_perf_overlay::WidgetType::FramePerf);
            const auto* pcH = renderer.history(frame_perf_overlay::WidgetType::PcPerf);
            const auto* st = renderer.history(frame_perf_overlay::WidgetType::Streaming);
            vr.setStreamGraphs(st ? &st->a : nullptr, st ? &st->b : nullptr);
            vr.setGraphs(h ? &h->c : nullptr, h ? &h->d : nullptr, pcH ? &pcH->a : nullptr, pcH ? &pcH->b : nullptr, nowSeconds(),
                         config.thresholds);
        }
        {
            namespace metric = frame_perf_overlay::metric;
            vr.recordPopData(hmdInUse(activityLevel), nowSeconds(),
                             store.f32Or(metric::kNetDongleBase + metric::kNetAdapterSignalDbm, NAN),
                             store.f32Or(metric::kNetHomeBase + metric::kNetAdapterSignalDbm, NAN));
        }
        const double nextTouch = vr.updateTouch(config, hmdInUse(activityLevel), nowSeconds());
        if (vr.takeTimerEnded() && config.alertCountdown) {
            alertPlayer.play(frame_perf_overlay::AlertSound::TimerDone, config.alertCountdownVolume);
        }

        // ---- Sleep until the earliest deadline ----
        now = nowSeconds();
        double wakeAt = std::min(nextMetricsTick, scheduler.nextDue(now));
        // No redraws while it's hidden; the panel tick still runs while recording the graphs in the background
        if (scheduler.demand().hudShown || frame_perf_overlay::recordingInBackground(scheduler.demand())) {
            wakeAt = std::min(wakeAt, nextPanel);
        }
        if (settingsVisible) {
            const double pollSec =
                now - lastPointerEvent < kSettingsActiveHoldSec ? kSettingsPollSec : kSettingsIdlePollSec;
            wakeAt = std::min(wakeAt, now + pollSec);
        }
        if (vr.panelInteractive()) wakeAt = std::min(wakeAt, now + (grab.active() ? kGrabPollSec : kSettingsPollSec));
        wakeAt = std::min(wakeAt, vr.nextPlacementAt());  // +infinity when no placement check is planned
        if (watching) wakeAt = std::min(wakeAt, nextAlertTick);
        wakeAt = std::min(wakeAt, nextTouch);
        waitForWake(wakeAt - now);
    }

    saveDrag();  // the app ends in the middle of a drag
    // Same cleanup for SIGTERM / SIGINT, SteamVR quitting, vrserver vanishing, and Quit
    vr.shutdown();
    std::fprintf(stderr, "[VR] Shut down\n");
    if (lockFd >= 0) ::close(lockFd);
    // A user quit gets the exit code systemd's RestartPreventExitStatus= keeps from restarting
    return userQuit ? kExitCodeUserQuit : 0;
}

}  // namespace

int main(int argc, char** argv) {
    // Line-buffer stderr so each line reaches the journal at once
    std::setvbuf(stderr, nullptr, _IOLBF, 0);
    installSignalHandlers();

    Options options;
    if (!parseOptions(argc, argv, options)) {
        printUsage();
        return 2;
    }
    switch (options.mode) {
        case Options::Mode::Help: printUsage(); return 0;
        case Options::Mode::Version: std::printf("fp-redux %s\n", FRAME_PERF_OVERLAY_VERSION); return 0;
        case Options::Mode::ContrastReport: return printContrastReport();
        case Options::Mode::Print: return runPrint(options);
        case Options::Mode::DumpPng: return runDumpPng(options);
        case Options::Mode::DumpSettingsPng: return runDumpSettingsPng(options);
        case Options::Mode::DumpFrameTimings: return runDumpFrameTimings(options);
        case Options::Mode::DebugDump: return runDebugDump();
        case Options::Mode::DumpMetrics:
            options.dumpMetrics.count = options.printCount;
            return runDumpMetrics(options.dumpMetrics, gStopRequested);
        case Options::Mode::Overlay: break;
    }
    return runOverlay(options);
}
