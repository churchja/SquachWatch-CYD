#include "replay.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

static bool parseMac(const std::string& s, uint8_t* mac) {
    unsigned v[6];
    if (s.size() != 17 || std::sscanf(s.c_str(), "%2x:%2x:%2x:%2x:%2x:%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6)
        return false;
    for (int i = 0; i < 6; i++) mac[i] = (uint8_t)v[i];
    return true;
}
static bool parseHex(const std::string& s, std::vector<uint8_t>& out) {
    if (s.size() % 2) return false;
    for (size_t i = 0; i < s.size(); i += 2) {
        char* end = nullptr;
        const std::string b = s.substr(i, 2);
        const long v = std::strtol(b.c_str(), &end, 16);
        if (*end) return false;
        out.push_back((uint8_t)v);
    }
    return true;
}

bool loadReplay(const std::string& path, std::vector<Observation>& out, std::string& err) {
    std::ifstream in(path);
    if (!in) { err = "cannot open " + path; return false; }
    std::string line;
    int no = 0;
    while (std::getline(in, line)) {
        no++;
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ss(line);
        std::string kind, mac;
        long t = 0; int rssi = 0;
        Observation o;
        if (!(ss >> kind >> t >> mac >> rssi) || !parseMac(mac, o.mac)) {
            err = "line " + std::to_string(no) + ": bad header"; return false;
        }
        o.tMs = (uint32_t)t; o.rssi = (int8_t)rssi;
        if (kind == "BLE") {
            std::string hex; ss >> hex;
            if (!parseHex(hex, o.payload)) { err = "line " + std::to_string(no) + ": bad hex"; return false; }
            o.radio = Radio::BLE;
        } else if (kind == "WIFI") {
            int ch = 0;
            if (!(ss >> ch)) { err = "line " + std::to_string(no) + ": bad channel"; return false; }
            o.channel = (uint8_t)ch; o.radio = Radio::WIFI;
            std::getline(ss, o.ssid);
            if (!o.ssid.empty() && o.ssid[0] == ' ') o.ssid.erase(0, 1);
        } else { err = "line " + std::to_string(no) + ": unknown kind " + kind; return false; }
        out.push_back(o);
    }
    return true;
}
