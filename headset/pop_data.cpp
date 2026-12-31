#include "pop_data.h"

#include <dirent.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
std::string readText(const std::string& path) {
    FILE* f = path.empty() ? nullptr : std::fopen(path.c_str(), "r");
    if (f == nullptr) return "";
    char buf[1024];
    const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    std::string s(buf, n);
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

double readNumber(const std::string& path) {
    const std::string s = readText(path);
    if (s.empty()) return NAN;
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    return end == s.c_str() ? NAN : v;
}

std::vector<std::string> list(const std::string& dir) {
    std::vector<std::string> names;
    if (DIR* d = opendir(dir.c_str())) {
        while (const dirent* e = readdir(d)) {
            if (e->d_name[0] != '.') names.push_back(e->d_name);
        }
        closedir(d);
    }
    return names;
}

/** The counters of every real interface */
bool netBytes(NetCounters& out) {
    FILE* f = std::fopen("/proc/net/dev", "r");
    if (f == nullptr) return false;
    char line[512];
    out.clear();
    while (std::fgets(line, sizeof(line), f) != nullptr) {
        char name[64];
        unsigned long long r = 0, t = 0;
        if (std::sscanf(line, " %63[^:]: %llu %*u %*u %*u %*u %*u %*u %*u %llu", name, &r, &t) != 3) continue;
        if (std::strcmp(name, "lo") == 0) continue;
        out[name] = {r, t};
    }
    std::fclose(f);
    return true;
}

/** GPU time of each of a process's GPU clients, from the fds that are open on the GPU */
void gpuClients(int pid, std::map<std::string, unsigned long long>& out) {
    const std::string proc = "/proc/" + std::to_string(pid);
    for (const std::string& fd : list(proc + "/fd")) {
        char target[64];
        const ssize_t n = readlink((proc + "/fd/" + fd).c_str(), target, sizeof(target) - 1);
        if (n <= 0) continue;
        target[n] = 0;
        if (std::strncmp(target, "/dev/dri/", 9) != 0) continue;
        const std::string info = readText(proc + "/fdinfo/" + fd);
        const size_t id = info.find("drm-client-id:"), ns = info.find("drm-engine-gpu:");
        if (id == std::string::npos || ns == std::string::npos) continue;
        const std::string key = std::to_string(pid) + ":" + std::to_string(std::strtoull(info.c_str() + id + 14, nullptr, 10));
        out[key] = std::strtoull(info.c_str() + ns + 15, nullptr, 10);
    }
}
}  // namespace

std::pair<double, double> busiestRate(const NetCounters& before, const NetCounters& after, double dt) {
    double down = 0, up = 0;
    for (const auto& a : after) {
        const auto b = before.find(a.first);
        // a new interface, or a counter that went back, has nothing to compare with
        if (b == before.end() || a.second.first < b->second.first || a.second.second < b->second.second) continue;
        down = std::max(down, static_cast<double>(a.second.first - b->second.first) * 8 / 1e6 / dt);
        up = std::max(up, static_cast<double>(a.second.second - b->second.second) * 8 / 1e6 / dt);
    }
    return {down, up};
}

double shareWatts(std::vector<UsageRow>& rows, double cpuW, double gpuW) {
    double cpu = 0, gpu = 0, shared = 0;
    for (const UsageRow& r : rows) {
        cpu += r.cpu;
        gpu += std::max(0.0, r.gpu);
    }
    for (UsageRow& r : rows) {
        r.watts = (cpu > 0 && cpuW > 0 ? cpuW * r.cpu / cpu : 0) + (gpu > 0 && gpuW > 0 ? gpuW * std::max(0.0, r.gpu) / gpu : 0);
        shared += r.watts;
    }
    std::stable_sort(rows.begin(), rows.end(), [](const UsageRow& a, const UsageRow& b) { return a.watts > b.watts; });
    if (rows.size() > static_cast<size_t>(kUsageRows)) rows.resize(kUsageRows);
    return shared;
}

void PopData::findPaths() {
    found_ = true;
    for (const std::string& h : list("/sys/class/hwmon")) {
        for (int i = 1; i <= 4; ++i) {
            const std::string base = "/sys/class/hwmon/" + h + "/power" + std::to_string(i);
            const std::string label = readText(base + "_label");
            if (label == "vph") vph_ = base + "_input";
            if (label == "gfx") gfx_ = base + "_input";
            for (int k = 0; k < 3; ++k) {
                if (label == "apc" + std::to_string(k)) apc_[k] = base + "_input";
            }
        }
    }
    for (const std::string& d : list("/sys/bus/iio/devices")) {
        const std::string base = "/sys/bus/iio/devices/" + d + "/";
        if (access((base + "in_current_pm8550b_iin_fb_input").c_str(), R_OK) != 0) continue;
        usbA_ = base + "in_current_pm8550b_iin_fb_input";
        usbV_ = base + "in_voltage_pm8550b_usb_sns_v_div_16_input";
        break;
    }
    for (const std::string& p : list("/sys/class/power_supply")) {
        const std::string base = "/sys/class/power_supply/" + p + "/";
        if (readText(base + "type") == "Battery" && access((base + "current_now").c_str(), R_OK) == 0) battery_ = base;
        if (p.rfind("tcpm-source-psy", 0) == 0) source_ = base;
    }
}

