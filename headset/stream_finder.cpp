#include "stream_finder.h"

#include <dirent.h>

#include <fstream>

bool StreamFinder::isVrlink(const std::string& pid) const {
    std::ifstream comm(root_ + "/" + pid + "/comm");
    std::string name;
    return std::getline(comm, name) && name.rfind("vrlink", 0) == 0 && name != "vrlinkquery";
}

std::string StreamFinder::search() {
    ++searches_;
    std::string found;
    DIR* dir = ::opendir(root_.c_str());
    if (dir == nullptr) return found;
    while (const dirent* e = ::readdir(dir)) {
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        if (isVrlink(e->d_name)) {
            found = e->d_name;
            break;
        }
    }
    ::closedir(dir);
    return found;
}

double StreamFinder::update(bool needed, double now, double searchSec) {
    if (!needed) {
        pid_.clear();
        return since_ = 0.0;
    }
    if (!pid_.empty() && now - lastCheck_ >= kCheckSec) {
        lastCheck_ = now;
        if (!isVrlink(pid_)) pid_.clear();
    }
    if (pid_.empty() && now - lastSearch_ >= searchSec) {
        lastSearch_ = lastCheck_ = now;
        pid_ = search();
    }
    if (pid_.empty()) since_ = 0.0;
    else if (since_ <= 0.0) since_ = now;
    return since_;
}
