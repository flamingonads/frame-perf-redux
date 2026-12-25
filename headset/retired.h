// Pictures the panel no longer shows, kept until SteamVR has surely let go of them.
#pragma once

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

/**
 * When the panel changes size it gets a new texture. SteamVR may still be drawing from the old one: until the new one
 * has been handed over, and for some frames after that. The old one is freed kKeepSec after that hand-over.
 * T needs destroy().
 */
template <typename T>
class Retired {
public:
    static constexpr double kKeepSec = 1.0;

    /** Takes a texture that is being replaced. */
    void add(std::unique_ptr<T> old) {
        if (old) items_.push_back({std::move(old), -1.0});
    }
    /** SteamVR took a newer texture just now. */
    void replaced(double now) {
        for (Item& i : items_) {
            if (i.replacedAt < 0) i.replacedAt = now;
        }
    }
    /** Frees what has been off the panel for long enough. */
    void freeDue(double now) {
        for (size_t k = 0; k < items_.size();) {
            if (items_[k].replacedAt < 0 || now - items_[k].replacedAt < kKeepSec) {
                ++k;
                continue;
            }
            items_[k].old->destroy();
            items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(k));
        }
    }
    /** Frees everything (after VR_Shutdown). */
    void freeAll() {
        for (Item& i : items_) i.old->destroy();
        items_.clear();
    }
    size_t size() const { return items_.size(); }

private:
    struct Item {
        std::unique_ptr<T> old;
        double replacedAt;  ///< when a newer one took its place on the panel, negative while none has
    };
    std::vector<Item> items_;
};
