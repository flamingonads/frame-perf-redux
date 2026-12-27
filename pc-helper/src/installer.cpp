// frame-perf-redux PC helper: installer and uninstaller (see installer.h). Same look as the helper's window.
//
// Install: copies this exe to %LOCALAPPDATA%\Programs\Frame Perf Redux\fpr-helper.exe, writes the licenses,
// the vrmanifest and the settings, adds a Start menu shortcut and an entry in Windows' Installed apps, sets up
// SteamVR's autostart when asked, then starts the helper in the tray.
// Uninstall: undoes all of that, including the SteamVR registration and the settings.
//
// SteamVR keeps added manifests in Steam\config\appconfig.json and each app's autostart in
// Steam\config\vrappconfig\<app key>.vrappconfig. While SteamVR runs it owns those files and rewrites them when it
// quits, so the files are edited only while SteamVR is closed; while it runs, the installed helper registers itself
// through OpenVR instead, and the uninstaller asks for SteamVR to be closed first.
#include "installer.h"
#include "settings.h"
#include "setup_files.h"
#include "ui.h"

#include <windowsx.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <dwmapi.h>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace setup {
namespace {

constexpr uint32_t kText = 0xe6edf3, kMuted = 0x9198a1, kCard = 0x161b22, kTile = 0x11161d, kGreen = 0x2d723b,
                   kWarn = 0xd29922;
constexpr wchar_t kClass[] = L"FramePerfReduxSetup";
constexpr wchar_t kHelperClass[] = L"FramePerfReduxPcHelper";
constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FramePerfReduxPcHelper";
constexpr wchar_t kAppKey[] = L"frame-perf-redux.pc-helper";
constexpr wchar_t kExeName[] = L"fpr-helper.exe";
constexpr wchar_t kShortcutName[] = L"Frame Perf Redux PC helper.lnk";
constexpr float kW = 580, kH = 470;

enum class Screen { Choose, Done, Failed, ConfirmRemove, Removed };

struct State {
    bool uninstall = false;
    Screen screen = Screen::Choose;
    bool autostart = true, shortcut = true;
    std::wstring message;  // for Failed and for notes
    bool steamvrWasRunning = false;
    std::wstring dir;  // where to install (installer) or where it is installed (uninstaller)
    D2D1_RECT_F autoOn{}, autoOff{}, scOn{}, scOff{}, primary{}, secondary{}, change{};
};
State gS;
View gView;

// ---------- small helpers ----------

std::wstring knownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring s;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) s = p;
    CoTaskMemFree(p);
    return s;
}

std::wstring defaultInstallDir() { return knownFolder(FOLDERID_LocalAppData) + L"\\Programs\\Frame Perf Redux"; }

// Where an earlier install went (Windows' Installed apps entry), or empty
std::wstring registeredDir() {
    wchar_t buf[MAX_PATH] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kUninstallKey, L"InstallLocation", RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
        return L"";
    return buf;
}

// "Change...": a folder picker; the helper goes in a "Frame Perf Redux" folder inside the chosen one
void pickFolder(HWND owner) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Choose where to install the Frame Perf Redux PC helper");
    const std::wstring current = gS.dir.substr(0, gS.dir.find_last_of(L'\\'));
    IShellItem* start = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(current.c_str(), nullptr, IID_PPV_ARGS(&start)))) {
        dlg->SetFolder(start);
        start->Release();
    }
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                std::wstring p = path;
                while (p.size() > 3 && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
                const std::wstring leaf = p.substr(p.find_last_of(L'\\') + 1);
                gS.dir = _wcsicmp(leaf.c_str(), L"Frame Perf Redux") == 0 ? p : p + (p.back() == L'\\' ? L"" : L"\\") + L"Frame Perf Redux";
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
}
// The uninstaller's copy of itself in %TEMP%, which goes again when its window closes
std::wstring tempCopyPath() {
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    return std::wstring(tmp) + L"frame-perf-redux-uninstall.exe";
}

std::wstring settingsDir() { return knownFolder(FOLDERID_RoamingAppData) + L"\\frame-perf-redux"; }
std::wstring shortcutPath() { return knownFolder(FOLDERID_Programs) + L"\\" + kShortcutName; }

