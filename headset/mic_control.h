// The microphone's mute and level, for the whole headset and for the Android game alone, through pactl on a thread
// of its own so that drawing never waits for it
#pragma once

#include "touch_card.h"

#include <deque>
#include <mutex>
#include <thread>

class MicControl {
public:
    MicControl();
    ~MicControl();
    /** Read the state while someone can see it: at once, and then when the sound server says it changed */
    void want(bool wanted);
    void send(const MicCommand& command);
    MicState state();

private:
    void run();
    void wake();
    std::thread thread_;
    std::mutex mutex_;
    int wake_;  ///< an eventfd: the thread waits on it and on the watcher together
    std::deque<MicCommand> queue_;
    MicState state_;
    bool wanted_ = false, quit_ = false;
};
