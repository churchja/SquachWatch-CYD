// ATOMWATCH - replay files: recorded observations, one per line.
//   BLE  <t_ms> <mac> <rssi> <hex advertisement bytes>
//   WIFI <t_ms> <bssid> <rssi> <channel> <ssid, may contain spaces>
// Lines starting with # are comments. New code for this fork (GPL-3.0-or-later).
#pragma once
#include <string>
#include <vector>
#include "model.h"

// Returns false and sets err (with a line number) on a malformed line.
bool loadReplay(const std::string& path, std::vector<Observation>& out, std::string& err);
