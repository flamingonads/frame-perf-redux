#include "pc_link.h"

#include "sane_ms.h"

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
    {"vr_pct", metric::kPcRenderVrPct},  {"vr_auto_pct", metric::kPcRenderAutoPct},  {"game_pct", metric::kPcRenderGamePct},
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
    store.setEnum(metric::kPcHeld, 0, now);
    store.setEnum(metric::kPcGameOn, 0, now);
}

void holdPc(MetricStore& store, bool game, double now) {
    static constexpr uint16_t kSteady[] = {metric::kPcDisplayHz,     metric::kPcRenderW,       metric::kPcRenderH,
                                           metric::kPcRenderVrPct,   metric::kPcRenderAutoPct, metric::kPcRenderGamePct,
                                           metric::kPcGameSeconds};
    for (const NumKey& k : kNumbers) {
        if (std::find(std::begin(kSteady), std::end(kSteady), k.id) == std::end(kSteady))
            store.setNa(k.id, Reason::NotConnected, now);
    }
    store.setNa(metric::kPcDropped, Reason::NotConnected, now);
    store.setNa(metric::kPcDropRecent, Reason::NotConnected, now);
    store.setEnum(metric::kPcHeld, game ? 2 : 1, now);
}

bool readPcFrames(const std::string& packet, double at, std::vector<PcFrame>& frames) {
    JsonValue root;
    std::string error;
    if (packet.size() > 4096 || !parseJson(packet, root, error) || !root.isObject()) return false;
    const JsonValue* magic = root.get("redux_pc");
    const JsonValue* list = root.get("frames");
    if (magic == nullptr || !magic->isNumber() || magic->number != 1) return false;
    if (list == nullptr || list->type != JsonValue::Type::Array) return false;
    for (size_t i = 0; i + 3 < list->items.size(); i += 4) {
        double v[4];
        bool ok = true;
        for (int k = 0; k < 4; ++k) {
            const JsonValue& n = list->items[i + k];
            ok = ok && n.isNumber() && std::isfinite(n.number);
            v[k] = ok ? n.number : 0;
        }
        if (ok) frames.push_back({at, v[0] / 100, v[1] / 100, v[2] / 100, v[3] != 0});
    }
    return true;
}

void readPcTop(const std::string& packet, PcTop& top) {
    if (packet.find("\"top_ram\"") == std::string::npos) return;
    JsonValue root;
    std::string error;
    if (packet.size() > 4096 || !parseJson(packet, root, error) || !root.isObject()) return;
    const JsonValue* magic = root.get("redux_pc");
    if (magic == nullptr || !magic->isNumber() || magic->number != 1) return;
    const auto take = [&](const char* key, std::vector<std::pair<std::string, double>>& out) {
        const JsonValue* list = root.get(key);
        if (list == nullptr || list->type != JsonValue::Type::Array) return;
        out.clear();
        for (const JsonValue& row : list->items) {
            if (row.type != JsonValue::Type::Array || row.items.size() < 2) continue;
            const JsonValue &name = row.items[0], &value = row.items[1];
            if (name.isString() && value.isNumber() && std::isfinite(value.number)) out.push_back({name.text, value.number});
        }
    };
    take("top_cpu", top.cpu);
    take("top_ram", top.ram);
    const JsonValue* own = root.get("own_mic");
    top.ownMic = own != nullptr && own->isNumber() && own->number != 0;
    top.old = false;
    ++top.version;
}

bool readPcMic(const std::string& packet, PcMic& mic) {
    if (packet.rfind("{\"redux_mic\":1,", 0) != 0) return false;
    JsonValue root;
    std::string error;
    if (packet.size() > 4096 || !parseJson(packet, root, error) || !root.isObject()) return true;
    const JsonValue* game = root.get("game");
    if (game != nullptr && game->isNumber()) mic.game = game->number > 0 ? 1 : game->number < 0 ? -1 : 0;
    const JsonValue* peaks = root.get("peaks");
    if (peaks == nullptr || peaks->type != JsonValue::Type::Array) return true;
    for (const JsonValue& v : peaks->items)
        if (v.isNumber() && std::isfinite(v.number)) mic.peaks.push_back(static_cast<float>(std::clamp(v.number / 1000, 0.0, 1.0)));
    if (mic.peaks.size() > 200) mic.peaks.erase(mic.peaks.begin(), mic.peaks.end() - 200);  // nobody took them
    return true;
}

