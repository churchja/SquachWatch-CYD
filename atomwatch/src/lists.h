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

// Appends one CSV line: time, radio, address, type, match, signal. Starts a new
// file (keeping one old one) when it passes about 1 MB.
bool appendLog(const std::string& path, const Contact& c, time_t when, const char* event);
