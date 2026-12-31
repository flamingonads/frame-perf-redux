// Reads the state of autostart (a systemd user service) and switches it on and off.
// It only checks whether the unit and the link exist. Switching runs systemctl --user enable / disable
// in a child process, without a shell and without waiting for it (the UI never freezes).
#pragma once

#include <string>
#include <sys/types.h>

/**
 * The state of autostart, for the settings panel.
 */
struct AutostartStatus {
    enum class State {
        NotInstalled,  ///< the unit file is missing (the buttons are gray)
        Enabled,       ///< there is a link in steamvr.service.wants
        Disabled,      ///< there is a unit but no link
    };
    State state = State::NotInstalled;
    bool busy = false;    ///< systemctl is running
    bool failed = false;  ///< the last switch failed
};

/**
 * Reads the state of autostart and runs systemctl --user enable / disable in the background.
 */
class Autostart {
public:
    Autostart();
    ~Autostart();
    Autostart(const Autostart&) = delete;
    Autostart& operator=(const Autostart&) = delete;

    /**
     * Checks again whether the unit and the link exist (cheap, only two stat calls).
     * @return true if the state changed
     */
    bool refresh();

    /**
     * Starts switching on or off. Does nothing while one is running, without a unit, or if it is in that state already.
     * @param enable true for enable, false for disable
     * @return true if a child process was started
     */
    bool request(bool enable);

    /**
     * Collects the child process if it has ended (waitpid with WNOHANG) and takes over the result.
     * @return true if the state changed (needs a redraw)
     */
    bool poll();

    /** @return the current state */
    const AutostartStatus& status() const { return status_; }

    /** @return the unit file's path (for the README and the log) */
    const std::string& unitPath() const { return unitPath_; }

private:
    static constexpr const char* kUnitName = "fp-redux.service";

    std::string unitPath_;      ///< $XDG_CONFIG_HOME/systemd/user/fp-redux.service
    std::string linkPath_;      ///< $XDG_CONFIG_HOME/systemd/user/steamvr.service.wants/fp-redux.service
    std::string systemctl_;     ///< systemctl's absolute path (the child doesn't search PATH)
    AutostartStatus status_;
    pid_t child_ = -1;
    int errorPipe_ = -1;        ///< takes the child's standard error (the reason for a failure goes to the log)
    std::string childOutput_;
    bool requestedEnable_ = false;

    /**
     * Reads what the child has written so far (never blocks).
     */
    void drainPipe();
};