std::wstring selfPath() {
    wchar_t p[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return p;
}

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::string utf8(const std::wstring& w) {
    if (w.empty()) return "";
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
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

bool steamvrRunning() { return processRunning(L"vrserver.exe") || processRunning(L"vrmonitor.exe"); }

std::wstring programOf(DWORD pid) {
    wchar_t path[MAX_PATH] = {};
    DWORD size = MAX_PATH;
    if (HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        if (!QueryFullProcessImageNameW(proc, 0, path, &size)) path[0] = 0;
        CloseHandle(proc);
    }
    return path;
}

void startHelper(const std::wstring& exe) {
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + exe + L"\" --tray";
    const std::wstring dir = exe.substr(0, exe.find_last_of(L'\\'));
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

// Close a running helper (its window's close quits it); end it after 4 s if it doesn't go. Returns the program that
// ran, empty if none did
std::wstring stopHelper() {
    std::wstring ran;
    for (HWND h = FindWindowW(kHelperClass, nullptr); h; h = FindWindowW(kHelperClass, nullptr)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (ran.empty()) ran = programOf(pid);
        PostMessageW(h, WM_CLOSE, 0, 0);
        HANDLE proc = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
        if (!proc) break;
        if (WaitForSingleObject(proc, 4000) == WAIT_TIMEOUT) TerminateProcess(proc, 0);
        CloseHandle(proc);
    }
    // Then any helper process left (one without a window yet, or one that didn't answer): end it
    const DWORD self = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return ran;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) {
        if (e.th32ProcessID == self ||
            (_wcsicmp(e.szExeFile, kExeName) != 0 && _wcsicmp(e.szExeFile, L"redux-pc-helper.exe") != 0))  // new, old name
            continue;
        if (ran.empty()) ran = programOf(e.th32ProcessID);
        if (HANDLE proc = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, e.th32ProcessID)) {
            TerminateProcess(proc, 0);
            WaitForSingleObject(proc, 3000);
            CloseHandle(proc);
        }
    }
    CloseHandle(snap);
    return ran;
}

// Delete a file, retrying briefly (a process that just ended can hold it for a moment); failing that, at restart
void removeFile(const std::wstring& path) {
    for (int k = 0; k < 20; ++k) {
        if (DeleteFileW(path.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND) return;
        Sleep(150);
    }
    MoveFileExW(path.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
}

// Remove an (emptied) folder the same way
void removeFolder(const std::wstring& path) {
    for (int k = 0; k < 20; ++k) {
        if (RemoveDirectoryW(path.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND) return;
        Sleep(150);
    }
    MoveFileExW(path.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
}

std::string readFile(const std::wstring& path, bool* ok = nullptr) {
    std::ifstream f(path, std::ios::binary);
    if (ok) *ok = static_cast<bool>(f);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool writeFile(const std::wstring& path, const std::string& body) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << body;
    return static_cast<bool>(f);
}

std::wstring steamDir() {
    wchar_t buf[MAX_PATH] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, buf, &size) !=
        ERROR_SUCCESS)
        return L"";
    std::wstring s = buf;
    for (auto& c : s)
        if (c == L'/') c = L'\\';
    return s;
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\' || c == '"') out += '\\';
        out += c;
    }
    return out;
}

// appconfig.json: add or remove our manifest in "manifest_paths" (text edit, keeps the rest as it is)
bool editAppConfig(const std::wstring& manifest, bool add) {
    const std::wstring steam = steamDir();
    if (steam.empty()) return false;
    const std::wstring path = steam + L"\\config\\appconfig.json";
    bool exists = false;
    std::string t = readFile(path, &exists);
    const std::string entry = "\"" + jsonEscape(utf8(manifest)) + "\"";
    const size_t at = t.find(entry);
    if (add) {
        if (at != std::string::npos) return true;
        const size_t key = t.find("\"manifest_paths\"");
        const size_t open = key == std::string::npos ? std::string::npos : t.find('[', key);
        const size_t close = open == std::string::npos ? std::string::npos : t.find(']', open);
        if (close == std::string::npos) {
            if (exists && t.find_first_not_of(" \r\n\t{}") != std::string::npos) return false;  // unknown layout
            return writeFile(path, "{\n   \"manifest_paths\" : [\n      " + entry + "\n   ]\n}\n");
        }
        const size_t last = t.find_last_not_of(" \r\n\t", close - 1);
        if (last == open) t.insert(close, "\n      " + entry + "\n   ");
        else t.insert(last + 1, ",\n      " + entry);
        return writeFile(path, t);
    }
    // Remove every helper manifest, wherever it was (an older copy may have registered another folder); each entry
    // goes with the comma before it, or after it when it is first
    bool changed = false;
    for (const std::string tail : {std::string("fpr-helper.vrmanifest\""), std::string("redux-pc-helper.vrmanifest\"")})  // new, old name
    for (size_t hit = t.find(tail); hit != std::string::npos; hit = t.find(tail)) {
        const size_t start = t.rfind('"', hit);
        if (start == std::string::npos) break;
        size_t from = start, to = hit + tail.size();
        const size_t before = start == 0 ? std::string::npos : t.find_last_not_of(" \r\n\t", start - 1);
        if (before != std::string::npos && t[before] == ',') {
            from = before;
        } else {
            const size_t after = t.find_first_not_of(" \r\n\t", to);
            if (after != std::string::npos && t[after] == ',') to = after + 1;
        }
        t.erase(from, to - from);
        changed = true;
    }
    return !changed || writeFile(path, t);
}

std::wstring vrAppConfigPath() {
    const std::wstring steam = steamDir();
    return steam.empty() ? L"" : steam + L"\\config\\vrappconfig\\" + kAppKey + L".vrappconfig";
}

void writeSettings(bool autostart) {
    CreateDirectoryW(settingsDir().c_str(), nullptr);
    const std::wstring ini = settingsDir() + L"\\pc-helper.ini";
    WritePrivateProfileStringW(L"helper", L"start_with_steamvr", autostart ? L"1" : L"0", ini.c_str());
}

bool makeShortcut(const std::wstring& target) {
    IShellLinkW* link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) return false;
    link->SetPath(target.c_str());
    link->SetWorkingDirectory(gS.dir.c_str());
    link->SetDescription(L"Frame Perf Redux PC helper");
    link->SetIconLocation(target.c_str(), 0);
    IPersistFile* file = nullptr;
    bool ok = SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))) && SUCCEEDED(file->Save(shortcutPath().c_str(), TRUE));
    if (file) file->Release();
    link->Release();
    return ok;
}

