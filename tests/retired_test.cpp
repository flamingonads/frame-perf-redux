// The panel's old pictures: never freed while SteamVR can still show them.
#include "retired.h"

#include <cstdio>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}
int destroyed = 0;
struct Picture {
    void destroy() { ++destroyed; }
};
}  // namespace

int main() {
    Retired<Picture> retired;
    retired.add(nullptr);
    check(retired.size() == 0, "nothing to keep before the first picture");

    // The new size can't be handed over at first: the old picture is still the one on the panel
    retired.add(std::make_unique<Picture>());
    retired.freeDue(10);
    retired.freeDue(100);
    check(destroyed == 0, "kept for as long as nothing replaced it");
    retired.replaced(100);
    retired.freeDue(100.1);  // the panel can redraw every 0.1 s, or at once after a profile change
    check(destroyed == 0, "kept right after the change");
    // Another size change half a second later
    retired.add(std::make_unique<Picture>());
    retired.replaced(100.5);
    retired.freeDue(101.0);
    check(destroyed == 1 && retired.size() == 1, "the first goes a second after its own change");
    retired.freeDue(101.4);
    check(destroyed == 1, "the second not yet");
    retired.freeDue(101.5);
    check(destroyed == 2 && retired.size() == 0, "then the second");

    retired.add(std::make_unique<Picture>());
    retired.freeAll();
    check(destroyed == 3 && retired.size() == 0, "all freed at the end");
    if (failures == 0) std::printf("retired-test: all passed\n");
    return failures == 0 ? 0 : 1;
}
