// frame-perf-redux PC helper. While the Frame streams from this PC's SteamVR, it sends the headset the PC's side
// twice a second over UDP: CPU / GPU load and temperature, VRAM and RAM, the game's fps, reprojection and frame
// times, and the stream delay with its breakdown. The headset shows them in its PC lanes (headset/pc_link.cpp)
// and hides them when nothing arrives.
//
// It lives in the tray with a window in the panel's look (ui.cpp). "Start with SteamVR" registers a vrmanifest
// with autolaunch, so SteamVR starts it (with --steamvr: tray only) and it quits when SteamVR does.
//
// The stream delay comes from frame-perf-hud's read-only vrserver reader (MIT, finaea), with small changes
// (patched/service.cpp, patched/reader.cpp).
//
// Usage: fpr-helper [--to HOST] [--tray] [--steamvr]
#include "redux_hook.h"
#include "service.h"
#include "stream_metrics.h"
#include "openvr.h"
#include "ui.h"
#include "headset_address.h"
#include "frame_feed.h"
#include "game_gpu.h"
#include "top_procs.h"
#include "default_mic.h"
#include "mic_guard.h"
#include "mic_levels.h"
#include "game_clock.h"
#include "installer.h"
#include "log.h"
#include "cpu_name.h"
#include "settings.h"
#include "version.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windowsx.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <commctrl.h>
#include <pdh.h>
#include <winhttp.h>
#include <pdhmsg.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kPort = 27871;
constexpr const char* kAppKey = "frame-perf-redux.pc-helper";
std::atomic<bool> gStop{false};

// "Start with SteamVR": -1 nothing to do, 0 / 1 apply on the next OpenVR sample (SteamVR must be running)
std::atomic<int> gAutostartApply{-1};
std::atomic<bool> gAutostartPending{false};
std::string gManifestPath;  // UTF-8, absolute

void applyAutostart(redux::GetInterface getInterface) {
    const int want = gAutostartApply.exchange(-1);
    if (want < 0) return;
    int error = 0;
    auto* apps = static_cast<vr::IVRApplications*>(getInterface(vr::IVRApplications_Version, &error));
    if (apps == nullptr) {
        gAutostartApply = want;  // try again next sample
        return;
    }
    static bool added = false;  // once per run, so a moved install registers its new path
    static int tries = 0;
    if (want == 1 && !added) {
        apps->AddApplicationManifest(gManifestPath.c_str(), false);
        added = true;
    }
    if (want == 0 && !apps->IsApplicationInstalled(kAppKey)) {
        gAutostartPending = false;
        return;
    }
    // SteamVR takes a moment to list a newly added manifest: retry on the next samples (about 20 s)
    if (apps->SetApplicationAutoLaunch(kAppKey, want == 1) != vr::VRApplicationError_None && ++tries < 40) {
        gAutostartApply = want;
        return;
    }
    tries = 0;
    gAutostartPending = false;
}

