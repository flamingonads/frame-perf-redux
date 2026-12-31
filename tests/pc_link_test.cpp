// The PC helper's packets after a pause: what queued up meanwhile must never show as if it were new.
#include "metric_registry.h"
#include "pc_link.h"
#include "mic_levels.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>

using frame_perf_overlay::MetricStore;
namespace metric = frame_perf_overlay::metric;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void sleepFor(double s) { std::this_thread::sleep_for(std::chrono::duration<double>(s)); }

class Helper {
public:
    explicit Helper(int port) : fd_(::socket(AF_INET, SOCK_DGRAM, 0)) {
        to_.sin_family = AF_INET;
        to_.sin_port = htons(static_cast<uint16_t>(port));
        to_.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    }
    ~Helper() { ::close(fd_); }
    void raw(const std::string& text) {
        ::sendto(fd_, text.data(), text.size(), 0, reinterpret_cast<const sockaddr*>(&to_), sizeof(to_));
    }
    /** What the panel sent to the address the helper's packets come from */
    std::string heard() {
        char buf[256];
        const ssize_t got = ::recv(fd_, buf, sizeof(buf), MSG_DONTWAIT);
        return got > 0 ? std::string(buf, static_cast<size_t>(got)) : std::string();
    }
    /** About as long as a real one */
    void send(double cpu) {
        const std::string text = "{\"redux_pc\": 1, \"cpu\": " + std::to_string(cpu) + ", \"pad\": \"" +
                                 std::string(500, 'x') + "\"}";
        ::sendto(fd_, text.data(), text.size(), 0, reinterpret_cast<const sockaddr*>(&to_), sizeof(to_));
    }

private:
    int fd_;
    sockaddr_in to_{};
};

int freePort() {
    const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t n = sizeof(a);
    ::bind(fd, reinterpret_cast<sockaddr*>(&a), n);
    ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &n);
    ::close(fd);
    return ntohs(a.sin_port);
}

double cpu(const MetricStore& store) {
    return store.f32Or(metric::kPcCpuPct, -1);
}

}  // namespace

int main() {
    {
        PcMic mic;
        check(!readPcMic("{\"redux_pc\":1}", mic) && mic.peaks.empty(), "microphone levels");
        check(readPcMic("{\"redux_mic\":1,\"game\":1,\"peaks\":[500,0,2000]}", mic), "microphone levels");
        check(mic.game == 1 && mic.peaks == std::vector<float>({0.5f, 0.0f, 1.0f}), "microphone levels");
        check(readPcMic("{\"redux_mic\":1,\"peaks\":[1", mic) && mic.peaks.size() == 3, "microphone levels");  // cut off: nothing taken
        PeakReader reader;
        std::vector<short> sound(PeakReader::kPerBin + 10, 0);
        sound[5] = -32768, sound[PeakReader::kPerBin + 1] = 3277;
        std::vector<float> peaks;
        reader.add(sound.data(), sound.size(), peaks);
        check(peaks.size() == 1 && peaks[0] == 1.0f, "microphone levels");
        reader.add(sound.data() + 10, PeakReader::kPerBin - 10, peaks);
        check(peaks.size() == 2 && std::fabs(peaks[1] - 0.1f) < 0.001f, "microphone levels");
    }
    const int port = freePort();
    MetricStore store;
    PcLink link(port);
    link.setMissingWarning(false);
    Helper helper(port);
    link.poll(store, seconds());
    check(cpu(store) == -1, "nothing before the first packet");
    helper.send(1);
    link.poll(store, seconds());
    check(cpu(store) == 1, "one packet: shown");

    // The mic cards ask on the helper's own address and gets the levels, which leave the numbers alone
    link.askForMic();
    check(helper.heard() == "{\"redux_panel\":1,\"mic\":1}", "asked for the microphone");
    helper.raw("{\"redux_mic\":1,\"game\":0,\"peaks\":[250]}");
    helper.raw("{\"redux_mic\":1,\"game\":0,\"peaks\":[500]}");
    link.poll(store, seconds());
    const PcMic mic = link.takeMic();
    check(mic.peaks == std::vector<float>({0.25f, 0.5f}) && mic.game == 0 && cpu(store) == 1, "microphone levels arrive");
    check(link.takeMic().peaks.empty(), "microphone levels taken once");

    // A short pause: more than one read's worth waits, the newest one shows at once
    for (int k = 2; k <= 100; ++k) helper.send(k);
    link.poll(store, seconds());
    check(cpu(store) == 100, "after a short pause: the newest");

    // A long one: the queue filled up at its start, so everything in it is old
    for (int k = 0; k < 3000; ++k) helper.send(50);
    sleepFor(PcLink::kExpireSec + 0.3);
    link.poll(store, seconds());
    check(cpu(store) == -1, "after a long pause: nothing old");
    helper.send(7);
    link.poll(store, seconds());
    check(cpu(store) == 7, "the next packet shows");
    link.poll(store, seconds());
    check(cpu(store) == 7, "and stays between packets");

    // A frame time of minutes is a bad reading: the one before it stays
    helper.raw("{\"redux_pc\":1,\"cpu\":7,\"cpu_ms\":4.5,\"gpu_ms\":1999}");
    link.poll(store, seconds());
    helper.raw("{\"redux_pc\":1,\"cpu\":7,\"cpu_ms\":350000,\"gpu_ms\":2001}");
    link.poll(store, seconds());
    check(store.f32Or(metric::kPcCpuFrameMs, -1) == 4.5f && store.f32Or(metric::kPcGpuFrameMs, -1) == 1999.0f, "spikes ignored");

    // Frames: every packet's count, the newest one replaces only the numbers
    link.takeFrames();
    helper.raw("{\"redux_pc\":1,\"frames\":[1111,450,820,0]}");
    helper.raw("{\"redux_pc\":1,\"frames\":[2222,500,900,1,1111,440,810,0]}");
    link.poll(store, seconds());
    const std::vector<PcFrame> got = link.takeFrames();
    check(got.size() == 3 && link.sendsFrames(), "frames from both packets");
    check(got.size() == 3 && got[0].intervalMs == 11.11 && got[1].reprojected && got[1].gpuMs == 9.0, "frame values");
    check(link.takeFrames().empty(), "taken once");
    helper.send(7);
    link.poll(store, seconds());
    check(!link.sendsFrames(), "an older helper sends none");

    // The top lists stay between the packets that carry them
    helper.raw("{\"redux_pc\":1,\"top_cpu\":[[\"game\",91.5]],\"top_ram\":[[\"game\",4200],[\"a\\\"b\",10]],\"own_mic\":1}");
    helper.raw("{\"redux_pc\":1,\"cpu\":5}");
    link.poll(store, seconds());
    check(link.top().ownMic, "the PC's own mic is told");
    check(link.top().cpu.size() == 1 && link.top().ram.size() == 2 && link.top().ram[0].second == 4200, "top lists read");

    if (failures == 0) std::printf("pc-link-test: all passed\n");
    return failures == 0 ? 0 : 1;
}