bool applyPcPacket(const std::string& packet, MetricStore& store, double now) {
    JsonValue root;
    std::string error;
    if (packet.size() > 4096 || !parseJson(packet, root, error) || !root.isObject()) return false;
    const JsonValue* magic = root.get("redux_pc");
    if (magic == nullptr || !magic->isNumber() || magic->number != 1) return false;
    for (const NumKey& k : kNumbers) {
        const JsonValue* v = root.get(k.key);
        const bool time = k.id == metric::kPcCpuFrameMs || k.id == metric::kPcGpuFrameMs ||
                          k.id == metric::kStreamTotalMs || k.id == metric::kStreamTotalP95Ms;
        if (time && v != nullptr && v->isNumber() && v->number > kMaxSaneMs) continue;  // keep the reading before it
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
    store.setEnum(metric::kPcHeld, 0, now);
    // The helper sends these two only while a game runs (up to 1.1.3 just the first)
    const auto has = [&](uint16_t id) {
        const auto* v = store.get(id);
        return v != nullptr && v->ok;
    };
    store.setEnum(metric::kPcGameOn, has(metric::kPcFps) || has(metric::kPcGameSeconds) ? 1 : 0, now);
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

bool PcLink::watchStream(double now, bool resumed) {
    // Looked for while the notice could come, and while the PC's numbers are on show
    const bool connected = active_ || held_ || streamOver_;
    streamSince_ = stream_.update(warnMissing_ || connected, now, streamSeen_ ? 1.0 : StreamFinder::kSearchSec);
    if (!connected || streamSince_ > 0.0) {
        streamSeen_ = connected;
        streamGone_ = -1.0;
        streamOver_ = false;
    } else if (streamSeen_) {
        if (streamGone_ < 0.0) streamGone_ = now;
        // After a pause it may have ended long ago: nothing to wait for
        if (!streamOver_ && (resumed || now - streamGone_ >= kStreamGoneSec)) {
            std::fprintf(stderr, "[pc] The stream ended\n");
            streamOver_ = true;
        }
    }
    return streamOver_;
}

void PcLink::quiet(MetricStore& store, double now, bool expired) {
    if (active_ && !streamOver_)
        std::fprintf(stderr, "[pc] PC helper went quiet%s\n", streamSeen_ ? ", the stream goes on" : "");
    const bool shown = active_ || held_;
    active_ = false;
    // Past kMissingSec the helper itself is gone, and the notice takes over
    held_ = shown && streamSeen_ && !streamOver_ && now - std::max(heard_, listeningSince_) <= kMissingSec;
    const bool lists = !top_.cpu.empty() || !top_.ram.empty();
    if (held_) {
        if (lists && !top_.old) top_.old = true, ++top_.version;
        noGameSince_ = -1.0;
        holdPc(store, gameRan_, now);
        return;
    }
    if (lists) top_ = {{}, {}, false, false, top_.version + 1};
    gameOn_ = false;
    setPcNa(store, Reason::NotConnected, now);
    if (expired) streamOver_ = false;  // the helper noticed too: what it sends next is a new stream
}

void PcLink::updateMissing(MetricStore& store, double now) {
    const bool missing = warnMissing_ && !active_ && streamSince_ > 0.0 &&
                         now - std::max({heard_, streamSince_, listeningSince_}) > kMissingSec;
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
bool receive(int fd, std::string& packet, double& age, sockaddr_in& from) {
    char buf[4097];
    alignas(cmsghdr) char control[128];
    iovec part{buf, sizeof(buf) - 1};
    msghdr msg{};
    msg.msg_name = &from;
    msg.msg_namelen = sizeof(from);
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

void PcLink::askForMic() {
    if (fd_ < 0 || !active_ || helperAddress_ == 0) return;
    static constexpr char kAsk[] = "{\"redux_panel\":1,\"mic\":1}";
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = helperAddress_;
    to.sin_port = helperPort_;
    ::sendto(fd_, kAsk, sizeof(kAsk) - 1, 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

void PcLink::poll(MetricStore& store, double now) {
    const bool resumed = now - lastPoll_ > 10.0;
    lastPoll_ = now;
    if (resumed && (active_ || held_)) listeningSince_ = now;
    const bool over = watchStream(now, resumed);
    if (open(now)) {
        // All of it: a few minutes of standby queue up hundreds. Once the queue is full the system drops the new
        // ones, so even the last one can be old
        std::string packet, newest;
        double age = 0.0;
        sockaddr_in from{}, sender{};
        for (int n = 0; n < 4096 && receive(fd_, packet, age, from); ++n) {
            if (packet.rfind("{\"redux_mic\"", 0) == 0) {
                if (age <= kExpireSec && from.sin_addr.s_addr == helperAddress_) readPcMic(packet, mic_);
                continue;
            }
            sender = from;
            // Every packet's frames count, not just the newest's. Kept to about a run's worth if nobody takes them
            if (age <= kExpireSec && !over && frames_.size() < 20000) sendsFrames_ = readPcFrames(packet, now - age, frames_);
            if (age <= kExpireSec && !over) readPcTop(packet, top_);
            newest.swap(packet);
        }
        if (over && !newest.empty() && age <= kExpireSec) heardBoot_ = bootSeconds() - age;  // but nothing to show
        if (!over && !newest.empty() && age <= kExpireSec && applyPcPacket(newest, store, now)) {
            if (!active_) std::fprintf(stderr, "[pc] PC helper connected\n");
            const auto* fps = store.get(metric::kPcFps);
            gameRan_ = fps != nullptr && fps->ok;
            held_ = false;
            // Only the helper itself says that a game closed, and for a few seconds on end. No numbers say nothing
            if (store.intOr(metric::kPcGameOn, 0) != 0) {
                gameOn_ = true;
                noGameSince_ = -1.0;
            } else if (gameOn_) {
                if (noGameSince_ < 0.0) noGameSince_ = now;
                if (now - noGameSince_ >= kGameGoneSec) gameOn_ = false;
                else store.setEnum(metric::kPcGameOn, 1, now);
            }
            helperAddress_ = sender.sin_addr.s_addr;
            helperPort_ = sender.sin_port;
            heard_ = now - age;
            heardBoot_ = bootSeconds() - age;
            active_ = true;
            updateMissing(store, now);
            return;
        }
    }
    const bool expired = bootSeconds() - heardBoot_ > kExpireSec;
    if (over || expired) quiet(store, now, expired);
    updateMissing(store, now);
}