double nowSec() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ---------- game side (OpenVR, on the streaming service's thread) ----------

struct GameSide {
    bool connected = false;
    double at = -1;  // when last sampled
    double fps = NAN, hz = NAN, cpuMaxMs = NAN, gpuMaxMs = NAN, reprojPct = NAN;
    int64_t dropped = -1;
    bool droppedRecent = false;
    double ranSec = NAN;  // how long the game has been running
    std::string name;  // the game's title, whole (the streaming reader's copy is cut to 31 bytes)
    bool scene = false;  // a game (scene app) is running; without one the game numbers stay empty
    // Render resolution per eye with SteamVR's % and the game's own % applied; steamvrPct -1 = Auto
    double renderW = NAN, renderH = NAN, steamvrPct = NAN, gamePct = NAN;
    double autoPct = NAN;  // what SteamVR's Auto comes to, % (steamvrPct is -1 then)
};
std::mutex gGameMutex;
GameSide gGame;

// Session totals per scene process (like the headset's Overview)
uint32_t gSessionPid = 0;
std::atomic<uint32_t> gScenePid{0};  ///< the running game, for the microphone's level
uint64_t gLastDropped = 0;
redux::GameClock gGameClock;
uint32_t gLastFrameIndex = 0;
redux::FrameFeed gFrames;  // guarded by gGameMutex
// A game SteamVR has no GPU time of: its process, and its time per frame from the card's load (NAN = none)
std::atomic<uint32_t> gGpuLoadPid{0};
std::atomic<double> gGameGpuMs{NAN};
redux::GpuStamps gStamps;      // streaming thread only
redux::MissedFrames gMissed;   // streaming thread only

void takeFrameRecords(const unsigned char* records, size_t count, size_t stride, double) {
    gStamps.take(records, count, stride, redux::g_recordColumns);
}

void sampleGame(redux::GetInterface getInterface, double now) {
    applyAutostart(getInterface);
    int error = 0;
    auto* compositor = static_cast<vr::IVRCompositor*>(getInterface(vr::IVRCompositor_Version, &error));
    auto* system = static_cast<vr::IVRSystem*>(getInterface(vr::IVRSystem_Version, &error));
    GameSide g;
    g.connected = compositor != nullptr;
    g.at = now;
    if (compositor == nullptr) {
        gGpuLoadPid = 0;
        gScenePid = 0;
        std::lock_guard<std::mutex> lock(gGameMutex);
        gGame = g;
        gFrames.reset();
        return;
    }
    // Is a game running? SteamVR keeps the last game's totals (and pid) after it quits, so ask for the
    // current scene process instead of trusting those
    auto* apps = static_cast<vr::IVRApplications*>(getInterface(vr::IVRApplications_Version, &error));
    const uint32_t scenePid = apps != nullptr ? apps->GetCurrentSceneProcessId() : 0;
    g.scene = scenePid != 0;
    gScenePid = scenePid;
    const double ran = gGameClock.update(scenePid, redux::awakeSec(), redux::processAge);
    if (g.scene) g.ranSec = ran;
    if (system != nullptr)
        g.hz = system->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_DisplayFrequency_Float);

    if (!g.scene) {
        gGpuLoadPid = 0;
        gStamps.reset();
        gMissed.reset();
        gSessionPid = 0;
        gLastFrameIndex = 0;
        std::lock_guard<std::mutex> lock(gGameMutex);
        gGame = g;
        gFrames.reset();
        return;
    }

    char appKey[vr::k_unMaxApplicationKeyLength] = {};
    if (apps->GetApplicationKeyByProcessId(scenePid, appKey, sizeof(appKey)) == vr::VRApplicationError_None) {
        char title[512] = {};
        vr::EVRApplicationError ae = vr::VRApplicationError_None;
        apps->GetApplicationPropertyString(appKey, vr::VRApplicationProperty_Name_String, title, sizeof(title), &ae);
        if (ae == vr::VRApplicationError_None) g.name = title;
    }

    // Render resolution: this background process gets SteamVR's size with only its own % applied; the game's
    // "resolutionScale" (a % of pixels) is read from its settings section and applied per axis
    auto* settings = static_cast<vr::IVRSettings*>(getInterface(vr::IVRSettings_Version, &error));
    if (system != nullptr && settings != nullptr) {
        uint32_t w = 0, h = 0;
        system->GetRecommendedRenderTargetSize(&w, &h);
        if (w > 0 && h > 0) {
            vr::EVRSettingsError se = vr::VRSettingsError_None;
            const bool manual = settings->GetBool(vr::k_pch_SteamVR_Section, "supersampleManualOverride", &se);
            const bool manualOk = se == vr::VRSettingsError_None;
            const float scale = settings->GetFloat(vr::k_pch_SteamVR_Section, "supersampleScale", &se);
            g.steamvrPct = manualOk && manual && se == vr::VRSettingsError_None && scale > 0 ? scale * 100.0 : -1.0;
            // Auto follows SteamVR's own measurement of the graphics card
            const float measured = settings->GetFloat("GpuSpeed", "gpuSpeedRenderTargetScale", &se);
            if (g.steamvrPct < 0 && se == vr::VRSettingsError_None && measured > 0) g.autoPct = measured * 100.0;
            g.gamePct = 100;
            if (appKey[0] != '\0') {
                const float pct = settings->GetFloat(appKey, "resolutionScale", &se);
                if (se == vr::VRSettingsError_None && pct > 0) g.gamePct = pct;
            }
            const double axis = std::sqrt(g.gamePct / 100.0);  // SteamVR's % counts pixels
            g.renderW = std::round(w * axis);
            g.renderH = std::round(h * axis);
        }
    }

    // Frame times and fps: the same method as the headset (newest timings, the last second for fps)
    static vr::Compositor_FrameTiming timings[256];
    std::memset(timings, 0, sizeof(timings));
    timings[0].m_nSize = sizeof(vr::Compositor_FrameTiming);
    const uint32_t count = compositor->GetFrameTimings(timings, 256);
    double cpuMax = 0, gpuMax = 0;
    int fresh = 0;
    // Judged over the whole history: a frame or two without GPU time (loading) is not a game without one
    const bool noGpu = redux::gameGpuMissing(timings, count);
    gGpuLoadPid = noGpu ? scenePid : 0;
    const double gameGpu = noGpu ? gGameGpuMs.load() : 0;
    // The benchmark's frames keep the last known time over a moment without one, such as a stall
    static uint32_t knownPid = 0;
    static double knownGpu = NAN;
    if (scenePid != knownPid) knownPid = scenePid, knownGpu = NAN;
    if (noGpu && std::isfinite(gameGpu)) knownGpu = gameGpu;
    const double latestDone = gStamps.drain();
    uint32_t newest = gLastFrameIndex;
    for (uint32_t k = 0; k < count; ++k) {
        const auto& t = timings[k];
        if (gLastFrameIndex != 0 && t.m_nFrameIndex <= gLastFrameIndex) continue;
        const double appCpu = std::max(0.0, static_cast<double>(t.m_flNewFrameReadyMs - t.m_flNewPosesReadyMs));
        cpuMax = std::max(cpuMax, appCpu + t.m_flCompositorRenderCpuMs);
        gpuMax = std::max(gpuMax, static_cast<double>(t.m_flTotalRenderGpuMs));
        newest = std::max(newest, t.m_nFrameIndex);
        ++fresh;
    }
    gLastFrameIndex = newest;
    if (fresh > 0) {
        g.cpuMaxMs = cpuMax;
        g.gpuMaxMs = noGpu ? std::max(gpuMax + gameGpu, std::isfinite(gameGpu) ? latestDone : 0.0) : gpuMax;
        if (noGpu && !std::isfinite(gameGpu)) g.gpuMaxMs = NAN;  // better none than the compositor's alone
    }
    if (count >= 3) {
        const uint32_t last = count - 2;
        const double end = timings[last].m_flSystemTimeInSeconds;
        int shown = 0;
        double first = end;
        for (int k = static_cast<int>(last); k >= 0; --k) {
            const auto& t = timings[k];
            if (t.m_flSystemTimeInSeconds <= end - 1.0) break;
            if (t.m_nNumFramePresents == 0) continue;
            ++shown;
            first = t.m_flSystemTimeInSeconds;
        }
        g.fps = (shown < 2 || end <= first) ? shown : (shown - 1) / (end - first);
        if (fresh == 0) g.fps = 0;  // nothing new since the last sample: the game is stalled
    }

    if (scenePid != gSessionPid) gMissed.reset();
    const bool counting = gMissed.started();
    // Worn, the headset reports 1 or 2 (in use). 0 comes a few seconds before standby
    const int activity = system != nullptr ? system->GetTrackedDeviceActivityLevel(vr::k_unTrackedDeviceIndex_Hmd) : 1;
    const bool worn = activity == vr::k_EDeviceActivityLevel_UserInteraction ||
                      activity == vr::k_EDeviceActivityLevel_UserInteraction_Timeout;
    gMissed.take(timings, count, g.hz, !worn || compositor->IsCurrentSceneFocusAppLoading());

    // Reprojected and dropped over the game's session (startup and loading left out, standby too for dropped)
    vr::Compositor_CumulativeStats s{};
    compositor->GetCumulativeStats(&s, sizeof(s));
    const auto minus = [](uint64_t total, uint64_t a, uint64_t b) { return total > a + b ? total - a - b : 0; };
    if (s.m_nPid != 0 && s.m_nPid == scenePid) {
        const uint64_t presents = minus(s.m_nNumFramePresents, s.m_nNumFramePresentsOnStartup, s.m_nNumFramePresentsLoading);
        const uint64_t reproj =
            minus(s.m_nNumReprojectedFrames, s.m_nNumReprojectedFramesOnStartup, s.m_nNumReprojectedFramesLoading);
        const uint64_t dropped = gMissed.total();
        if (s.m_nPid != gSessionPid) {
            gSessionPid = s.m_nPid;
            gLastDropped = dropped;
        }
        g.reprojPct = presents > 0 ? 100.0 * static_cast<double>(reproj) / static_cast<double>(presents) : 0.0;
        g.dropped = static_cast<int64_t>(dropped);
        g.droppedRecent = dropped > gLastDropped;
        if (gMissed.started() && !counting)
            fph::pc::logLine("[game] frames dropped count from here: %llu left out as loading, SteamVR's own count %u",
                             static_cast<unsigned long long>(gMissed.leftOut()), s.m_nNumDroppedFrames);
        gLastDropped = dropped;
    } else {
        gSessionPid = 0;
    }
    std::lock_guard<std::mutex> lock(gGameMutex);
    gGame = g;
    gFrames.take(timings, count, noGpu ? knownGpu : 0, noGpu ? latestDone : 0);
}

