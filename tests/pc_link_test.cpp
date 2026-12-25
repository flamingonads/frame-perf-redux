// The PC helper's packets after a pause: what queued up meanwhile must never show as if it were new.
#include "metric_registry.h"
#include "pc_link.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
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

    if (failures == 0) std::printf("pc-link-test: all passed\n");
    return failures == 0 ? 0 : 1;
}
