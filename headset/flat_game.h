// Names the flat (non-VR) Steam game playing on the virtual screen (redux). SteamVR has no scene app for one, so
// this looks for Steam's launcher process ("reaper SteamLaunch AppId=N") and reads the name from the app manifest.
#pragma once

#include <string>
#include <vector>

struct FlatGame {
    std::string name;
    double seconds = 0.0;  ///< since Steam launched it
};

class FlatGameFinder {
public:
    /**
     * @param procRoot  /proc (a fixture folder in tests)
     * @param steamRoot Steam's folder; empty = $HOME/.local/share/Steam
     */
    explicit FlatGameFinder(std::string procRoot = "/proc", std::string steamRoot = "");

    /**
     * The newest running game that has a manifest. While one is known only its process is checked; with none,
     * the process list is scanned at most every kRescanSec.
     * @return false when no game is running
     */
    bool find(double now, FlatGame& game);

    static constexpr double kRescanSec = 3.0;

private:
    /** @return the AppId a launcher process was started for, "" when pid is not one */
    std::string launchedApp(int pid) const;
    /** @return the game's name from any Steam library, "" when it has none (non-Steam shortcuts, SteamVR) */
    std::string appName(const std::string& appId) const;
    /** @return seconds the process has been running, -1 when unreadable */
    double processAge(int pid) const;

    std::string procRoot_, steamRoot_;
    int pid_ = 0;
    std::string appId_, name_;
    double lastScan_ = -1e9;
};