// ---------- PC sensors ----------

struct CpuLoad {
    ULONGLONG idle = 0, total = 0;
    double read() {
        FILETIME i, k, u;
        if (!GetSystemTimes(&i, &k, &u)) return NAN;
        const auto q = [](FILETIME f) { return (static_cast<ULONGLONG>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
        const ULONGLONG idleNow = q(i), totalNow = q(k) + q(u);  // kernel time includes idle
        double pct = NAN;
        if (total != 0 && totalNow > total)
            pct = 100.0 * (1.0 - static_cast<double>(idleNow - idle) / static_cast<double>(totalNow - total));
        idle = idleNow;
        total = totalNow;
        return pct;
    }
};

// GPU load from Windows' own "GPU Engine" counters, for cards NVML can't read (AMD, Intel). Same idea as
// Task Manager: add up every process's use of each engine, then take the busiest engine of the busiest card.
struct GpuEngineLoad {
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER counter = nullptr;
    bool failed = false;
    std::vector<unsigned char> buf;
    ~GpuEngineLoad() {
        if (query) PdhCloseQuery(query);
    }
    /** @param pid only this process's share (0 = all of them) */
    double read(uint32_t pid = 0) {
        if (failed) return NAN;
        if (!query) {
            if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS ||
                PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &counter) != ERROR_SUCCESS) {
                failed = true;
                return NAN;
            }
            PdhCollectQueryData(query);  // a rate counter needs two samples; the first read gives nothing
            return NAN;
        }
        if (PdhCollectQueryData(query) != ERROR_SUCCESS) return NAN;
        DWORD size = 0, count = 0;
        PDH_STATUS st = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, nullptr);
        if (st != static_cast<PDH_STATUS>(PDH_MORE_DATA) || size == 0) return NAN;
        buf.resize(size);
        auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buf.data());
        if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, items) != ERROR_SUCCESS)
            return NAN;
        // Instance names look like pid_1234_luid_0x0_0x1A2B_phys_0_eng_3_engtype_3D: the part from "luid_" on
        // names one engine of one card
        std::vector<std::pair<std::wstring, double>> engines;
        for (DWORD n = 0; n < count; ++n) {
            if (items[n].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && items[n].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA)
                continue;
            const std::wstring inst = items[n].szName ? items[n].szName : L"";
            if (pid != 0 && inst.rfind(L"pid_" + std::to_wstring(pid) + L"_", 0) != 0) continue;
            const auto at = inst.find(L"luid_");
            const std::wstring key = at == std::wstring::npos ? inst : inst.substr(at);
            auto it = std::find_if(engines.begin(), engines.end(), [&](const auto& e) { return e.first == key; });
            if (it == engines.end())
                engines.emplace_back(key, items[n].FmtValue.doubleValue);
            else
                it->second += items[n].FmtValue.doubleValue;
        }
        if (engines.empty()) return NAN;
        double busiest = 0;
        for (const auto& e : engines) busiest = std::max(busiest, e.second);
        return std::clamp(busiest, 0.0, 100.0);
    }
};

// NVIDIA's NVML (part of the driver)
struct Nvml {
    using Init = int (*)();
    using Handle = int (*)(unsigned, void**);
    using Util = int (*)(void*, unsigned*);  // nvmlUtilization_t {gpu, memory}
    using Temp = int (*)(void*, int, unsigned*);
    using Mem = int (*)(void*, unsigned long long*);  // nvmlMemory_t {total, free, used}
    using Name = int (*)(void*, char*, unsigned);
    HMODULE dll = nullptr;
    void* dev = nullptr;
    Util util = nullptr;
    Temp temp = nullptr;
    Mem mem = nullptr;
    std::string name;
    bool open() {
        if (dev) return true;
        if (!dll) dll = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) return false;
        auto init = reinterpret_cast<Init>(GetProcAddress(dll, "nvmlInit_v2"));
        auto handle = reinterpret_cast<Handle>(GetProcAddress(dll, "nvmlDeviceGetHandleByIndex_v2"));
        util = reinterpret_cast<Util>(GetProcAddress(dll, "nvmlDeviceGetUtilizationRates"));
        temp = reinterpret_cast<Temp>(GetProcAddress(dll, "nvmlDeviceGetTemperature"));
        mem = reinterpret_cast<Mem>(GetProcAddress(dll, "nvmlDeviceGetMemoryInfo"));
        auto getName = reinterpret_cast<Name>(GetProcAddress(dll, "nvmlDeviceGetName"));
        if (!init || !handle || !util || !temp || !mem || init() != 0 || handle(0, &dev) != 0) {
            dev = nullptr;
            return false;
        }
        char buf[96] = {};
        if (getName && getName(dev, buf, sizeof(buf)) == 0) name = buf;
        for (const char* p : {"NVIDIA GeForce ", "NVIDIA "})
            if (name.rfind(p, 0) == 0) name = name.substr(std::strlen(p));
        numFans = reinterpret_cast<NumFans>(GetProcAddress(dll, "nvmlDeviceGetNumFans"));
        fanRpm = reinterpret_cast<FanRpm>(GetProcAddress(dll, "nvmlDeviceGetFanSpeedRPM"));
        return true;
    }

    // Graphics card fans: the average RPM of its fans (newer drivers; NaN when the driver can't say)
    struct FanSpeedInfo {
        unsigned version, fan, speed;
    };
    using NumFans = int (*)(void*, unsigned*);
    using FanRpm = int (*)(void*, FanSpeedInfo*);
    NumFans numFans = nullptr;
    FanRpm fanRpm = nullptr;
    double fanRpmAvg() const {
        unsigned n = 0;
        if (!dev || !numFans || !fanRpm || numFans(dev, &n) != 0 || n == 0) return NAN;
        double sum = 0;
        unsigned got = 0;
        for (unsigned k = 0; k < n && k < 8; ++k) {
            FanSpeedInfo info{static_cast<unsigned>(sizeof(FanSpeedInfo)) | (1u << 24), k, 0};
            if (fanRpm(dev, &info) == 0) {
                sum += info.speed;
                ++got;
            }
        }
        return got > 0 ? sum / got : NAN;
    }
};

