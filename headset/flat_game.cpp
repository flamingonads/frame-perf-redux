#include "flat_game.h"

#include <dirent.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>

namespace {

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

/** The value of the first `"key"  "value"` pair at or after `from` in a Steam VDF file; `from` moves past it */
bool vdfValue(const std::string& text, const std::string& key, size_t& from, std::string& value) {
    const size_t at = text.find("\"" + key + "\"", from);
    if (at == std::string::npos) return false;
    const size_t open = text.find('"', at + key.size() + 2);
    if (open == std::string::npos) return false;
    value.clear();
    size_t i = open + 1;
    for (; i < text.size() && text[i] != '"'; ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) ++i;
        value += text[i];
    }
    from = i + 1;
    return true;
}

}  // namespace

FlatGameFinder::FlatGameFinder(std::string procRoot, std::string steamRoot)
    : procRoot_(std::move(procRoot)), steamRoot_(std::move(steamRoot)) {
    if (steamRoot_.empty()) {
        const char* home = std::getenv("HOME");
        steamRoot_ = std::string(home != nullptr ? home : "") + "/.local/share/Steam";
    }
}

std::string FlatGameFinder::launchedApp(int pid) const {
    const std::string cmdline = readFile(procRoot_ + "/" + std::to_string(pid) + "/cmdline");
    std::istringstream args(cmdline);
    std::string arg;
    if (!std::getline(args, arg, '\0')) return "";
    if (arg.substr(arg.find_last_of('/') + 1) != "reaper") return "";
    bool launch = false;
    while (std::getline(args, arg, '\0')) {
        if (arg == "--") break;  // the game's own command line follows
        if (arg == "SteamLaunch") launch = true;
        if (launch && arg.rfind("AppId=", 0) == 0) return arg.substr(6);
    }
    return "";
}

std::string FlatGameFinder::appName(const std::string& appId) const {
    if (appId.empty() || appId.find_first_not_of("0123456789") != std::string::npos) return "";
    if (appId == "250820") return "";  // SteamVR itself
    std::vector<std::string> libraries = {steamRoot_};
    const std::string folders = readFile(steamRoot_ + "/steamapps/libraryfolders.vdf");
    std::string path;
    for (size_t from = 0; vdfValue(folders, "path", from, path);) libraries.push_back(path);
    for (const std::string& library : libraries) {
        const std::string manifest = readFile(library + "/steamapps/appmanifest_" + appId + ".acf");
        size_t from = 0;
        std::string name;
        if (vdfValue(manifest, "name", from, name)) return name;
    }
    return "";
}

double FlatGameFinder::processAge(int pid) const {
    const std::string stat = readFile(procRoot_ + "/" + std::to_string(pid) + "/stat");
    const size_t paren = stat.rfind(')');  // the command name may hold spaces
    if (paren == std::string::npos) return -1.0;
    std::istringstream fields(stat.substr(paren + 1));
    std::string field;
    for (int n = 3; n < 22; ++n) fields >> field;  // 22 = start time, clock ticks since boot
    double ticks = -1.0, uptime = -1.0;
    fields >> ticks;
    std::istringstream(readFile(procRoot_ + "/uptime")) >> uptime;
    if (ticks < 0 || uptime < 0) return -1.0;
    const double age = uptime - ticks / static_cast<double>(sysconf(_SC_CLK_TCK));
    return age > 0 ? age : 0.0;
}

bool FlatGameFinder::find(double now, FlatGame& game) {
    if (pid_ != 0 && launchedApp(pid_) != appId_) {
        pid_ = 0;
        lastScan_ = -1e9;
    }
    if (pid_ == 0) {
        if (now - lastScan_ < kRescanSec) return false;
        lastScan_ = now;
        DIR* dir = opendir(procRoot_.c_str());
        if (dir == nullptr) return false;
        double youngest = 0.0;
        while (const dirent* entry = readdir(dir)) {
            const int pid = std::atoi(entry->d_name);
            if (pid <= 0) continue;
            const std::string appId = launchedApp(pid);
            if (appId.empty()) continue;
            const std::string name = appName(appId);
            const double age = processAge(pid);
            if (name.empty() || age < 0 || (pid_ != 0 && age >= youngest)) continue;
            pid_ = pid;
            appId_ = appId;
            name_ = name;
            youngest = age;
        }
        closedir(dir);
        if (pid_ == 0) return false;
    }
    const double age = processAge(pid_);
    if (age < 0) return false;
    game.name = name_;
    game.seconds = age;
    return true;
}
