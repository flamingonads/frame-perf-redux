// The PC's busiest programs for the panel's top ten lists: CPU as % of one core and private working set in MiB, summed
// by name, the same way the headset lists its own. One system call, no process is opened.
#ifndef FPR_TOP_PROCS_H
#define FPR_TOP_PROCS_H

#include <windows.h>
#include <winternl.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace redux {

struct ProcRow {
    std::string name;
    double cpu = 0, mib = 0;
};

/** One JSON array of [name, value] pairs: the highest first, at most ten */
inline std::string topJson(std::vector<ProcRow> rows, bool byCpu) {
    std::sort(rows.begin(), rows.end(), [byCpu](const ProcRow& a, const ProcRow& b) {
        const double x = byCpu ? a.cpu : a.mib, y = byCpu ? b.cpu : b.mib;
        return x != y ? x > y : a.name < b.name;
    });
    if (rows.size() > 10) rows.resize(10);
    std::string out = "[";
    for (const ProcRow& r : rows) {
        std::string name;
        for (char c : r.name) {
            if (name.size() >= 24 && (static_cast<unsigned char>(c) & 0xC0) != 0x80) break;  // never inside a character
            if (static_cast<unsigned char>(c) < 32) continue;
            if (c == '"' || c == '\\') name += '\\';
            name += c;
        }
        char v[32];
        std::snprintf(v, sizeof(v), byCpu ? "%.1f" : "%.0f", byCpu ? r.cpu : r.mib);
        out += (out.size() > 1 ? ",[\"" : "[\"") + name + "\"," + v + "]";
    }
    return out + "]";
}

class TopProcs {
public:
    /** Forget the CPU baseline after a pause */
    void reset() {
        last_.clear();
        lastAt_ = 0;
    }

    /** @return ,"top_cpu":[...],"top_ram":[...] for the packet, empty if the processes can't be read */
    std::string read(double now) {
        using Query = LONG(NTAPI*)(ULONG, PVOID, ULONG, PULONG);
        static const Query query = reinterpret_cast<Query>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation")));
        if (query == nullptr) return {};
        ULONG need = 0;
        LONG status = 0;
        for (int tries = 0; tries < 4; ++tries) {
            status = query(5, buf_.data(), static_cast<ULONG>(buf_.size()), &need);
            if (status >= 0) break;
            buf_.resize(std::max<size_t>(need + 65536, buf_.size() * 2));
        }
        if (status < 0 || buf_.empty()) return {};
        const bool timed = lastAt_ > 0 && now > lastAt_;
        std::map<std::string, ProcRow> byName;
        std::map<std::pair<uintptr_t, long long>, long long> seen;
        for (size_t at = 0;;) {
            const Info* p = reinterpret_cast<const Info*>(buf_.data() + at);
            const uintptr_t pid = reinterpret_cast<uintptr_t>(p->pid);
            if (pid != 0 && p->name.Buffer != nullptr) {
                const long long ticks = p->user.QuadPart + p->kernel.QuadPart;  // 100 ns
                const std::pair<uintptr_t, long long> key{pid, p->created.QuadPart};
                seen[key] = ticks;
                std::wstring w(p->name.Buffer, p->name.Length / sizeof(wchar_t));
                if (w.size() > 4 && _wcsicmp(w.c_str() + w.size() - 4, L".exe") == 0) w.resize(w.size() - 4);
                char name[260] = {};
                WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), name, sizeof(name) - 1, nullptr,
                                    nullptr);
                ProcRow& row = byName[name];
                row.name = name;
                row.mib += p->privateSet.QuadPart / 1048576.0;
                const auto before = last_.find(key);
                if (timed && before != last_.end()) row.cpu += (ticks - before->second) / 1e5 / (now - lastAt_);
            }
            if (p->next == 0) break;
            at += p->next;
        }
        last_.swap(seen);
        lastAt_ = now;
        std::vector<ProcRow> rows;
        for (const auto& e : byName) rows.push_back(e.second);
        return (timed ? ",\"top_cpu\":" + topJson(rows, true) : std::string()) + ",\"top_ram\":" + topJson(rows, false);
    }

private:
    struct Info {  // the start of SYSTEM_PROCESS_INFORMATION
        ULONG next, threads;
        LARGE_INTEGER privateSet;
        ULONG hardFaults, threadsHigh;
        ULONGLONG cycles;
        LARGE_INTEGER created, user, kernel;
        UNICODE_STRING name;
        LONG priority;
        HANDLE pid;
    };
    std::vector<unsigned char> buf_ = std::vector<unsigned char>(1 << 19);
    std::map<std::pair<uintptr_t, long long>, long long> last_;
    double lastAt_ = 0;
};

}  // namespace redux
#endif
