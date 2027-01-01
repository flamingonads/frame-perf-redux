// Whether SteamVR on a PC streams to the Frame: for the "PC helper not connected" notice, and to tell a stream that
// ended from one whose numbers are only held up.
#pragma once

#include <string>
#include <utility>

/**
 * Finds vrlink, which the Frame runs (main thread "vrlinkrunthread") only while a PC streams to it. Finding it means
 * going through every process, so that happens only every kSearchSec while the answer is needed; once found, only
 * that one process is checked.
 */
class StreamFinder {
public:
    explicit StreamFinder(std::string procRoot = "/proc") : root_(std::move(procRoot)) {}

    static constexpr double kSearchSec = 10.0;
    static constexpr double kCheckSec = 2.0;

    /**
     * @param needed false: nothing is read and what was found is forgotten
     * @param searchSec how often to search while it is not found
     * @return since when the stream has been seen, 0 while there is none
     */
    double update(bool needed, double now, double searchSec = kSearchSec);

    int searches() const { return searches_; }  ///< for the tests

private:
    std::string root_;
    std::string pid_;  ///< vrlink's, empty while not found
    double since_ = 0.0;
    double lastSearch_ = -1e9;
    double lastCheck_ = -1e9;
    int searches_ = 0;

    bool isVrlink(const std::string& pid) const;
    std::string search();
};
