#include "pc_link.h"

#include "json.h"
#include "metric_registry.h"

#include <dirent.h>
#include <algorithm>
#include <fstream>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>

using frame_perf_overlay::MetricStore;
using frame_perf_overlay::Reason;
namespace metric = frame_perf_overlay::metric;

namespace {

struct NumKey {
    const char* key;
    uint16_t id;
};

const NumKey kNumbers[] = {
    {"cpu", metric::kPcCpuPct},          {"cpu_temp", metric::kPcCpuTempC},   {"gpu", metric::kPcGpuPct},
    {"gpu_temp", metric::kPcGpuTempC},   {"vram", metric::kPcVramUsedGib},    {"vram_total", metric::kPcVramTotalGib},
    {"ram", metric::kPcRamUsedGib},      {"ram_total", metric::kPcRamTotalGib}, {"cpu_ms", metric::kPcCpuFrameMs},
    {"gpu_ms", metric::kPcGpuFrameMs},   {"fps", metric::kPcFps},             {"hz", metric::kPcDisplayHz},
    {"reproj", metric::kPcReprojPct},    {"lat_total", metric::kStreamTotalMs}, {"lat_p95", metric::kStreamTotalP95Ms},
    {"lat_game", metric::kStreamGameMs}, {"lat_encode", metric::kStreamEncodeMs}, {"lat_send", metric::kStreamSendMs},
    {"lat_network", metric::kStreamNetworkMs}, {"lat_decode", metric::kStreamDecodeMs},
    {"lat_wait", metric::kStreamWaitMs}, {"ping", metric::kStreamPingMs},     {"mbps", metric::kStreamMbps},
    {"gpu_fan", metric::kPcGpuFanRpm},   {"render_w", metric::kPcRenderW},    {"render_h", metric::kPcRenderH},
    {"vr_pct", metric::kPcRenderVrPct},  {"game_pct", metric::kPcRenderGamePct},
    {"game_sec", metric::kPcGameSeconds},
};

const NumKey kTexts[] = {
    {"cpu_name", metric::kPcCpuName}, {"gpu_name", metric::kPcGpuName}, {"game", metric::kPcGameName},
    {"ver", metric::kPcHelperVersion}};

#ifndef FRAME_PERF_OVERLAY_VERSION
#define FRAME_PERF_OVERLAY_VERSION "0.0.0"
#endif

/** @return major * 1000 + minor of "x.y.z", or -1 */
int majorMinor(const std::string& v) {
    int major = 0, minor = 0;
    if (std::sscanf(v.c_str(), "%d.%d", &major, &minor) != 2) return -1;
    return major * 1000 + minor;
}

}  // namespace

void setPcNa(MetricStore& store, Reason reason, double now) {
    for (const NumKey& k : kNumbers) store.setNa(k.id, reason, now);
    for (const NumKey& k : kTexts) store.setNa(k.id, reason, now);
    store.setNa(metric::kPcDropped, reason, now);
    store.setNa(metric::kPcDropRecent, reason, now);
}

bool applyPcPacket(const std::string& packet, MetricStore& store, double now) {
    JsonValue root;
    std::string error;
    if (packet.size() > 4096 || !parseJson(packet, root, error) || !root.isObject()) return false;
    const JsonValue* magic = root.get("redux_pc");
    if (magic == nullptr || !magic->isNumber() || magic->number != 1) return false;
    for (const NumKey& k : kNumbers) {
        const JsonValue* v = root.get(k.key);
        if (v != nullptr && v->isNumber() && std::isfinite(v->number)) store.setF32(k.id, v->number, now);
        else store.setNa(k.id, Reason::NotConnected, now);
    }
    for (const NumKey& k : kTexts) {
        const JsonValue* v = root.get(k.key);
        if (v != nullptr && v->isString() && !v->text.empty()) store.setText(k.id, v->text, now);
        else store.setNa(k.id, Reason::NotConnected, now);
    }
    // The helper's version against ours, by major.minor (a patch release of one side alone needs no update of the
    // other). Helpers before 1.1.0 send none: older
    const JsonValue* ver = root.get("ver");
    const int theirs = ver != nullptr && ver->isString() ? majorMinor(ver->text) : -1;
    const int ours = majorMinor(FRAME_PERF_OVERLAY_VERSION);
    store.setEnum(metric::kPcHelperMismatch, theirs == ours || ours < 0 ? 0 : theirs < ours ? 1 : 2, now);
    const JsonValue* dropped = root.get("dropped");
    if (dropped != nullptr && dropped->isNumber()) store.setI32(metric::kPcDropped, static_cast<int32_t>(dropped->number), now);
    else store.setNa(metric::kPcDropped, Reason::NotConnected, now);
    const JsonValue* recent = root.get("dropped_recent");
    store.setEnum(metric::kPcDropRecent, recent != nullptr && recent->isNumber() && recent->number != 0 ? 1 : 0, now);
    return true;
}

PcLink::~PcLink() {
    if (fd_ >= 0) ::close(fd_);
}

bool PcLink::open(double now) {
    if (fd_ >= 0) return true;
    if (now - lastOpenTry_ < 5.0) return false;
    lastOpenTry_ = now;
    const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(kPcLinkPort);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        std::fprintf(stderr, "[pc] Couldn't listen on UDP port %d\n", kPcLinkPort);
        ::close(fd);
        return false;
    }
    std::fprintf(stderr, "[pc] Listening for the PC helper on UDP port %d\n", kPcLinkPort);
    fd_ = fd;
    return true;
}

namespace {

/** The Frame runs vrlink (main thread "vrlinkrunthread") only while SteamVR on a PC streams to it. */
bool vrlinkRunning() {
    DIR* dir = ::opendir("/proc");
    if (dir == nullptr) return false;
    bool found = false;
    while (const dirent* e = ::readdir(dir)) {
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        std::ifstream comm(std::string("/proc/") + e->d_name + "/comm");
        std::string name;
        if (std::getline(comm, name) && name.rfind("vrlink", 0) == 0 && name != "vrlinkquery") {
            found = true;
            break;
        }
    }
    ::closedir(dir);
    return found;
}

}  // namespace

void PcLink::updateMissing(MetricStore& store, double now) {
    if (now - lastStreamLook_ >= 2.0) {
        lastStreamLook_ = now;
        if (!vrlinkRunning()) streamSince_ = 0.0;
        else if (streamSince_ <= 0.0) streamSince_ = now;
    }
    const bool missing = warnMissing_ && streamSince_ > 0.0 && now - std::max(heard_, streamSince_) > kMissingSec;
    store.setEnum(metric::kPcHelperMissing, missing ? 1 : 0, now);
}

void PcLink::poll(MetricStore& store, double now) {
    if (open(now)) {
        char buf[4097];
        std::string newest;
        for (int n = 0; n < 64; ++n) {
            const ssize_t got = ::recv(fd_, buf, sizeof(buf) - 1, 0);
            if (got <= 0) break;
            newest.assign(buf, static_cast<size_t>(got));
        }
        if (!newest.empty() && applyPcPacket(newest, store, now)) {
            if (!active_) std::fprintf(stderr, "[pc] PC helper connected\n");
            heard_ = now;
            active_ = true;
            updateMissing(store, now);
            return;
        }
    }
    if (now - heard_ > kExpireSec) {
        if (active_) std::fprintf(stderr, "[pc] PC helper went quiet\n");
        active_ = false;
        setPcNa(store, Reason::NotConnected, now);
    }
    updateMissing(store, now);
}
