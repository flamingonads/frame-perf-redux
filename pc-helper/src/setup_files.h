// The installer's file work that has to survive trouble: replacing the exe, and removing the uninstaller's own copy.
#pragma once

#include <windows.h>

#include <string>

namespace redux {

/**
 * Puts a copy of `from` at `to`, whole or not at all: a failure leaves the old file as it was. Retries for 3 s, since
 * a program that just ended can hold its exe for a moment.
 */
inline bool replaceFile(const std::wstring& from, const std::wstring& to, int tries = 20) {
    const std::wstring fresh = to + L".new";
    if (CopyFileW(from.c_str(), fresh.c_str(), FALSE)) {
        for (int k = 0; k < tries; ++k) {
            if (MoveFileExW(fresh.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
            Sleep(150);
        }
    }
    DeleteFileW(fresh.c_str());
    return false;
}

/**
 * Deletes an exe that is still running (this one) once it has ended: a hidden command prompt tries for about 20 s.
 * Windows' own way, deleting at the next restart, needs administrator rights.
 */
inline bool removeAfterExit(const std::wstring& path) {
    wchar_t system[MAX_PATH] = {};
    if (GetSystemDirectoryW(system, MAX_PATH) == 0) return false;
    // The path goes in through the environment, so nothing in it can be read as part of the command
    SetEnvironmentVariableW(L"FPR_SETUP_COPY", path.c_str());
    const std::wstring cmd = std::wstring(system) + L"\\cmd.exe";
    std::wstring line = L"\"" + cmd + L"\" /d /c for /l %i in (1,1,20) do @if exist \"%FPR_SETUP_COPY%\" "
                        L"(del /f /q \"%FPR_SETUP_COPY%\" & ping -n 2 127.0.0.1 >nul)";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(cmd.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, system, &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

}  // namespace redux
