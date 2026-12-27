// Finds the headset's address without holding up the sender.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>

namespace redux {

/**
 * Looks a host name up on its own thread, now and then, since the headset's address can change. A failed lookup
 * keeps the last address that worked and is tried again soon. A new name starts from nothing.
 */
class HeadsetAddress {
public:
    using Lookup = std::function<uint32_t(const std::wstring&)>;  ///< 0 = not found
    static constexpr double kRefreshSec = 30, kRetrySec = 5;

    explicit HeadsetAddress(Lookup lookup) : lookup_(std::move(lookup)) {}

    /** Call regularly while the address is needed. Never waits. @return the address to use, 0 while none is known */
    uint32_t update(const std::wstring& host, double now) {
        if (host != host_) {
            host_ = host;
            address_ = 0;
            failed_ = false;
            next_ = now;
            job_.reset();  // a lookup of the old name may still run: its answer is dropped
        }
        if (job_ && job_->done) {
            const uint32_t found = job_->address;
            job_.reset();
            failed_ = found == 0;
            if (found != 0) address_ = found;
            next_ = now + (failed_ ? kRetrySec : kRefreshSec);
        }
        if (!job_ && now >= next_) {
            job_ = std::make_shared<Job>();
            std::thread([job = job_, lookup = lookup_, host] {
                job->address = lookup(host);
                job->done = true;
            }).detach();
        }
        return address_;
    }

    uint32_t address() const { return address_; }
    bool failed() const { return failed_; }  ///< the last lookup found nothing

private:
    struct Job {
        std::atomic<uint32_t> address{0};
        std::atomic<bool> done{false};
    };
    Lookup lookup_;
    std::wstring host_;
    uint32_t address_ = 0;
    bool failed_ = false;
    double next_ = 0;
    std::shared_ptr<Job> job_;
};

}  // namespace redux
