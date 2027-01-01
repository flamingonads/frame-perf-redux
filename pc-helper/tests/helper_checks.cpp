// Checks for the PC helper: the encode time check, the headset's address lookup, the game's play time, the settings,
// the installer's file work, the processor's name and the graphs' gaps. Built and run by run.cmd
#include "encode_check.h"
#include "frame_feed.h"
#include "game_gpu.h"
#include "top_procs.h"
#include "default_mic.h"
#include "mic_guard.h"
#include "mic_levels.h"
#include "headset_address.h"
#include "game_clock.h"
#include "cpu_name.h"
#include "series.h"
#include "settings.h"
#include "setup_files.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <string>

int bad = 0;
void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++bad;
}

void put(const std::wstring& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }
std::string get(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

/** Settings and files, in a folder of their own whose name is as awkward as a user name can make it */
void checkFiles() {
    wchar_t tmp[MAX_PATH] = {}, self[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const std::wstring dir = std::wstring(tmp) + L"fpr checks & (" + std::to_wstring(GetCurrentProcessId()) + L") \u00e9";
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring ini = dir + L"\\pc-helper.ini", link = dir + L"\\helper.lnk";

    redux::SetupChoices c = redux::setupChoices(false, ini, link);
    check(c.autostart && c.shortcut, "installer: both on for a first install");
    c = redux::setupChoices(true, ini, link);
    check(c.autostart && !c.shortcut, "installer: an update without the shortcut leaves it off");
    redux::Settings s = redux::loadSettings(ini);
    check(s.target() == L"frame.local", "settings: the usual address without a file");
    s.hostOnce = L"127.0.0.1";
    redux::saveSettings(s, ini);
    check(s.target() == L"127.0.0.1" && redux::loadSettings(ini).target() == L"frame.local", "settings: --to is for this run only");
    s.setHost(L"10.0.0.5");
    redux::saveSettings(s, ini);
    check(s.target() == L"10.0.0.5" && redux::loadSettings(ini).target() == L"10.0.0.5", "settings: a typed address is kept");
    WritePrivateProfileStringW(L"helper", L"headset_mic", L"1", ini.c_str());
    redux::saveSettings(s, ini);
    check(!s.headsetMic && redux::loadSettings(ini).headsetMic, "settings: the headset's mic is off by default, and kept when on");
    put(link, "x");
    c = redux::setupChoices(true, ini, link);
    check(!c.autostart && c.shortcut, "installer: an update starts with the choices made before");

    const std::wstring from = dir + L"\\new.exe", to = dir + L"\\fpr-helper.exe";
    put(from, "new");
    put(to, "old");
    HANDLE held = CreateFileW(to.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    check(!redux::replaceFile(from, to, 2), "installer: a held file can't be replaced");
    CloseHandle(held);
    check(get(to) == "old" && !exists(to + L".new"), "installer: then the old one is whole and nothing is left behind");
    check(!redux::replaceFile(dir + L"\\missing", to, 2) && get(to) == "old", "installer: nor without a source");
    check(redux::replaceFile(from, to) && get(to) == "new" && !exists(to + L".new"), "installer: replaced");

    // The uninstaller's copy: this program, running from the folder, asks for its own removal and ends
    const std::wstring copy = dir + L"\\uninstall.exe";
    CopyFileW(self, copy.c_str(), FALSE);
    std::wstring line = L"\"" + copy + L"\" --remove-me";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    check(CreateProcessW(copy.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != 0, "uninstaller: copy runs");
    WaitForSingleObject(pi.hProcess, 10000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    for (int k = 0; k < 60 && exists(copy); ++k) Sleep(100);
    check(!exists(copy), "uninstaller: its copy is gone after it ends");
    for (const auto& f : {ini, link, from, to}) DeleteFileW(f.c_str());
    check(RemoveDirectoryW(dir.c_str()) != 0, "uninstaller: nothing left in the folder");
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--remove-me") {
        wchar_t self[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        const bool ok = redux::removeAfterExit(self);
        Sleep(1200);  // still running at the first try
        return ok ? 0 : 1;
    }
    checkFiles();

    const auto cpu = [](const char* full, const char* want) {
        const std::string got = redux::shortCpuName(full);
        check(got == want, (std::string("processor: ") + want + (got == want ? "" : ", got " + got)).c_str());
    };
    cpu("13th Gen Intel(R) Core(TM) i5-13600K", "i5-13600K");
    cpu("Intel(R) Core(TM) i7-9700K CPU @ 3.60GHz", "i7-9700K");
    cpu("Intel(R) Core(TM) i7 CPU         920  @ 2.67GHz", "i7 920");
    cpu("Intel(R) Core(TM) Ultra 7 265K", "Ultra 7 265K");
    cpu("Intel(R) Xeon(R) CPU E5-2670 0 @ 2.60GHz", "Xeon E5-2670 0");
    cpu("Intel(R) Core(TM)2 Duo CPU     E8400  @ 3.00GHz", "Core2 Duo E8400");
    cpu("AMD Ryzen 7 7800X3D 8-Core Processor           ", "Ryzen 7 7800X3D");
    cpu("AMD Ryzen 5 5600X 6-Core Processor", "Ryzen 5 5600X");

    Series graph;
    for (int k = 0; k < 10; ++k) graph.push(100 + k * 0.5, k == 4 ? NAN : 50);  // one missing
    check(graph.runs(105).size() == 1 && graph.runs(105)[0].size() == 9, "graph: one missing value makes no gap");
    for (int k = 0; k < 6; ++k) graph.push(105 + k * 0.5, NAN);
    for (int k = 0; k < 4; ++k) graph.push(108 + k * 0.5, 60);
    check(graph.runs(110).size() == 2, "graph: 3 s without a value is a gap");
    graph.push(130, 60);  // nothing at all in between
    check(graph.runs(130).size() == 3 && graph.runs(200).empty(), "graph: so is a pause, and old values go");

    using redux::encodeAgrees;
    check(encodeAgrees(5.0, 4.1) && encodeAgrees(1.5, 0.6), "encode: 1 ms is always allowed");
    check(encodeAgrees(18.0, 15.0) && encodeAgrees(12.0, 15.0), "encode: 20 % off at 15 ms passes");
    check(!encodeAgrees(25.0, 15.0) && !encodeAgrees(0.0, 15.0), "encode: 10 ms off or nothing read fails");
    check(!encodeAgrees(NAN, 15.0) && !encodeAgrees(15.0, NAN), "encode: no number fails");
    using redux::pingAgrees;
    using redux::pingUsable;
    check(pingUsable(2000) && pingUsable(0) && pingUsable(-8968), "ping: a frame below 0 after a standby counts");
    check(!pingUsable(500001) && !pingUsable(-2000000000), "ping: nonsense doesn't count");
    check(pingAgrees(2.0, 2.4) && !pingAgrees(2.0, 3.0) && !pingAgrees(2.0, 0.0), "ping: within 0.5 ms as before");
    check(pingAgrees(-8.9, -8.8) && pingAgrees(-8.9, -7.0) && pingAgrees(-8.9, 0.0), "ping: below 0 on both sides");
    check(!pingAgrees(-8.9, 2.0) && !pingAgrees(NAN, 2.0) && !pingAgrees(-8.9, NAN), "ping: below 0 against a real ping fails");

    // Lookups answered by hand: the test decides when and with what
    std::atomic<uint32_t> answer{7};
    std::atomic<bool> hold{false};
    std::atomic<int> asked{0};
    redux::HeadsetAddress h([&](const std::wstring& host) -> uint32_t {
        ++asked;
        const uint32_t a = host == L"old" ? 99u : answer.load();
        while (hold) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return a;
    });
    const auto settle = [] { std::this_thread::sleep_for(std::chrono::milliseconds(60)); };
    h.update(L"a", 0);
    settle();
    check(h.update(L"a", 0.5) == 7, "address: found");
    h.update(L"a", 20);
    settle();
    check(asked == 1, "address: not looked up again within 30 s");
    answer = 0;
    h.update(L"a", 31);
    settle();
    check(h.update(L"a", 31.5) == 7 && h.failed(), "address: a failed lookup keeps the last one that worked");
    h.update(L"a", 35);
    settle();
    check(asked == 2, "address: no retry before 5 s");
    answer = 8;
    h.update(L"a", 37);
    settle();
    check(h.update(L"a", 37.5) == 8 && !h.failed(), "address: retried after 5 s, new address taken");
    hold = true;
    const auto t0 = std::chrono::steady_clock::now();
    const bool kept = h.update(L"a", 70) == 8 && h.update(L"a", 70.5) == 8;
    check(kept && std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(50),
          "address: a slow lookup holds nothing up");
    hold = false;
    settle();
    h.update(L"a", 71);
    hold = true;
    check(h.update(L"old", 72) == 0, "address: a new name starts from nothing");
    h.update(L"b", 72.5);
    hold = false;
    settle();
    check(h.update(L"b", 73) == 8, "address: a late answer for the old name is dropped");

    redux::GameClock clock;
    int reads = 0;
    const auto age = [&](uint32_t pid) { ++reads; return pid == 5 ? 900.0 : -1.0; };
    check(clock.update(0, 100, age) < 0 && reads == 0, "play time: no game");
    check(clock.update(5, 100, age) == 900 && clock.update(5, 160, age) == 960, "play time: from the game's own start");
    check(reads == 1, "play time: the start is read once");
    check(clock.update(6, 200, age) == 0 && clock.update(6, 210, age) == 10, "play time: unreadable game counts from first sight");
    check(clock.update(5, 300, age) == 900, "play time: another game has its own time");
    const double own = redux::processAge(GetCurrentProcessId());
    check(own >= 0 && own < 60 && redux::processAge(0) < 0, "play time: a real process's age");

    if (argc > 1) {  // the real log of failed checks: how many would still fail?
        std::ifstream f(argv[1]);
        std::string line;
        int all = 0, left = 0;
        while (std::getline(f, line)) {
            int sane, n;
            double p1, p2, e1, e2;
            unsigned rate, window;
            const size_t at = line.find("sane=");
            if (at == std::string::npos ||
                std::sscanf(line.c_str() + at, "sane=%d ping %lf/%lf encode %lf/%lf (n=%d) rate %u/%u", &sane, &p1, &p2, &e1,
                            &e2, &n, &rate, &window) != 8) continue;
            ++all;
            const bool rest = sane && rate > 0 && std::abs(p1 - p2) <= 0.505 &&
                              std::abs(double(rate) - window) <= std::max(2.0, rate * 0.1);
            if (!rest || !encodeAgrees(e1, e2)) ++left;
        }
        std::printf("log: %d failed checks before, %d with the new limit\n", all, left);
    }
    // The benchmark's frames: from the next one on, never the unfinished newest or one not shown
    struct T {
        uint32_t m_nFrameIndex, m_nNumFramePresents;
        double m_flSystemTimeInSeconds;
        float m_flNewFrameReadyMs, m_flNewPosesReadyMs, m_flCompositorRenderCpuMs, m_flTotalRenderGpuMs;
    };
    const T t[] = {{1, 1, 10.000, 5, 1, 1, 8}, {2, 1, 10.011, 5, 1, 1, 8}, {3, 0, 10.015, 5, 1, 1, 8},
                   {4, 2, 10.033, 6, 1, 1, 9}, {5, 1, 10.044, 5, 1, 1, 8}};
    redux::FrameFeed feed;
    feed.take(t, 3);
    check(feed.drain().empty(), "frames: none from the history at the start");
    feed.take(t, 5);
    check(feed.drain() == "2200,600,900,1", "frames: shown ones only, timed from the last shown");
    feed.take(t, 5);
    check(feed.drain().empty(), "frames: each sent once");

    // A game SteamVR has no GPU time of: the card's time is added, and shared out over the frames
    redux::FrameFeed bare;
    bare.take(t, 3, 7.5);
    bare.take(t, 5, 7.5);
    check(bare.drain() == "2200,600,1650,1", "gpu: the game's share added");
    check(std::fabs(redux::gpuMsPerFrame(71.2, 90) - 7.911) < 0.001 && std::fabs(redux::gpuMsPerFrame(120, 100) - 10) < 0.001,
          "gpu: time per frame from the load");
    check(std::isnan(redux::gpuMsPerFrame(NAN, 90)) && std::isnan(redux::gpuMsPerFrame(50, 0)), "gpu: none without a load or a rate");
    struct G {
        float m_flPreSubmitGpuMs, m_flPostSubmitGpuMs;
    };
    const G none[] = {{0, 0}, {0, 0}}, some[] = {{0, 0}, {9.4f, 0}};
    check(redux::gameGpuMissing(none, 2) && !redux::gameGpuMissing(some, 2) && !redux::gameGpuMissing(none, 0), "gpu: missing or not");

    // The stream's stamps, columns where the header puts them: id, submit, done (us, wrapping)
    const std::map<std::string, uint32_t> columns = {{"Present ID", 0}, {"App Submit", 4}, {"VrCompositor GPU Done", 8}};
    redux::GpuStamps stamps;
    const uint32_t a[][3] = {{7, 1000, 9000}, {8, 12000, 13300}, {9, 23000, 34500}, {10, 34000, 45600}, {11, 45000, 0}};
    stamps.take(reinterpret_cast<const unsigned char*>(a), 5, 12, columns);
    check(std::fabs(stamps.drain() - 11.5) < 0.001 && stamps.drain() == 0, "stamps: the highest, once, unfinished ones left");
    const uint32_t b[][3] = {{10, 34000, 45600}, {11, 45000, 57000}, {12, 0xfffffff0u, 1984}};
    stamps.take(reinterpret_cast<const unsigned char*>(b), 2, 12, columns);
    check(std::fabs(stamps.drain() - 11.4) < 0.001, "stamps: queued behind the last frame counts from its end");
    stamps.take(reinterpret_cast<const unsigned char*>(b), 3, 12, {});
    check(stamps.drain() == 0, "stamps: nothing without the columns");

    // The slowest frame gets the highest time; without the card's load the GPU time is below 0, never a false 0
    redux::FrameFeed high, unknown;
    high.take(t, 3, 7.5);
    high.take(t, 5, 7.5, 19.0);
    check(high.drain() == "2200,600,1900,1", "gpu: the highest on the slowest frame");
    unknown.take(t, 3, NAN);
    unknown.take(t, 5, NAN, 19.0);
    check(unknown.drain() == "2200,600,-1,1", "gpu: not known is not 0");

    // Refreshes SteamVR doesn't count, at 90 Hz, fed as the helper does: the last 256 frames, every 45
    struct M {
        uint32_t m_nFrameIndex, m_nNumFramePresents, m_nNumDroppedFrames;
        double m_flSystemTimeInSeconds;
    };
    struct Game {
        std::vector<M> f{{1, 1, 0, 100.0}};
        void frame(int refreshes, uint32_t presents = 1, uint32_t dropped = 0) {
            f.push_back({f.back().m_nFrameIndex + 1, presents, dropped, f.back().m_flSystemTimeInSeconds + refreshes / 90.0});
        }
        void steady(double sec) { for (int i = 0; i < sec * 90; ++i) frame(1); }
        redux::MissedFrames count() const {
            redux::MissedFrames m;
            for (size_t n = 2; n < f.size() + 45; n += 45) {
                const size_t end = std::min(n, f.size()), from = end > 256 ? end - 256 : 0;
                m.take(f.data() + from, static_cast<uint32_t>(end - from), 90);
            }
            return m;
        }
    };
    Game plain;
    plain.steady(16);
    plain.frame(2);          // one
    plain.frame(1, 2);
    plain.frame(2);          // shown twice: reprojected
    plain.frame(2, 1, 1);    // SteamVR counts it
    plain.frame(4);          // three
    plain.steady(3);
    check(plain.count().total() == 5 && plain.count().leftOut() == 0, "missed: one, three and SteamVR's own, not the reprojected");

    Game loading;  // half a minute of hitches, some of them long, then ten good seconds with one miss
    for (int i = 0; i < 30; ++i) {
        loading.steady(0.6);
        loading.frame(i % 3 == 0 ? 60 : 12);
        loading.frame(3);
    }
    loading.steady(10);  // a smooth loading screen, then the hitches of a game that loads on
    for (int i = 0; i < 20; ++i) loading.steady(0.3), loading.frame(7);
    loading.steady(17);
    loading.frame(2);
    loading.steady(3);
    check(loading.count().total() == 1 && loading.count().leftOut() > 200, "missed: none while a game starts up");

    Game level = plain;  // a level that loads later: hitches around a pause belong to it
    level.frame(3);
    level.steady(1);
    level.frame(90);
    level.steady(1);
    level.frame(5);
    level.steady(3);
    level.frame(2);
    level.steady(3);
    check(level.count().total() == 6 && level.count().leftOut() == 6, "missed: a later loading pause left out, the rest kept");

    Game standby = plain;  // the headset taken off: the game runs slowly and SteamVR counts it all as dropped
    redux::MissedFrames away = standby.count();
    const size_t worn = standby.f.size();
    for (int i = 0; i < 300; ++i) standby.frame(6, 1, 5);
    const auto feed2 = [&](size_t to, bool off) {
        const size_t from = to > 256 ? to - 256 : 0;
        away.take(standby.f.data() + from, static_cast<uint32_t>(to - from), 90, off);
    };
    for (size_t n = worn; n < standby.f.size(); n += 7) feed2(n, true);
    feed2(standby.f.size(), true);
    const size_t back = standby.f.size();
    standby.steady(3);
    standby.frame(2);
    standby.steady(3);
    for (size_t n = back; n < standby.f.size(); n += 45) feed2(n, false);
    feed2(standby.f.size(), false);
    check(away.total() == 6 && away.leftOut() > 1000, "missed: none from standby, and the count goes on after it");

    Game rough;  // never steady: counted all the same after two minutes
    for (int i = 0; i < 140; ++i) rough.steady(1), rough.frame(12);
    check(rough.count().started() && rough.count().total() > 100, "missed: a game that never gets steady still counts");

    // The top lists: highest first, ten at most, names cut and escaped; and the real system can be read
    std::vector<redux::ProcRow> rows = {{"a\"b", 1.0, 5}, {"big", 9.0, 2000}};
    check(redux::topJson(rows, true) == "[[\"big\",9.0],[\"a\\\"b\",1.0]]", "top: by CPU, quotes escaped");
    for (int i = 0; i < 20; ++i) rows.push_back({"p" + std::to_string(i), 0.0, double(i)});
    const std::string ram = redux::topJson(rows, false);
    check(std::count(ram.begin(), ram.end(), '[') == 11 && ram.compare(0, 8, "[[\"big\",") == 0, "top: ten at most");
    redux::TopProcs procs;
    const std::string first = procs.read(100.0);
    Sleep(200);
    const std::string second = procs.read(100.2);
    check(first.find("top_ram") != std::string::npos && first.find("top_cpu") == std::string::npos, "top: no CPU on the first reading");
    check(second.find("top_cpu") != std::string::npos && second.size() < 900, "top: both lists from the real system");

    check(redux::isStreamMic(L"Microphone (Steam Streaming Microphone)") &&
              !redux::isStreamMic(L"Headset Microphone (Earbuds - Chat)"), "mic: the stream's is told from the PC's own");
    redux::MicGuard guard;
    const auto times = [&](bool live, int own, double from, double to) {
        int n = 0;
        for (double t = from; t < to; t += 0.5) n += guard.due(live, own, t);
        return n;
    };
    check(times(false, 1, 0, 60) == 0 && times(true, 0, 60, 120) == 0 && times(true, -1, 120, 180) == 0,
          "mic guard: nothing without a stream, with the right one, or unread");
    check(times(true, 1, 200, 204.5) == 0 && times(false, 1, 204.5, 208) == 0, "mic guard: SteamVR closing is left alone");
    check(times(true, 1, 300, 305.5) == 1 && times(true, 0, 305.5, 400) == 0, "mic guard: put back once after 5 s");
    check(times(true, 1, 1000, 1500) == 3 && times(true, 1, 1500, 1605) == 0 && times(true, 1, 1605, 1700) > 0,
          "mic guard: gives way for ten minutes when something insists");

    redux::PeakBins bins(1000);  // 50 samples a bin
    for (int k = 0; k < 120; ++k) bins.add(k == 10 ? -0.5 : k == 60 ? 2.0 : 0.001);
    const std::vector<int> peaks = bins.take();
    bins.silence(30);
    const std::vector<int> rest = bins.take();
    check(peaks == std::vector<int>({500, 1000}) && rest == std::vector<int>({1}) && bins.take().empty(),
          "mic levels: one peak per 50 ms, capped, the rest kept for the next");
    check(redux::micPacket(peaks, 1) == "{\"redux_mic\":1,\"game\":1,\"peaks\":[500,1000]}" &&
              redux::asksForMic("{\"redux_panel\":1,\"mic\":1}") && !redux::asksForMic("{}"), "mic levels: the packets");

    // A device with one packet of sound, and then nothing, or gone for good as after a reset by Windows
    struct FakeMic final : IAudioCaptureClient {
        HRESULT after = S_OK;
        int packets = 1;
        float sound[4] = {0.1f, -0.5f, 0, 0};  // two samples, two channels
        HRESULT __stdcall QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
        ULONG __stdcall AddRef() override { return 1; }
        ULONG __stdcall Release() override { return 1; }
        HRESULT __stdcall GetNextPacketSize(UINT32* next) override {
            *next = packets > 0 ? 2 : 0;
            return packets > 0 ? S_OK : after;
        }
        HRESULT __stdcall GetBuffer(BYTE** data, UINT32* frames, DWORD* flags, UINT64*, UINT64*) override {
            *data = reinterpret_cast<BYTE*>(sound), *frames = 2, *flags = 0;
            return S_OK;
        }
        HRESULT __stdcall ReleaseBuffer(UINT32) override { return --packets, S_OK; }
    };
    WAVEFORMATEX format{};
    format.nChannels = 2, format.wBitsPerSample = 32;
    redux::PeakBins two(40);  // two samples a bin
    unsigned long long heard = 0;
    FakeMic quiet, gone;
    gone.after = AUDCLNT_E_DEVICE_INVALIDATED;
    check(redux::hear(&quiet, format, two, heard) && heard == 2 && two.take() == std::vector<int>({500}) &&
              redux::hear(&quiet, format, two, heard) && heard == 2,
          "mic levels: the loudest channel counts, and a quiet device is still there");
    check(!redux::hear(&gone, format, two, heard), "mic levels: a device Windows has reset is given up, not taken for silence");

    const int ownNow = redux::pcOwnMic();
    std::printf("      this PC records from %s\n", ownNow < 0 ? "nothing readable" : ownNow ? "a mic of its own" : "the stream");

    std::printf(bad ? "%d FAILED\n" : "all ok\n", bad);
    return bad != 0;
}
