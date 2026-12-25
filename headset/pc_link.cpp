#include "pc_link.h"

#include "json.h"
#include "metric_registry.h"

#include <algorithm>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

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
    addr.sin_port = htons(static_cast<uint16_t>(port_));
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        std::fprintf(stderr, "[pc] Couldn't listen on UDP port %d\n", port_);
        ::close(fd);
        return false;
    }
    // Every packet carries the time it arrived (see poll)
    const int on = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_TIMESTAMP, &on, sizeof(on));
    std::fprintf(stderr, "[pc] Listening for the PC helper on UDP port %d\n", port_);
    fd_ = fd;
    return true;
}

void PcLink::updateMissing(MetricStore& store, double now) {
    // Only looked for while the notice could come: not with the helper connected or the warning switched off
    const double streamSince = stream_.update(warnMissing_ && !active_, now);
    const bool missing = streamSince > 0.0 && now - std::max(heard_, streamSince) > kMissingSec;
    store.setEnum(metric::kPcHelperMissing, missing ? 1 : 0, now);
}

namespace {

/** Unlike the main loop's clock, this one counts sleep: what was heard just before it is old on waking. */
double bootSeconds() {
    timespec t{};
    ::clock_gettime(CLOCK_BOOTTIME, &t);
    return static_cast<double>(t.tv_sec) + t.tv_nsec / 1e9;
}

/** Reads one waiting packet. @param age seconds since it arrived @return false if none is waiting */
bool receive(int fd, std::string& packet, double& age) {
    char buf[4097];
    alignas(cmsghdr) char control[128];
    iovec part{buf, sizeof(buf) - 1};
    msghdr msg{};
    msg.msg_iov = &part;
    msg.msg_iovlen = 1;
    msg.msg_control = control;
    msg.msg_controllen = sizeof(control);
    const ssize_t got = ::recvmsg(fd, &msg, 0);
    if (got <= 0) return false;
    packet.assign(buf, static_cast<size_t>(got));
    age = 0.0;
    for (cmsghdr* c = CMSG_FIRSTHDR(&msg); c != nullptr; c = CMSG_NXTHDR(&msg, c)) {
        if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_TIMESTAMP) continue;
        timeval at{}, now{};
        std::memcpy(&at, CMSG_DATA(c), sizeof(at));
        ::gettimeofday(&now, nullptr);
        age = std::max(0.0, static_cast<double>(now.tv_sec - at.tv_sec) + (now.tv_usec - at.tv_usec) / 1e6);
    }
    return true;
}

}  // namespace

void PcLink::poll(MetricStore& store, double now) {
    if (open(now)) {
        // All of it: a few minutes of standby queue up hundreds. Once the queue is full the system drops the new
        // ones, so even the last one can be old
        std::string packet, newest;
        double age = 0.0;
        for (int n = 0; n < 4096 && receive(fd_, packet, age); ++n) newest.swap(packet);
        if (!newest.empty() && age <= kExpireSec && applyPcPacket(newest, store, now)) {
            if (!active_) std::fprintf(stderr, "[pc] PC helper connected\n");
            heard_ = now - age;
            heardBoot_ = bootSeconds() - age;
            active_ = true;
            updateMissing(store, now);
            return;
        }
    }
    if (bootSeconds() - heardBoot_ > kExpireSec) {
        if (active_) std::fprintf(stderr, "[pc] PC helper went quiet\n");
        active_ = false;
        setPcNa(store, Reason::NotConnected, now);
    }
    updateMissing(store, now);
}
