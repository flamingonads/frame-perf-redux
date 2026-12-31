// The wireless state: Steam Link's direct link (the interface where the Frame is the AP) and the home Wi-Fi (where it is
// a client). Reads nl80211 directly through libnl (never starts iw). Interfaces are told apart not by name but by
// their nl80211 type (AP / client). MAC addresses and SSIDs are never taken out.
#pragma once

#include <string>

struct nl_sock;

/**
 * What was read. NaN where a value is unknown.
 * Holds the direct link's values if someone is on it, otherwise those of the home Wi-Fi's AP.
 */
struct WifiInfo {
    bool interfaceUp = false;   ///< there is an interface for the direct link or the home Wi-Fi
    bool connected = false;     ///< connected through one of them
    bool homeWifi = false;      ///< true for the home Wi-Fi (a client of an AP), false for the direct link
    double signalDbm;           ///< signal strength (dBm. Direct link: avg ack signal, home Wi-Fi: signal)
    double txLinkMbps;          ///< link rate from the Frame to the other side (PC / AP)
    double rxLinkMbps;          ///< link rate from the other side to the Frame
    double rxMbps;              ///< what really comes in (other side to Frame, the video is here)
    double txMbps;              ///< what really goes out (Frame to other side)

    WifiInfo();
};

/** One interface (a Network widget set to Dongle or Home). NaN / 0 / empty where there's no value. */
struct AdapterInfo {
    bool present = false;    ///< the interface exists
    bool connected = false;  ///< it has a peer (a station on the AP, or the access point we're on)
    std::string ifName;
    std::string ip;          ///< first IPv4 address, empty if none
    double rxMbps;           ///< from /sys/class/net/<if>/statistics, NaN on the first read
    double txMbps;
    double txLinkMbps;
    double rxLinkMbps;
    double signalDbm;
    int freqMhz = 0;   ///< control channel; 0 = unknown
    int widthMhz = 0;  ///< 0 = unknown

    AdapterInfo();
};

/** Both interfaces from one read. */
struct WifiAdapters {
    AdapterInfo dongle;  ///< nl80211 type AP
    AdapterInfo home;    ///< nl80211 type station
};

/** @return the channel number for a frequency (2.4 / 5 / 6 / 60 GHz), 0 if unknown */
int channelFromFreq(int freqMhz);

/**
 * @return the band for a frequency, as a frame_perf_overlay::WifiBand value (core/metric_registry.h): 0 unknown,
 *         1 2.4 GHz, 2 5 GHz, 3 6 GHz, 4 60 GHz. A plain number so this file needs nothing from core/.
 */
unsigned bandFromFreq(int freqMhz);

/**
 * @param nl80211Width an enum nl80211_chan_width value
 * @return the width in MHz, 0 if unknown
 */
int widthMhzFromNl80211(unsigned nl80211Width);

/** @return the combined link: the dongle if it has a peer, else home Wi-Fi (what WifiLink::read returns) */
WifiInfo combineAdapters(const WifiAdapters& adapters);

/**
 * Keeps one nl80211 socket and asks for interface and station information. Never writes (changes no settings).
 */
class WifiLink {
public:
    WifiLink() = default;
    ~WifiLink();
    WifiLink(const WifiLink&) = delete;
    WifiLink& operator=(const WifiLink&) = delete;

    /**
     * Reads the station information of the direct link, or else the home Wi-Fi, and the traffic (since the last read).
     * @param now the time now (s, monotonic)
     * @return what was read
     */
    WifiInfo read(double now);

    /**
     * Reads both interfaces: each one's station (signal, link rates), byte counters, and from the last interface
     * scan its channel, width and IPv4 address. read() is combineAdapters() of this.
     * @param now monotonic seconds
     */
    WifiAdapters readAdapters(double now);

    /**
     * Starts the traffic figures over (after a pause in reading, so it doesn't give the pause's average). The next read's are NaN.
     */
    void resetCounters() {
        apCounters_.lastTime = -1.0;
        stationCounters_.lastTime = -1.0;
    }

private:
    /** Reading one interface's statistics, with the last values. */
    struct Counters {
        std::string name;  ///< the interface's name (opened again if it changes)
        int rxFd = -1;
        int txFd = -1;
        double lastTime = -1.0;
        unsigned long long lastRx = 0;
        unsigned long long lastTx = 0;
        double rxMbps;
        double txMbps;

        Counters();
    };

    /** An interface found by its nl80211 type. */
    struct Interface {
        unsigned ifindex = 0;  ///< 0 if there is none
        std::string name;
        int freqMhz = 0;   ///< only while the interface is on a channel
        int widthMhz = 0;
        std::string ip;    ///< first IPv4 address at the last scan
    };

    nl_sock* socket_ = nullptr;
    int family_ = -1;
    double lastDiscover_ = -1.0;  ///< when the interfaces were last looked for
    Interface ap_;                ///< direct link (AP)
    Interface station_;           ///< home Wi-Fi (client)
    Counters apCounters_;
    Counters stationCounters_;

    /**
     * Sets up the nl80211 socket (after a failure the next read makes a new one).
     * @return true if it can be used
     */
    bool ensureSocket();

    /**
     * Finds one AP and one client in nl80211's list of interfaces (a GET_INTERFACE dump).
     */
    void discoverInterfaces();

    /**
     * Sends an nl80211 message and takes the answers through callback. A failure marks the socket for making anew.
     * @param command NL80211_CMD_*
     * @param ifindex goes into NL80211_ATTR_IFINDEX unless 0
     * @param callback called for every answer
     * @param arg passed to callback
     * @return true if it was sent and answered
     */
    bool dump(int command, unsigned ifindex, int (*callback)(struct nl_msg*, void*), void* arg);

    /**
     * Reads the byte counts in statistics and works out the traffic since the last time.
     * @param counters the reading state to change
     * @param name the interface's name (empty: does nothing)
     * @param now the time now (s)
     */
    static void updateCounters(Counters& counters, const std::string& name, double now);

    /**
     * Reads a number file in statistics again from the start.
     * @param fd the open file
     * @param value where it goes
     * @return true if it was read
     */
    static bool readCounter(int fd, unsigned long long& value);

    /**
     * Closes the statistics files and starts the traffic figures over.
     * @param counters the reading state to change
     */
    static void closeCounters(Counters& counters);
};
