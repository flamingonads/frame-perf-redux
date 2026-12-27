// Checks for the PC helper: the encode time check, the headset's address lookup, the game's play time, the settings,
// the installer's file work, the processor's name and the graphs' gaps. Built and run by run.cmd
#include "encode_check.h"
#include "headset_address.h"
#include "game_clock.h"
#include "cpu_name.h"
#include "series.h"
#include "settings.h"
#include "setup_files.h"

#include <chrono>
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
    std::printf(bad ? "%d FAILED\n" : "all ok\n", bad);
    return bad != 0;
}
