// frame-perf-redux PC helper: install and uninstall, in the same exe.
// Named fpr-helper-installer.exe (as released; any name with "installer" or "setup"), the exe shows the installer; "--uninstall" (what Windows' Installed apps
// runs) shows the uninstaller. Otherwise it is the helper itself.
#pragma once
#include <windows.h>

namespace setup {
constexpr const wchar_t* kVersion = L"1.1.3";  // keep in step with kHelperVersion in main.cpp
/** @return true when this run is the installer or uninstaller (then runSetup does the work) */
bool isSetupRun(int argc, wchar_t** argv);
int runSetup(HINSTANCE inst, int argc, wchar_t** argv);
}  // namespace setup
