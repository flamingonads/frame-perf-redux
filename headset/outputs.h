// Which of the sound server's outputs are devices someone can listen on
#pragma once

#include <sstream>
#include <string>
#include <vector>

/**
 * @param list what `pactl list short sinks` prints
 * @return the devices' names. SteamOS puts a spatial sound step in front of every Android app, and that is listed as an
 *         output of its own ("Waydroid.<n>.spatialize_filter_chain.capture"): it only passes sound on to the speaker
 */
inline std::vector<std::string> outputsIn(const std::string& list) {
    std::vector<std::string> found;
    std::istringstream in(list);
    std::string line, id, name;
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        if (fields >> id >> name && name.find("filter_chain") == std::string::npos) found.push_back(name);
    }
    return found;
}

/** @return whether a line of `pactl subscribe` can change what the audio cards show. Clients come and go with every
 *  question asked, and playing sounds (sink inputs) are on none of the cards */
inline bool audioEvent(const std::string& line) {
    for (const char* what : {" on sink #", " on source #", " on source-output #", " on server", " on card #"}) {
        if (line.find(what) != std::string::npos) return true;
    }
    return false;
}

/** @return the output after `now`, the first one if `now` isn't a device, "" with nothing to switch to */
inline std::string nextOutput(const std::vector<std::string>& all, const std::string& now) {
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i] == now) return all.size() > 1 ? all[(i + 1) % all.size()] : "";
    }
    return all.empty() ? "" : all.front();
}