void setString(HKEY k, const wchar_t* name, const std::wstring& v) {
    RegSetValueExW(k, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(v.c_str()), static_cast<DWORD>((v.size() + 1) * sizeof(wchar_t)));
}

void setDword(HKEY k, const wchar_t* name, DWORD v) {
    RegSetValueExW(k, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&v), sizeof(v));
}

std::string resourceText(int id) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!r) return "";
    HGLOBAL g = LoadResource(nullptr, r);
    return std::string(static_cast<const char*>(LockResource(g)), SizeofResource(nullptr, r));
}

// ---------- the work ----------

bool doInstall() {
    const std::wstring dir = gS.dir;
    const std::wstring exe = dir + L"\\" + kExeName;
    const std::wstring ran = stopHelper();
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    if (!redux::replaceFile(selfPath(), exe)) {
        if (!ran.empty()) startHelper(ran);  // the old one goes on
        gS.message = L"Couldn't copy the helper to " + dir + L".";
        return false;
    }
    writeFile(dir + L"\\LICENSES.txt", resourceText(2));
    // The vrmanifest; the helper rewrites the same file when it starts
    const std::string manifest =
        "{\n  \"source\": \"builtin\",\n  \"applications\": [{\n    \"app_key\": \"frame-perf-redux.pc-helper\",\n"
        "    \"launch_type\": \"binary\",\n    \"binary_path_windows\": \"fpr-helper.exe\",\n"
        "    \"arguments\": \"--steamvr\",\n    \"is_dashboard_overlay\": true,\n"
        "    \"strings\": { \"en_us\": { \"name\": \"Frame Perf Redux PC helper\",\n"
        "      \"description\": \"Sends this PC's stats and the stream latency to the Frame's performance panel.\" } }\n"
        "  }]\n}\n";
    const std::wstring manifestPath = dir + L"\\fpr-helper.vrmanifest";
    writeFile(manifestPath, manifest);
    writeSettings(gS.autostart);

    if (gS.shortcut) makeShortcut(exe);
    else DeleteFileW(shortcutPath().c_str());

    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        setString(k, L"DisplayName", L"Frame Perf Redux PC helper");
        setString(k, L"DisplayVersion", kVersion);
        setString(k, L"Publisher", L"frame-perf-redux");
        setString(k, L"URLInfoAbout", L"https://github.com/flamingonads/frame-perf-redux");
        setString(k, L"DisplayIcon", exe);
        setString(k, L"InstallLocation", dir);
        setString(k, L"UninstallString", L"\"" + exe + L"\" --uninstall");
        setDword(k, L"NoModify", 1);
        setDword(k, L"NoRepair", 1);
        WIN32_FILE_ATTRIBUTE_DATA a{};
        if (GetFileAttributesExW(exe.c_str(), GetFileExInfoStandard, &a)) setDword(k, L"EstimatedSize", a.nFileSizeLow / 1024 + 4);
        RegCloseKey(k);
    }

    // SteamVR autostart: write SteamVR's own files while it is closed; while it runs, the helper does it
    gS.steamvrWasRunning = steamvrRunning();
    if (!gS.steamvrWasRunning) {
        const std::wstring cfg = vrAppConfigPath();
        if (gS.autostart) {
            editAppConfig(manifestPath, false);  // drop older helper registrations first
            editAppConfig(manifestPath, true);
            if (!cfg.empty()) {
                SHCreateDirectoryExW(nullptr, cfg.substr(0, cfg.find_last_of(L'\\')).c_str(), nullptr);
                writeFile(cfg, "{\n   \"autolaunch\" : true,\n   \"last_launch_time\" : \"0\"\n}\n");
            }
        } else if (!cfg.empty()) {
            DeleteFileW(cfg.c_str());
        }
    }

    startHelper(exe);  // in the tray
    return true;
}