// CPU temperature from HWiNFO's shared memory ("Shared Memory Support" on in HWiNFO's settings)
double readHwinfoCpuTemp() {
    HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Global\\HWiNFO_SENS_SM2");
    if (!map) return NAN;
    double result = NAN;
    if (const auto* base = static_cast<const uint8_t*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0))) {
#pragma pack(push, 1)
        struct Header {
            uint32_t signature, version, revision;
            int64_t pollTime;
            uint32_t sensorOffset, sensorSize, sensorCount, readingOffset, readingSize, readingCount;
        };
        struct Reading {
            uint32_t type, sensorIndex, id;
            char labelOrig[128], labelUser[128], unit[16];
            double value, min, max, avg;
        };
#pragma pack(pop)
        // Only what lies inside the shared memory is read, whatever its header says
        MEMORY_BASIC_INFORMATION region{};
        const uint64_t size = VirtualQuery(base, &region, sizeof(region)) ? region.RegionSize : 0;
        const auto* h = reinterpret_cast<const Header*>(base);
        if (size >= sizeof(Header) && h->signature == 0x53695748 /* "HWiS" */ && h->readingSize >= sizeof(Reading) &&
            h->readingOffset + static_cast<uint64_t>(h->readingCount) * h->readingSize <= size) {
            double any = NAN;
            for (uint32_t k = 0; k < h->readingCount; ++k) {
                const auto* r = reinterpret_cast<const Reading*>(base + h->readingOffset + k * h->readingSize);
                if (r->type != 1) continue;  // temperature
                if (std::strncmp(r->labelOrig, "CPU Package", sizeof(r->labelOrig)) == 0) { result = r->value; break; }
                if (std::isnan(any) && std::string(r->labelOrig, strnlen(r->labelOrig, sizeof(r->labelOrig))).find("CPU (Tctl/Tdie)") != std::string::npos) any = r->value;
            }
            if (std::isnan(result)) result = any;
        }
        UnmapViewOfFile(base);
    }
    CloseHandle(map);
    return result;
}

std::string cpuName() {
    char buf[128] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString",
                     RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
        return "";
    return redux::shortCpuName(buf);
}

bool processRunning(const wchar_t* exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
        found = _wcsicmp(e.szExeFile, exe) == 0;
    CloseHandle(snap);
    return found;
}

// ---------- packet ----------

void addNum(std::string& out, const char* key, double v, int decimals = 1) {
    if (std::isnan(v) || !std::isfinite(v)) return;
    char b[64];
    std::snprintf(b, sizeof(b), ",\"%s\":%.*f", key, decimals, v);
    out += b;
}

// The helper's version, the same as the release it ships in (the panel compares major.minor)
constexpr const char* kHelperVersion = FPR_HELPER_VERSION;

// ---------- Update check ----------
// The latest release's tag, from where github.com/<repo>/releases/latest redirects to (no API, no rate limit),
// the same way install-redux.sh finds it. Checked at start and once a day; nothing is downloaded here.
constexpr const wchar_t* kReleasesLatest = L"https://github.com/flamingonads/frame-perf-redux/releases/latest";

/** @return the latest release's version ("1.1.3"), empty if GitHub can't be reached or says something odd */
std::wstring latestReleaseVersion() {
    std::wstring version;
    HINTERNET s = WinHttpOpen(L"fpr-helper", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return version;
    WinHttpSetTimeouts(s, 10000, 10000, 10000, 10000);
    if (HINTERNET c = WinHttpConnect(s, L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0)) {
        if (HINTERNET r = WinHttpOpenRequest(c, L"HEAD", L"/flamingonads/frame-perf-redux/releases/latest", nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)) {
            DWORD noRedirect = WINHTTP_DISABLE_REDIRECTS;
            WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &noRedirect, sizeof(noRedirect));
            if (WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(r, nullptr)) {
                wchar_t loc[512] = {};
                DWORD size = sizeof(loc);
                if (WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc, &size,
                                        WINHTTP_NO_HEADER_INDEX)) {
                    const std::wstring l = loc, tagAt = L"/releases/tag/v";
                    const auto at = l.find(tagAt);
                    if (at != std::wstring::npos) {
                        version = l.substr(at + tagAt.size());
                        if (version.empty() || version.find_first_not_of(L"0123456789.") != std::wstring::npos)
                            version.clear();
                    }
                }
            }
            WinHttpCloseHandle(r);
        }
        WinHttpCloseHandle(c);
    }
    WinHttpCloseHandle(s);
    return version;
}

/** @return true if version a ("1.2.0") is newer than b, comparing the numbers part by part */
bool isNewer(const std::wstring& a, const std::wstring& b) {
    const auto parts = [](const std::wstring& v) {
        std::vector<int> out;
        size_t k = 0;
        while (k < v.size()) {
            size_t end = v.find(L'.', k);
            if (end == std::wstring::npos) end = v.size();
            out.push_back(_wtoi(v.substr(k, end - k).c_str()));
            k = end + 1;
        }
        out.resize(3, 0);
        return out;
    };
    return parts(a) > parts(b);
}

void addText(std::string& out, const char* key, std::string v) {
    if (v.empty()) return;
    std::string esc;
    for (char c : v) {
        if (c == '"' || c == '\\') esc += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) esc += c;
    }
    out += ",\"" + std::string(key) + "\":\"" + esc + "\"";
}


std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return "";
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// ---------- settings (%APPDATA%\frame-perf-redux\pc-helper.ini) ----------

std::wstring settingsPath() {
    PWSTR appData = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData))) dir = appData;
    CoTaskMemFree(appData);
    dir += L"\\frame-perf-redux";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\pc-helper.ini";
}

// The vrmanifest next to the exe, so SteamVR can list and start the helper
std::wstring exeDir() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring p = path;
    return p.substr(0, p.find_last_of(L"\\/"));
}

void writeManifest() {
    const std::wstring path = exeDir() + L"\\fpr-helper.vrmanifest";
    const char* body =
        "{\n"
        "  \"source\": \"builtin\",\n"
        "  \"applications\": [{\n"
        "    \"app_key\": \"frame-perf-redux.pc-helper\",\n"
        "    \"launch_type\": \"binary\",\n"
        "    \"binary_path_windows\": \"fpr-helper.exe\",\n"
        "    \"arguments\": \"--steamvr\",\n"
        "    \"is_dashboard_overlay\": true,\n"
        "    \"strings\": { \"en_us\": { \"name\": \"Frame Perf Redux PC helper\",\n"
        "      \"description\": \"Sends this PC's stats and the stream latency to the Frame's performance panel.\" } }\n"
        "  }]\n"
        "}\n";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(f, body, static_cast<DWORD>(std::strlen(body)), &written, nullptr);
        CloseHandle(f);
    }
    gManifestPath = narrow(path);
}