void PopData::record(bool worn, double now) {
    if (scanning_.valid() && scanning_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        UsageSample s = scanning_.get();
        if (s.dt > 0) samples_.push_back(std::move(s));
        while (!samples_.empty() && samples_.front().t <= now - kUsageWindowSec) samples_.pop_front();
        usage_ = summarize(samples_);
        ++version_;
    }
    if (!worn) return;
    if (!found_) findPaths();
    if (!scanning_.valid() && now >= nextScan_) {
        nextScan_ = now + 3.0;
        scanning_ = std::async(std::launch::async, [this, now] { return scan(now); });
    }
    if (now < nextRecord_) return;
    nextRecord_ = now + 2.0;
    PowerNow p;
    p.usedW = readNumber(vph_) / 1e6;
    const bool plugged = readNumber(source_ + "online") > 0;
    if (plugged) {
        p.inV = readNumber(usbV_) / 1e6;
        p.inA = readNumber(usbA_) / 1e6;
        p.inW = p.inV * p.inA;
        p.offeredV = readNumber(source_ + "voltage_now") / 1e6;
        p.offeredA = readNumber(source_ + "current_max") / 1e6;
        p.offeredW = p.offeredV * p.offeredA;
    }
    p.batteryV = readNumber(battery_ + "voltage_now") / 1e6;
    p.batteryW = p.batteryV * readNumber(battery_ + "current_now") / 1e6;
    p.batteryPct = readNumber(battery_ + "capacity");
    p.fullMah = readNumber(battery_ + "charge_full") / 1000;
    p.designMah = readNumber(battery_ + "charge_full_design") / 1000;
    p.tempC = readNumber(battery_ + "temp") / 10;
    p.cycles = readNumber(battery_ + "cycle_count");
    now_ = p;
    used_.push(now, p.usedW, kBelowGraphSec);
    in_.push(now, plugged ? p.inW : 0.0, kBelowGraphSec);

    for (int k = 0; k < 2; ++k) signal_[k].push(now, dbm_[k], kBelowGraphSec);

    NetCounters net;
    if (netBytes(net)) {
        const double dt = now - lastRecord_;
        // After a gap (sleep) there is no rate
        if (lastRecord_ >= 0 && dt > 0 && dt < 5) {
            const std::pair<double, double> rate = busiestRate(net_, net, dt);
            down_.push(now, rate.first, kBelowGraphSec);
            up_.push(now, rate.second, kBelowGraphSec);
        }
        net_.swap(net);
        lastRecord_ = now;
    }
    ++version_;
}

UsageSample PopData::scan(double now) {
    UsageSample out;
    out.t = now;
    double dt = lastScan_ < 0 ? 0 : now - lastScan_;
    if (dt <= 0 || dt > 10) {  // the first reading, or one after a break: only something to compare with
        dt = 0;
        scanner_.reset();
        gpuNs_.clear();
    }
    lastScan_ = now;
    ProcessListOptions options;
    options.cpuMax = options.ramMax = 100000;  // every process
    const ProcessLists& lists = scanner_.scan(now, options);

    std::map<std::string, unsigned long long> gpuNow;
    std::map<std::string, std::string> gpuName;
    for (const ProcessRow& r : lists.byRam) {
        std::map<std::string, unsigned long long> clients;
        gpuClients(r.pid, clients);
        for (const auto& c : clients) {
            gpuNow[c.first] = c.second;
            gpuName[c.first] = r.name;
        }
    }
    if (dt > 0 && lists.cpuValid) {
        std::map<std::string, UsageSample::Process> byName;
        for (const ProcessRow& r : lists.byCpu) byName[r.name].cpu += r.cpuCorePct;
        for (const auto& c : gpuNow) {
            const auto before = gpuNs_.find(c.first);
            UsageSample::Process& p = byName[gpuName[c.first]];
            p.gpu = std::max(p.gpu, 0.0);
            if (before != gpuNs_.end() && c.second >= before->second) p.gpu += static_cast<double>(c.second - before->second) / 1e7 / dt;
        }
        for (auto& p : byName) {
            p.second.name = p.first;
            if (p.second.cpu > 0 || p.second.gpu > 0) out.processes.push_back(std::move(p.second));
        }
        out.dt = dt;
        out.cpuW = (readNumber(apc_[0]) + readNumber(apc_[1]) + readNumber(apc_[2])) / 1e6;
        out.gpuW = readNumber(gfx_) / 1e6;
        out.usedW = readNumber(vph_) / 1e6;
    }
    gpuNs_ = std::move(gpuNow);
    return out;
}

Usage summarize(const std::deque<UsageSample>& samples) {
    struct Sum {
        double cpu = 0, gpu = 0;
        bool gpuRead = false;
    };
    std::map<std::string, Sum> sums;
    double seconds = 0, cpuWs = 0, gpuWs = 0, usedWs = 0;
    for (const UsageSample& s : samples) {
        seconds += s.dt;
        if (s.cpuW == s.cpuW) cpuWs += s.cpuW * s.dt;
        if (s.gpuW == s.gpuW) gpuWs += s.gpuW * s.dt;
        if (s.usedW == s.usedW) usedWs += s.usedW * s.dt;
        for (const UsageSample::Process& p : s.processes) {
            Sum& sum = sums[p.name];
            sum.cpu += p.cpu * s.dt;
            if (p.gpu >= 0) sum.gpu += p.gpu * s.dt, sum.gpuRead = true;
        }
    }
    Usage u;
    if (seconds <= 0) return u;
    for (const auto& s : sums) {
        u.rows.push_back({s.first, s.second.cpu / seconds, s.second.gpuRead ? s.second.gpu / seconds : -1.0, 0});
    }
    u.sharedW = shareWatts(u.rows, cpuWs / seconds, gpuWs / seconds);
    u.usedW = usedWs / seconds;
    u.seconds = seconds;
    return u;
}
