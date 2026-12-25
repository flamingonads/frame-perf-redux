#include "game_clock.h"

#include <sys/stat.h>
#include <unistd.h>

#include <fstream>
#include <iterator>
#include <sstream>

double processAge(const std::string& procRoot, int pid) {
    const std::string dir = procRoot + "/" + std::to_string(pid);
    struct stat info {};
    if (pid <= 0 || ::stat(dir.c_str(), &info) != 0 || info.st_uid != ::getuid()) return -1.0;
    std::ifstream in(dir + "/stat", std::ios::binary);
    const std::string stat((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const size_t paren = stat.rfind(')');  // the command name may hold spaces
    if (paren == std::string::npos) return -1.0;
    std::istringstream fields(stat.substr(paren + 1));
    std::string field;
    for (int n = 3; n < 22; ++n) fields >> field;  // 22 = start time, clock ticks since boot
    double ticks = -1.0, uptime = -1.0;
    fields >> ticks;
    std::ifstream(procRoot + "/uptime") >> uptime;
    if (ticks < 0 || uptime < 0) return -1.0;
    const double age = uptime - ticks / static_cast<double>(sysconf(_SC_CLK_TCK));
    return age > 0 ? age : 0.0;
}