// ---------- sampler (worker thread) ----------

std::atomic<HWND> gWindow{nullptr};  ///< the helper's window, once it exists

/** @return true while someone can see the numbers in the window */
bool windowOpen() {
    const HWND w = gWindow;
    return w != nullptr && IsWindowVisible(w) && !IsIconic(w);
}

/** @return the host's IPv4 address in network order, 0 if it can't be found. Can take seconds. */
uint32_t lookUpHost(const std::wstring& host) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(narrow(host).c_str(), nullptr, &hints, &res) != 0 || !res) return 0;
    const uint32_t address = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(res);
    return address;
}

struct Shared {
    std::mutex m;
    Snapshot snap;
    Series lat, cpuMs, gpuMs;
    std::wstring host;
    bool steamvrSeen = false;
    bool steamvrNow = false;
};
Shared gShared;

void samplerLoop() {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    redux::g_vrSample = sampleGame;
    redux::g_frameRecords = takeFrameRecords;
    fph::MetricStore streamStore;
    fph::pc::streaming::Service streaming;
    CpuLoad cpu;
    Nvml nvml;
    GpuEngineLoad gpuEngines;
    GpuEngineLoad gameEngines;  // a query of its own: each reading covers the time since its last one
    uint32_t loadPid = 0;
    const std::string cpuModel = cpuName();
    redux::TopProcs topProcs;
    int procRound = 0;
    const bool keepMic = redux::loadSettings(settingsPath()).headsetMic;
    redux::MicGuard micGuard;
    double micLook = 0;
    // The panel's mic cards: one asks on the address our numbers come from, and gets the levels there
    u_long noWait = 1;
    ioctlsocket(sock, FIONBIO, &noWait);
    std::atomic<uint32_t> levelsTo{0};
    double micAsked = -1e9;
    redux::MicLevels micLevels(
        [&](const std::string& packet) {
            sockaddr_in to{};
            to.sin_family = AF_INET;
            to.sin_port = htons(kPort);
            to.sin_addr.s_addr = levelsTo;
            sendto(sock, packet.data(), static_cast<int>(packet.size()), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
        },
        [] { return gScenePid.load(); });
    redux::HeadsetAddress headset(lookUpHost);
    bool wasReading = false;
    double lastSend = 0, streamSeen = -1e9;
    std::string lastState;
    constexpr double kStreamHoldSec = 30;

    while (!gStop) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const double now = nowSec();
        for (int k = 0; k < 16; ++k) {
            char asked[256];
            sockaddr_in from{};
            int size = sizeof(from);
            const int got = recvfrom(sock, asked, sizeof(asked), 0, reinterpret_cast<sockaddr*>(&from), &size);
            if (got == SOCKET_ERROR && WSAGetLastError() == WSAECONNRESET) continue;  // an earlier packet found nobody
            if (got <= 0) break;
            // Only the headset we send to may ask
            if (levelsTo == 0 || from.sin_addr.s_addr != levelsTo || !redux::asksForMic(std::string(asked, got))) continue;
            if (now - micAsked > 5) fph::pc::logLine("[mic] a mic card is open on the panel: listening");
            micAsked = now;
            micLevels.asked(now);
        }
        micLevels.tick(now);
        if (now - lastSend < 0.5) continue;
        if (lastSend > 0 && now - lastSend > 2)
            fph::pc::logLine("[send] the last round took %.1f s", now - lastSend);
        lastSend = now;

        std::wstring host;
        {
            std::lock_guard<std::mutex> lock(gShared.m);
            host = gShared.host;
        }
        const bool steamvr = processRunning(L"vrserver.exe");
        streaming.setDemand(steamvr);
        streaming.take(streamStore, now);
        GameSide game;
        std::string frames;  // taken every round, so a stream starts without old ones
        {
            std::lock_guard<std::mutex> lock(gGameMutex);
            game = gGame;
            frames = gFrames.drain();
        }
        const bool vrUp = steamvr && game.connected && now - game.at < 3.0;
        using namespace fph::metric;
        const auto sv = [&](uint16_t id) { return static_cast<double>(streamStore.f32Or(id, NAN)); };
        // Only while the Frame streams from this PC (a game can keep running after the stream stops)
        const bool streamOn = vrUp && std::isfinite(sv(kPcStreamTotalAvg));
        // The stream's links can be up while no frame records read (a stalling link, a renegotiation): keep sending
        // the PC's own stats then, and leave only the latency fields out until frames read again.
        bool linkUp = false;
        for (uint16_t id : {kPcStreamLink0Ping, kPcStreamLink1Ping, kPcStreamLink2Ping, kPcStreamLink3Ping})
            linkUp = linkUp || std::isfinite(sv(id));
        // The reader's cross-checks can drop latency and link pings together for a while although the stream is
        // fine, so hold on for a while after the last good reading before calling the stream over.
        if (streamOn || (vrUp && linkUp)) streamSeen = now;
        const bool sendOn = vrUp && now - streamSeen < kStreamHoldSec;
        if (keepMic && (now - micLook >= 2 || !streamOn)) {
            micLook = now;
            if (micGuard.due(streamOn, streamOn ? redux::pcOwnMic() : -1, now))
                fph::pc::logLine("[mic] Windows recorded from another microphone: the headset's %s",
                                 redux::useStreamMic() ? "is the default again" : "could not be made the default");
        }

        Snapshot s;
        // The PC's sensors: only while the numbers are sent or the window shows them
        const bool reading = sendOn || windowOpen();
        if (reading) {
            // Loads are averages since the last reading: after a pause the first one would cover the whole pause
            s.cpu = cpu.read();
            if (!wasReading) s.cpu = NAN;
            s.cpuTemp = readHwinfoCpuTemp();
        }
        if (reading && nvml.open()) {
            unsigned u[2] = {}, t = 0;
            unsigned long long m[3] = {};
            if (nvml.util(nvml.dev, u) == 0) s.gpu = u[0];
            if (nvml.temp(nvml.dev, 0, &t) == 0) s.gpuTemp = t;
            s.fan = nvml.fanRpmAvg();
            if (nvml.mem(nvml.dev, m) == 0) {
                s.vram = m[2] / 1073741824.0;
                s.vramTotal = m[0] / 1073741824.0;
            }
        }
        // No NVIDIA card (or NVML gave no load): Windows' GPU counters work on any card
        if (reading && !std::isfinite(s.gpu)) {
            s.gpu = gpuEngines.read();
            if (!wasReading) s.gpu = NAN;
        }
        // A game SteamVR has no GPU time of: how long the card worked for it, per frame. The first reading after a
        // change covers the time before it, so it doesn't count
        const uint32_t pid = reading ? gGpuLoadPid.load() : 0;
        const double load = pid != 0 ? gameEngines.read(pid) : NAN;
        gGameGpuMs = pid != 0 && pid == loadPid ? redux::gpuMsPerFrame(load, game.fps) : NAN;
        loadPid = pid;
        wasReading = reading;
        if (!sendOn) {
            levelsTo = 0;
            topProcs.reset();
            procRound = 0;
        }
        MEMORYSTATUSEX ms{};
        ms.dwLength = sizeof(ms);
        if (reading && GlobalMemoryStatusEx(&ms)) {
            s.ram = (ms.ullTotalPhys - ms.ullAvailPhys) / 1073741824.0;
            s.ramTotal = std::round(ms.ullTotalPhys / 1073741824.0);
        }
        if (vrUp && game.scene) {
            s.fps = game.fps;
            if (game.name != "SteamVR") s.game = widen(game.name);
        }
        s.hz = game.hz;
        if (streamOn) {
            s.lat = sv(kPcStreamTotalAvg);
            s.ping = sv(kPcStreamPing);
            s.mbps = sv(kPcStreamWireMbps);
            const uint16_t ids[6] = {kPcStreamGameAvg, kPcStreamEncodeAvg, kPcStreamSendAvg,
                                     kPcStreamNetworkAvg, kPcStreamDecodeAvg, kPcStreamSlackAvg};
            for (int k = 0; k < 6; ++k) s.stage[k] = sv(ids[k]);
        }

        // Find the headset now and then (its address can change), and at once when the name changes
        if (sendOn) headset.update(host, now);
        sockaddr_in dest{};
        dest.sin_family = AF_INET;
        dest.sin_port = htons(kPort);
        dest.sin_addr.s_addr = headset.address();
        levelsTo = sendOn ? dest.sin_addr.s_addr : 0;
        if (dest.sin_addr.s_addr != 0) {
            char ip[32] = {};
            inet_ntop(AF_INET, &dest.sin_addr, ip, sizeof(ip));
            s.ip = widen(ip);
        }
        s.status = !steamvr ? Snapshot::Status::NoSteamVR
                   : !sendOn ? Snapshot::Status::NoStream
                   : dest.sin_addr.s_addr != 0 ? Snapshot::Status::Streaming
                   : headset.failed() ? Snapshot::Status::NoHeadset
                                      : Snapshot::Status::NoStream;  // still looking for it

        // connect.log: every change in what decides whether the numbers are sent
        char state[200];
        std::snprintf(state, sizeof(state),
                      "SteamVR %d, OpenVR %d (sample %s), game %d, latency %d, links %d, sending %d, address %s",
                      steamvr, game.connected, now - game.at < 3.0 ? "fresh" : "old", game.scene, streamOn, linkUp,
                      sendOn, !s.ip.empty() ? narrow(s.ip).c_str() : headset.failed() ? "not found" : "none yet");
        if (lastState != state) {
            lastState = state;
            fph::pc::logLine("[send] %s", state);
        }

        if (s.status == Snapshot::Status::Streaming) {
            std::string p = "{\"redux_pc\":1";
            // The helper's version: the panel shows "Update PC helper" when its major.minor differs
            addText(p, "ver", kHelperVersion);
            addNum(p, "cpu", s.cpu);
            addNum(p, "cpu_temp", s.cpuTemp, 0);
            addNum(p, "gpu", s.gpu, 0);
            addNum(p, "gpu_temp", s.gpuTemp, 0);
            addNum(p, "gpu_fan", s.fan, 0);
            addNum(p, "vram", s.vram);
            addNum(p, "vram_total", s.vramTotal);
            if (!nvml.name.empty()) addText(p, "gpu_name", nvml.name);
            addNum(p, "ram", s.ram);
            addNum(p, "ram_total", s.ramTotal, 0);
            addText(p, "cpu_name", cpuModel);
            addNum(p, "cpu_ms", game.cpuMaxMs, 2);
            addNum(p, "gpu_ms", game.gpuMaxMs, 2);
            addNum(p, "fps", game.fps);
            addNum(p, "hz", game.hz);
            addNum(p, "reproj", game.reprojPct);
            addNum(p, "render_w", game.renderW, 0);
            addNum(p, "render_h", game.renderH, 0);
            addNum(p, "vr_pct", game.steamvrPct, 0);
            addNum(p, "vr_auto_pct", game.autoPct, 0);
            addNum(p, "game_pct", game.gamePct, 0);
            addNum(p, "game_sec", game.ranSec, 0);
            if (game.dropped >= 0) {
                addNum(p, "dropped", static_cast<double>(game.dropped), 0);
                addNum(p, "dropped_recent", game.droppedRecent ? 1 : 0, 0);
            }
            addNum(p, "lat_total", s.lat);
            addNum(p, "lat_p95", sv(kPcStreamTotalP95));
            addNum(p, "lat_game", s.stage[0]);
            addNum(p, "lat_encode", s.stage[1]);
            addNum(p, "lat_send", s.stage[2]);
            addNum(p, "lat_network", s.stage[3]);
            addNum(p, "lat_decode", s.stage[4]);
            addNum(p, "lat_wait", s.stage[5]);
            addNum(p, "ping", s.ping);
            addNum(p, "mbps", s.mbps, 0);
            if (!s.game.empty()) addText(p, "game", narrow(s.game));
            p += ",\"frames\":[" + frames + "]";
            // The top ten lists every other second, left out if a packet were ever too long for the panel
            if (procRound++ % 4 == 0) {
                std::string top = topProcs.read(now);
                const int ownMic = redux::pcOwnMic();  // the panel's PC mic key means nothing then
                if (!top.empty() && ownMic >= 0) top += ownMic != 0 ? ",\"own_mic\":1" : ",\"own_mic\":0";
                if (p.size() + top.size() < 4000) p += top;
            }
            p += "}";
            sendto(sock, p.data(), static_cast<int>(p.size()), 0, reinterpret_cast<sockaddr*>(&dest), sizeof(dest));
        }

        std::lock_guard<std::mutex> lock(gShared.m);
        gShared.snap = s;
        gShared.steamvrNow = steamvr;
        gShared.steamvrSeen = gShared.steamvrSeen || steamvr;
        if (streamOn) gShared.lat.push(now, s.lat);
        if (vrUp && game.scene) {
            if (std::isfinite(game.cpuMaxMs)) gShared.cpuMs.push(now, game.cpuMaxMs);
            if (std::isfinite(game.gpuMaxMs)) gShared.gpuMs.push(now, game.gpuMaxMs);
        }
    }
    micLevels.stop();
    streaming.stop();
    closesocket(sock);
    WSACleanup();
}

