// ATOMWATCH - raw Wi-Fi capture through a USB adapter in monitor mode.
//
// The built-in radio can only report the access points a normal scan finds. An adapter in
// monitor mode hands over every frame on the channel it is tuned to, which adds what a scan
// cannot give: deauthentication floods, a Pwnagotchi's own beacon, how exactly each network
// is encrypted (for evil twins that copy a name), and Remote ID in beacons as they are sent.
//
// It only ever listens. The adapter is never asked to transmit.
//
// New code for this fork (GPL-3.0-or-later). The Pwnagotchi check and the Remote ID decoder it
// calls are upstream's, unchanged.
#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "model.h"

namespace RawWifi {

// One 802.11 management frame, as far as this app reads it.
struct Frame {
    bool    ok = false;
    uint8_t subtype = 0;                 // 8 beacon, 5 probe response, 12 deauthentication, 10 disassociation
    uint8_t to[6] = {0}, from[6] = {0}, bssid[6] = {0};
    int8_t  rssi = 0; bool haveRssi = false;
    uint16_t freq = 0;                   // MHz, from the capture header
    const uint8_t* dot11 = nullptr; size_t dot11Len = 0;      // the frame from its 802.11 header on
    const uint8_t* body = nullptr;  size_t bodyLen = 0;       // what follows that 24-byte header
};
// Read a captured packet: a radiotap header, then the 802.11 frame. `f.ok` is false for anything
// that is not a whole, undamaged management frame.
void parseCaptured(const uint8_t* pkt, size_t len, Frame& f);

// What a beacon or probe response says about its network.
struct Network {
    std::string ssid;                    // "" when hidden
    uint8_t security = 0;                // 1 open, 2 WEP, 3 WPA, 4 WPA2, 5 WPA3, 6 enterprise
    uint8_t channel = 0;
    const uint8_t* ies = nullptr; size_t iesLen = 0;          // the tagged parameters
};
bool parseBeacon(const Frame& f, Network& n);
const char* securityName(uint8_t s);
uint8_t channelOf(uint16_t freqMhz);

// Spots a deauthentication flood by rate, with upstream's thresholds: inside three seconds,
// 12 deauthentication or disassociation frames from one transmitter, or 6 of them to the
// broadcast address, or 24 broadcast ones from any mix of senders (a tool spoofing many
// networks at once). One report per transmitter per minute.
class DeauthWatch {
public:
    // Feed one frame. True when it tips a transmitter over a threshold; `why` then says which.
    bool feed(uint32_t tMs, const uint8_t from[6], bool toBroadcast, std::string& why);
private:
    struct Seen { std::vector<uint32_t> all, broadcast; uint32_t reportedAt = 0; bool reported = false; };
    std::map<uint64_t, Seen> by_;
    std::vector<uint32_t> anyBroadcast_; uint32_t anyReportedAt_ = 0; bool anyReported_ = false;
};

// Turn one captured packet into observations for the contact store (usually none or one).
// `lastSent` remembers when each network was last reported, so a beacon heard ten times a second
// is passed on once every two seconds.
void observe(const uint8_t* pkt, size_t len, uint32_t nowMs, DeauthWatch& watch,
             std::map<uint64_t, uint32_t>& lastSent, std::vector<Observation>& out);

// The first wireless interface whose radio offers monitor mode, or "". Needs the `iw` tool.
std::string findMonitorInterface();
// Every wireless interface, in the order the system lists them.
std::vector<std::string> wirelessInterfaces();

// Captures in a thread of its own, hopping channels. If the adapter drops off the bus it is
// looked for again every few seconds.
class Capture {
public:
    bool open(const std::string& iface, std::string& err);      // "" to find one
    void drain(uint32_t nowMs, std::vector<Observation>& out);
    bool running() const { return up_; }
    std::string iface() const { return iface_; }
    unsigned frames() const { return frames_; }                 // management frames read so far
    unsigned channel() const { return channel_; }
    void close();
    ~Capture() { close(); }
private:
    bool bringUp(std::string& err);
    void loop();
    std::string iface_; bool fixedIface_ = false;
    int fd_ = -1;
    std::thread thread_; std::mutex lock_;
    std::vector<std::vector<uint8_t>> packets_;
    DeauthWatch watch_; std::map<uint64_t, uint32_t> lastSent_;
    std::atomic<bool> stop_{false}, up_{false};
    std::atomic<unsigned> frames_{0}, channel_{0};
};

}  // namespace RawWifi