bool doUninstall() {
    if (steamvrRunning()) {
        gS.message = L"Please close SteamVR first, then press Remove again.";
        return false;
    }
    stopHelper();
    const std::wstring dir = gS.dir;
    editAppConfig(dir + L"\\fpr-helper.vrmanifest", false);
    const std::wstring cfg = vrAppConfigPath();
    if (!cfg.empty()) DeleteFileW(cfg.c_str());
    DeleteFileW(shortcutPath().c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);
    removeFile(settingsDir() + L"\\pc-helper.ini");
    removeFolder(settingsDir());
    for (const wchar_t* f : {kExeName, L"fpr-helper.vrmanifest", L"LICENSES.txt", L"reader-fails.log", L"connect.log", L"connect.previous.log", L"redux-pc-helper.exe", L"redux-pc-helper.vrmanifest"})
        removeFile(dir + L"\\" + f);
    removeFolder(dir);
    return true;
}

// ---------- the window ----------

float scaleOf(HWND hwnd) { return static_cast<float>(GetDpiForWindow(hwnd)) / 96.0f; }

void paint() {
    if (!gView.begin()) return;
    const float pad = 24;
    gView.appIcon(pad, 22, 56, true);
    gView.text(pad + 72, 48, L"Frame Perf Redux", 22, kText, true);
    std::wstring sub;
    switch (gS.screen) {
        case Screen::Choose: sub = std::wstring(L"PC helper ") + kVersion + L" · sends this PC's stats to the Frame's panel"; break;
        case Screen::Done: sub = L"Installed"; break;
        case Screen::Failed: sub = gS.uninstall ? L"Not removed yet" : L"Not installed"; break;
        case Screen::ConfirmRemove: sub = L"Remove the PC helper"; break;
        case Screen::Removed: sub = L"Removed"; break;
    }
    gView.text(pad + 72, 70, sub, 14, kMuted);

    float y = 100;
    const float cw = kW - 2 * pad;
    const float by = kH - 24 - 36;
    gS.primary = gS.secondary = {};
    const auto buttons = [&](const wchar_t* primary, const wchar_t* secondary) {
        float x = kW - pad;
        const float pw = gView.measure(primary, 14, true) + 44;
        x -= pw;
        gView.button(x, by, pw, 36, primary, true);
        gS.primary = D2D1::RectF(x, by, x + pw, by + 36);
        if (secondary) {
            const float sw = gView.measure(secondary, 14, false) + 44;
            x -= sw + 10;
            gView.button(x, by, sw, 36, secondary, false);
            gS.secondary = D2D1::RectF(x, by, x + sw, by + 36);
        }
    };
    const auto check = [&](float yy, const std::wstring& s, bool ok = true) {
        gView.fillRound(pad + 16, yy - 14, 18, 18, 9, ok ? kGreen : kWarn);
        gView.text(pad + 16 + 4.5f, yy, ok ? L"✓" : L"!", 12, kText, true);
        gView.text(pad + 44, yy, s, 15, kText);
    };

    if (gS.screen == Screen::Choose) {
        gView.fillRound(pad, y, cw, 78, 14, kCard);
        gView.text(pad + 16, y + 26, L"Install to", 15, kMuted);
        gView.fillRound(pad + 12, y + 36, cw - 24, 32, 8, kTile);
        const float chW = gView.measure(L"Change…", 13, false) + 28;
        const float chX = pad + cw - 12 - 4 - chW;
        // long paths: keep the end visible, it says the most
        std::wstring shown = gS.dir;
        while (shown.size() > 4 && gView.measure(shown, 13, false) > chX - (pad + 24) - 10) shown = L"…" + shown.substr(2);
        gView.text(pad + 24, y + 57, shown, 13, kText);
        gView.button(chX, y + 40, chW, 24, L"Change…", false);
        gS.change = D2D1::RectF(chX, y + 40, chX + chW, y + 64);
        y += 78 + 12;
        gView.fillRound(pad, y, cw, 148, 14, kCard);
        gView.text(pad + 16, y + 26, L"Options", 15, kMuted);
        const float r1 = y + 38;
        gView.text(pad + 16, r1 + 22, L"Start with SteamVR", 15, kText);
        gView.text(pad + 16, r1 + 40, L"opens in the tray when SteamVR starts, closes when it quits", 13, kMuted);
        gView.toggle(pad + cw - 16 - 108, r1 + 8, gS.autostart, gS.autoOn, gS.autoOff);
        const float r2 = r1 + 54;
        gView.text(pad + 16, r2 + 22, L"Start menu shortcut", 15, kText);
        gView.text(pad + 16, r2 + 40, L"to open the helper's window by hand", 13, kMuted);
        gView.toggle(pad + cw - 16 - 108, r2 + 8, gS.shortcut, gS.scOn, gS.scOff);
        buttons(L"Install", L"Cancel");
    } else if (gS.screen == Screen::Done) {
        gView.fillRound(pad, y, cw, 176, 14, kCard);
        check(y + 34, L"Helper installed");
        check(y + 66, gS.autostart ? L"Starts with SteamVR" : L"Starts by hand (from the Start menu)");
        check(y + 98, gS.shortcut ? L"Start menu shortcut" : L"No Start menu shortcut");
        std::wstring note = gS.autostart && gS.steamvrWasRunning
                                ? L"SteamVR is running: the helper finishes the SteamVR setup itself in a few seconds."
                                : L"The helper is now running in the tray.";
        gView.text(pad + 16, y + 134, note, 13, kMuted);
        gView.text(pad + 16, y + 154, L"Remove it any time in Windows Settings > Apps > Installed apps.", 13, kMuted);
        buttons(L"Close", nullptr);
    } else if (gS.screen == Screen::ConfirmRemove || gS.screen == Screen::Failed) {
        gView.fillRound(pad, y, cw, 150, 14, kCard);
        if (gS.uninstall) {
            gView.text(pad + 16, y + 30, L"This removes:", 15, kMuted);
            gView.text(pad + 16, y + 58, L"• the helper and its folder", 15, kText);
            gView.text(pad + 16, y + 84, L"• its Start menu shortcut and settings", 15, kText);
            gView.text(pad + 16, y + 110, L"• its entry in SteamVR's startup apps", 15, kText);
        } else {
            gView.text(pad + 16, y + 30, L"Something went wrong:", 15, kMuted);
        }
        if (!gS.message.empty()) gView.text(pad + 16, y + 138, gS.message, 13, kWarn);
        if (gS.uninstall) buttons(L"Remove", L"Cancel");
        else buttons(L"Close", nullptr);
    } else if (gS.screen == Screen::Removed) {
        gView.fillRound(pad, y, cw, 120, 14, kCard);
        check(y + 34, L"Helper removed");
        check(y + 66, L"Removed from SteamVR's startup apps");
        gView.text(pad + 16, y + 100, L"The Frame's panel is not affected; remove it on the headset if you want.", 13, kMuted);
        buttons(L"Close", nullptr);
    }
    gView.end();
}

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            gView.init(hwnd);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            paint();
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
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(hwnd, &p);
                const float k = scaleOf(hwnd), x = p.x / k, y = p.y / k;
                const bool hand = inside(gS.primary, x, y) || inside(gS.secondary, x, y) ||
                                  (gS.screen == Screen::Choose && (inside(gS.change, x, y) || inside(gS.autoOn, x, y) || inside(gS.autoOff, x, y) ||
                                                                   inside(gS.scOn, x, y) || inside(gS.scOff, x, y)));
                SetCursor(LoadCursorW(nullptr, hand ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONUP: {
            const float k = scaleOf(hwnd), x = GET_X_LPARAM(lp) / k, y = GET_Y_LPARAM(lp) / k;
            if (gS.screen == Screen::Choose) {
                if (inside(gS.change, x, y)) pickFolder(hwnd);
                else if (inside(gS.autoOn, x, y)) gS.autostart = true;
                else if (inside(gS.autoOff, x, y)) gS.autostart = false;
                else if (inside(gS.scOn, x, y)) gS.shortcut = true;
                else if (inside(gS.scOff, x, y)) gS.shortcut = false;
                else if (inside(gS.secondary, x, y)) DestroyWindow(hwnd);
                else if (inside(gS.primary, x, y)) {
                    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
                    gS.screen = doInstall() ? Screen::Done : Screen::Failed;
                }
            } else if (gS.screen == Screen::ConfirmRemove || (gS.screen == Screen::Failed && gS.uninstall)) {
                if (inside(gS.secondary, x, y)) DestroyWindow(hwnd);
                else if (inside(gS.primary, x, y)) {
                    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
                    gS.screen = doUninstall() ? Screen::Removed : Screen::Failed;
                }
            } else if (inside(gS.primary, x, y)) {
                DestroyWindow(hwnd);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

bool isSetupRun(int argc, wchar_t** argv) {
    for (int k = 1; k < argc; ++k)
        if (_wcsicmp(argv[k], L"--uninstall") == 0) return true;
    const std::wstring self = lower(selfPath());
    const std::wstring name = self.substr(self.find_last_of(L'\\') + 1);
    return name.find(L"installer") != std::wstring::npos || name.find(L"setup") != std::wstring::npos;
}

int runSetup(HINSTANCE inst, int argc, wchar_t** argv) {
    for (int k = 1; k < argc; ++k)
        if (_wcsicmp(argv[k], L"--uninstall") == 0) gS.uninstall = true;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    gS.dir = registeredDir();  // an update goes where the last install went, and starts with the choices made then
    const redux::SetupChoices choices =
        redux::setupChoices(!gS.dir.empty(), settingsDir() + L"\\pc-helper.ini", shortcutPath());
    gS.autostart = choices.autostart;
    gS.shortcut = choices.shortcut;
    if (gS.dir.empty()) gS.dir = defaultInstallDir();

    if (gS.uninstall) {
        // Windows runs the installed exe; it can't delete itself, so run a copy from %TEMP%
        const std::wstring self = lower(selfPath());
        if (self.rfind(lower(gS.dir), 0) == 0) {
            const std::wstring copy = tempCopyPath(), tmp = copy.substr(0, copy.find_last_of(L'\\') + 1);
            if (CopyFileW(selfPath().c_str(), copy.c_str(), FALSE)) {
                STARTUPINFOW si{sizeof(si)};
                PROCESS_INFORMATION pi{};
                std::wstring cmd = L"\"" + copy + L"\" --uninstall";
                if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, tmp.c_str(), &si, &pi)) {
                    CloseHandle(pi.hThread);
                    CloseHandle(pi.hProcess);
                    return 0;
                }
            }
        }
        gS.screen = Screen::ConfirmRemove;
    }

    HICON big = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
    HICON smallIcon = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hIcon = big;
    wc.hIconSm = smallIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    HWND hwnd = CreateWindowExW(0, kClass, gS.uninstall ? L"Remove Frame Perf Redux PC helper" : L"Install Frame Perf Redux PC helper",
                                style, CW_USEDEFAULT, CW_USEDEFAULT, 600, 500, nullptr, nullptr, inst, nullptr);
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    const UINT dpi = GetDpiForWindow(hwnd);
    RECT rc{0, 0, static_cast<LONG>(kW * dpi / 96), static_cast<LONG>(kH * dpi / 96)};
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi);
    SetWindowPos(hwnd, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (gS.uninstall && lower(selfPath()) == lower(tempCopyPath())) redux::removeAfterExit(selfPath());
    CoUninitialize();
    return 0;
}

}  // namespace setup