// ---------- window and tray ----------

constexpr wchar_t kClass[] = L"FramePerfReduxPcHelper";
constexpr UINT WM_TRAY = WM_APP + 1, WM_SHOWME = WM_APP + 2, WM_UPDATEFOUND = WM_APP + 3;
std::mutex gUpdateM;
std::wstring gUpdateVersion;  ///< newer release's version, empty while none (guarded by gUpdateM)
std::wstring gFakeUpdate;     ///< --fake-update <version>: show the banner without asking GitHub (testing)

std::wstring updateVersion() {
    std::lock_guard<std::mutex> lock(gUpdateM);
    return gUpdateVersion;
}
std::wstring helperVersion() {
    const std::string v = kHelperVersion;
    return std::wstring(v.begin(), v.end());
}
constexpr UINT kTimer = 1, kHostEdit = 100;
View gView;
redux::Settings gSettings;
HWND gEdit = nullptr;
HFONT gEditFont = nullptr;
HBRUSH gEditBrush = nullptr;
NOTIFYICONDATAW gTray{};
bool gTrayShown = false;
UINT gTaskbarCreated = 0;  ///< what Windows sends when the taskbar is new (Explorer started again)
bool gLaunchedBySteamVR = false;
double gStartedAt = 0;

/** Puts the icon in the tray. The taskbar can be missing or busy (sign-in, Explorer restarting): the timer tries again. */
void showTrayIcon() {
    gTrayShown = Shell_NotifyIconW(NIM_ADD, &gTray) || Shell_NotifyIconW(NIM_MODIFY, &gTray);  // already there: fine
}

