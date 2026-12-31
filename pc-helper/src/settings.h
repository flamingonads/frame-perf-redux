// The helper's settings (%APPDATA%\frame-perf-redux\pc-helper.ini), shared by the helper and the installer.
#pragma once

#include <windows.h>

#include <string>

namespace redux {

struct Settings {
    std::wstring host = L"frame.local";
    std::wstring hostOnce;  ///< --to: used for this run, never saved
    bool autostart = false;
    bool headsetMic = false;  ///< keep the headset's microphone the default while streaming (only in the file)

    /** @return where to send */
    const std::wstring& target() const { return hostOnce.empty() ? host : hostOnce; }
    /** The address typed in the window: kept, and it ends --to */
    void setHost(const std::wstring& h) {
        host = h;
        hostOnce.clear();
    }
};

inline Settings loadSettings(const std::wstring& ini) {
    Settings s;
    wchar_t buf[256] = {};
    GetPrivateProfileStringW(L"helper", L"host", s.host.c_str(), buf, 256, ini.c_str());
    s.host = buf;
    s.autostart = GetPrivateProfileIntW(L"helper", L"start_with_steamvr", 0, ini.c_str()) != 0;
    s.headsetMic = GetPrivateProfileIntW(L"helper", L"headset_mic", 0, ini.c_str()) != 0;
    return s;
}

inline void saveSettings(const Settings& s, const std::wstring& ini) {
    WritePrivateProfileStringW(L"helper", L"host", s.host.c_str(), ini.c_str());
    WritePrivateProfileStringW(L"helper", L"start_with_steamvr", s.autostart ? L"1" : L"0", ini.c_str());
}

/** What the installer's two switches start at: On for a first install, the current choices for an update. */
struct SetupChoices {
    bool autostart = true, shortcut = true;
};
inline SetupChoices setupChoices(bool update, const std::wstring& ini, const std::wstring& shortcut) {
    SetupChoices c;
    if (!update) return c;
    c.autostart = GetPrivateProfileIntW(L"helper", L"start_with_steamvr", 1, ini.c_str()) != 0;
    c.shortcut = GetFileAttributesW(shortcut.c_str()) != INVALID_FILE_ATTRIBUTES;
    return c;
}

}  // namespace redux
