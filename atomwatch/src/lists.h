// ATOMWATCH - what is kept between runs: the ignore and watch lists, and a log
// of flagged contacts. Plain text files under the user's home directory.
// New code for this fork (GPL-3.0-or-later).
#pragma once
#include <ctime>
#include <string>
#include "model.h"

// ~/.config/atomwatch (or $XDG_CONFIG_HOME/atomwatch), created if missing. "" if it cannot be made.
std::string dataDir();

// One line per mark:  IGNORE BLE AA:BB:CC:DD:EE:FF note...
bool loadMarks(ContactStore& store, const std::string& path);
bool saveMarks(const ContactStore& store, const std::string& path);

// MY ALERTS patterns, one per line.
bool loadPatterns(ContactStore& store, const std::string& path);
bool savePatterns(const ContactStore& store, const std::string& path);

// The owner's names for beacon UUIDs, one per line: 32 hex characters, a space, the name.
bool loadBeaconLabels(ContactStore& store, const std::string& path);
bool saveBeaconLabels(const ContactStore& store, const std::string& path);

// Appends one CSV line: time, radio, address, type, match, signal. Starts a new
// file (keeping one old one) when it passes about 1 MB.
bool appendLog(const std::string& path, const Contact& c, time_t when, const char* event);

// What the owner can change on the settings screen.
struct Settings {
    bool alerts = true;          // false: nothing takes over the screen; contacts still go to the log
    int  alertSeconds = 6;       // how long an alert card stays; 0 = until a key is pressed
    bool trackerAlerts = true;   // false: tracker tags are logged but do not alert
    int  screenMode = 0;         // 0: green instruments with amber menus and alerts; 1: all green; 2: all amber
    bool sound = true;           // clicks, the alert rattle and the hunt ticks
    int  alertFilter = 0;        // lowest confidence allowed to take over the screen: 0 all, 1 likely and sure, 2 sure only
    // Types switched off, one bit per DetectionType. Only smart speakers (20) start off.
    uint32_t typesOff = 1u << 20;
    int  wifiSeconds = 15;       // time between Wi-Fi scans; 0 = Wi-Fi scanning off
};
bool loadSettings(Settings& s, const std::string& path);
bool saveSettings(const Settings& s, const std::string& path);