float dipScale(HWND hwnd) { return static_cast<float>(GetDpiForWindow(hwnd)) / 96.0f; }

void sizeWindow(HWND hwnd, UINT dpi) {
    const double h = View::kH + (updateVersion().empty() ? 0 : View::kBannerH);
    RECT rc{0, 0, static_cast<LONG>(std::lround(View::kW * dpi / 96.0)), static_cast<LONG>(std::lround(h * dpi / 96.0))};
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi);
    SetWindowPos(hwnd, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER);
}

void showWindow(HWND hwnd) {
    ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void endHostEdit(HWND hwnd, bool keep) {
    if (!gEdit) return;
    if (keep) {
        wchar_t buf[256] = {};
        GetWindowTextW(gEdit, buf, 256);
        std::wstring h = buf;
        while (!h.empty() && h.back() == L' ') h.pop_back();
        while (!h.empty() && h.front() == L' ') h.erase(h.begin());
        if (!h.empty() && h != gSettings.target()) {
            gSettings.setHost(h);
            redux::saveSettings(gSettings, settingsPath());
            std::lock_guard<std::mutex> lock(gShared.m);
            gShared.host = h;
        }
    }
    HWND e = gEdit;
    gEdit = nullptr;
    DestroyWindow(e);
    InvalidateRect(hwnd, nullptr, FALSE);
}

LRESULT CALLBACK editProc(HWND e, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE)) {
        endHostEdit(GetParent(e), wp == VK_RETURN);
        return 0;
    }
    if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE)) return 0;
    return DefSubclassProc(e, msg, wp, lp);
}

