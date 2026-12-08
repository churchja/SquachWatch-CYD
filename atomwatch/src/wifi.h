// ATOMWATCH - Wi-Fi from ordinary scans on the built-in radio.
// The CardputerZero's radio has no monitor mode, so this asks the kernel for a
// normal scan (through the `iw` tool) and reads the access points it reports:
// address, name, channel, signal, and any vendor elements. That is enough for
// the name and address signatures and for Remote ID carried in Wi-Fi beacons.
// It cannot see deauth floods or client devices; those need raw capture.
// New code for this fork (GPL-3.0-or-later). Needs root.
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "model.h"

// Where the `iw` tool is, or "" if it is not installed.
std::string iwPath();
// Let child processes started from the calling thread keep this program's network permission.
void passNetAdminToChildren();

// Turn the text printed by `iw dev IFACE scan -u` into observations.
void parseIwScan(const std::string& text, uint32_t nowMs, std::vector<Observation>& out);

class WifiScanner {
public:
    // iface: "" to use the first wireless interface. Starts a background thread.
    bool open(const std::string& iface, int periodSeconds, std::string& err);
    void drain(uint32_t nowMs, std::vector<Observation>& out);   // results of scans finished since the last call
    bool powerSaveOff() const { return powerSaveOff_; }   // true once Wi-Fi power saving has been switched off
    void setPeriod(int seconds) { period_ = seconds; }      // 0 pauses scanning
    void close();
    std::string iface() const { return iface_; }
    unsigned scans() const { return scans_; }
    unsigned failures() const { return failures_; }
    ~WifiScanner() { close(); }
private:
    void loop();
    std::string iface_;
    std::thread thread_;
    std::mutex lock_;
    std::vector<Observation> ready_;
    std::atomic<bool> stop_{false};
    std::atomic<unsigned> scans_{0}, failures_{0};
    std::atomic<int> period_{15};
    std::atomic<bool> powerSaveOff_{false};
};