void beginHostEdit(HWND hwnd) {
    if (gEdit) return;
    const float k = dipScale(hwnd);
    const auto& r = gView.hit.host;
    if (gEditFont) DeleteObject(gEditFont);
    gEditFont = CreateFontW(-static_cast<int>(16 * k), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                            CLEARTYPE_QUALITY, 0, L"Segoe UI");
    const int h = static_cast<int>(22 * k);
    const int top = static_cast<int>((r.top + r.bottom) / 2 * k) - h / 2;
    gEdit = CreateWindowExW(0, L"EDIT", gSettings.target().c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_RIGHT,
                            static_cast<int>((r.left + 8) * k), top, static_cast<int>((r.right - r.left - 16) * k), h,
                            hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kHostEdit)), GetModuleHandleW(nullptr),
                            nullptr);
    SendMessageW(gEdit, WM_SETFONT, reinterpret_cast<WPARAM>(gEditFont), TRUE);
    SetWindowSubclass(gEdit, editProc, 1, 0);
    SendMessageW(gEdit, EM_SETSEL, 0, -1);
    SetFocus(gEdit);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void setAutostart(HWND hwnd, bool on) {
    if (gSettings.autostart == on) return;
    gSettings.autostart = on;
    redux::saveSettings(gSettings, settingsPath());
    gAutostartPending = true;
    gAutostartApply = on ? 1 : 0;
    InvalidateRect(hwnd, nullptr, FALSE);
}

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == gTaskbarCreated && msg != 0) {
        showTrayIcon();
        return 0;
    }
    switch (msg) {
        case WM_CREATE:
            gView.init(hwnd);
            SetTimer(hwnd, kTimer, 500, nullptr);
            return 0;
        case WM_TIMER: {
            if (!gTrayShown && gTray.hWnd != nullptr) showTrayIcon();
            if (gLaunchedBySteamVR) {
                // Started by SteamVR: quit when it does (or if it never shows up)
                std::lock_guard<std::mutex> lock(gShared.m);
                const double age = nowSec() - gStartedAt;
                if ((gShared.steamvrSeen && !gShared.steamvrNow) || (!gShared.steamvrSeen && age > 60)) {
                    PostMessageW(hwnd, WM_CLOSE, 1, 0);
                }
            }
            if (IsWindowVisible(hwnd) && !IsIconic(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            Snapshot s;
            Series lat, cpuMs, gpuMs;
            {
                std::lock_guard<std::mutex> lock(gShared.m);
                s = gShared.snap;
                lat = gShared.lat;
                cpuMs = gShared.cpuMs;
                gpuMs = gShared.gpuMs;
            }
            gView.paint(s, lat, cpuMs, gpuMs, nowSec(), gSettings.target(), gSettings.autostart, gAutostartPending,
                        gEdit != nullptr, updateVersion(), helperVersion());
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            gView.resize(LOWORD(lp), HIWORD(lp));
            return 0;
        case WM_DPICHANGED: {
            gView.setDpi(static_cast<float>(HIWORD(wp)));
            const RECT* r = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            const float k = dipScale(hwnd);
            const float x = GET_X_LPARAM(lp) / k, y = GET_Y_LPARAM(lp) / k;
            if (inside(gView.hit.download, x, y)) {
                ShellExecuteW(hwnd, L"open", kReleasesLatest, nullptr, nullptr, SW_SHOWNORMAL);
                return 0;
            }
            if (inside(gView.hit.autoOn, x, y)) setAutostart(hwnd, true);
            else if (inside(gView.hit.autoOff, x, y)) setAutostart(hwnd, false);
            else if (inside(gView.hit.host, x, y)) beginHostEdit(hwnd);
            else endHostEdit(hwnd, true);
            return 0;
        }
        case WM_SETCURSOR: {
            if (LOWORD(lp) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(hwnd, &p);
                const float k = dipScale(hwnd);
                const float x = p.x / k, y = p.y / k;
                const bool hand = inside(gView.hit.download, x, y) || inside(gView.hit.autoOn, x, y) ||
                                  inside(gView.hit.autoOff, x, y) ||
                                  (!gEdit && inside(gView.hit.host, x, y));
                SetCursor(LoadCursorW(nullptr, hand ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == kHostEdit && HIWORD(wp) == EN_KILLFOCUS) endHostEdit(hwnd, true);
            return 0;
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, RGB(0xe6, 0xed, 0xf3));
            SetBkColor(dc, RGB(0x21, 0x26, 0x2d));
            if (!gEditBrush) gEditBrush = CreateSolidBrush(RGB(0x21, 0x26, 0x2d));
            return reinterpret_cast<LRESULT>(gEditBrush);
        }
        case WM_TRAY:
            if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_LBUTTONDBLCLK) {
                showWindow(hwnd);
            } else if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) {
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, 1, L"Open");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, 2, L"Quit");
                POINT p;
                GetCursorPos(&p);
                SetForegroundWindow(hwnd);
                const int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, hwnd, nullptr);
                DestroyMenu(menu);
                if (cmd == 1) showWindow(hwnd);
                if (cmd == 2) PostMessageW(hwnd, WM_CLOSE, 1, 0);
            }
            return 0;
        case WM_UPDATEFOUND:
            sizeWindow(hwnd, GetDpiForWindow(hwnd));
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_SHOWME:
            showWindow(hwnd);
            return 0;
        case WM_CLOSE:  // the window's X and the tray's Quit both end the helper
            endHostEdit(hwnd, true);
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            Shell_NotifyIconW(NIM_DELETE, &gTray);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    if (setup::isSetupRun(__argc, __wargv)) return setup::runSetup(inst, __argc, __wargv);
    std::wstring hostOverride;
    bool startInTray = false;
    for (int k = 1; k < __argc; ++k) {
        const std::wstring a = __wargv[k];
        if (a == L"--steamvr") gLaunchedBySteamVR = true;
        else if (a == L"--tray") startInTray = true;
        else if (a == L"--to" && k + 1 < __argc) hostOverride = __wargv[++k];
        else if (a == L"--fake-update" && k + 1 < __argc) gFakeUpdate = __wargv[++k];
    }
    if (gLaunchedBySteamVR) startInTray = true;

    // One helper at a time: a second start shows the first one's window
    HANDLE single = CreateMutexW(nullptr, TRUE, L"frame-perf-redux-pc-helper");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!gLaunchedBySteamVR)
            if (HWND other = FindWindowW(kClass, nullptr)) PostMessageW(other, WM_SHOWME, 0, 0);
        return 0;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    gStartedAt = nowSec();
    {
        // What the connection waits on, one line per change, next to the exe. The run before is kept too
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        const std::wstring path = exe;
        const std::wstring dir = path.substr(0, path.find_last_of(L'\\') + 1);
        MoveFileExW((dir + L"connect.log").c_str(), (dir + L"connect.previous.log").c_str(), MOVEFILE_REPLACE_EXISTING);
        fph::pc::openLog(narrow(dir + L"connect.log"));
    }
    gSettings = redux::loadSettings(settingsPath());
    gSettings.hostOnce = hostOverride;
    gShared.host = gSettings.target();
    writeManifest();
    // Bring SteamVR's autolaunch in line with the setting once it runs (also re-registers the manifest's path)
    gAutostartApply = gSettings.autostart ? 1 : 0;

    HICON bigIcon = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                                  GetSystemMetrics(SM_CYICON), 0));
    HICON smallIcon = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                                    GetSystemMetrics(SM_CYSMICON), 0));
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hIcon = bigIcon;
    wc.hIconSm = smallIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    HWND hwnd = CreateWindowExW(0, kClass, L"Frame Perf Redux · PC helper", style, CW_USEDEFAULT, CW_USEDEFAULT,
                                800, 600, nullptr, nullptr, inst, nullptr);
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    const COLORREF caption = RGB(0x0d, 0x11, 0x17);
    DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR, Windows 11 */, &caption, sizeof(caption));
    sizeWindow(hwnd, GetDpiForWindow(hwnd));

    gTray.cbSize = sizeof(gTray);
    gTray.hWnd = hwnd;
    gTray.uID = 1;
    gTray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    gTray.uCallbackMessage = WM_TRAY;
    gTray.hIcon = smallIcon;
    wcscpy_s(gTray.szTip, L"Frame Perf Redux PC helper");
    gTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    showTrayIcon();

    gWindow = hwnd;
    std::thread sampler(samplerLoop);
    // Update check: at start and once a day, on its own thread so a slow network never holds up the window.
    // Detached: it only sleeps or waits on GitHub, and the process ends without it.
    std::thread([hwnd] {
        for (;;) {
            const std::wstring latest = gFakeUpdate.empty() ? latestReleaseVersion() : gFakeUpdate;
            // A failed check (no network) keeps what was known
            if (!latest.empty()) {
                const std::wstring newer = isNewer(latest, helperVersion()) ? latest : std::wstring();
                bool changed;
                {
                    std::lock_guard<std::mutex> lock(gUpdateM);
                    changed = newer != gUpdateVersion;
                    gUpdateVersion = newer;
                }
                if (changed) PostMessageW(hwnd, WM_UPDATEFOUND, 0, 0);
            }
            for (int k = 0; k < 24 * 60 && !gStop; ++k) std::this_thread::sleep_for(std::chrono::minutes(1));
            if (gStop) return;
        }
    }).detach();
    if (!startInTray) showWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    gStop = true;
    // Never linger after the window is gone: if SteamVR's session doesn't let go within 3 s, end anyway
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(3));
        ExitProcess(0);
    }).detach();
    sampler.join();
    CoUninitialize();
    ReleaseMutex(single);
    CloseHandle(single);
    return 0;
}
