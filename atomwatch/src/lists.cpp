#include "lists.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <sys/stat.h>

std::string dataDir() {
    std::string base;
    if (const char* x = std::getenv("XDG_CONFIG_HOME")) base = x;
    else if (const char* h = std::getenv("HOME")) base = std::string(h) + "/.config";
    if (base.empty()) return "";
    mkdir(base.c_str(), 0755);
    const std::string dir = base + "/atomwatch";
    mkdir(dir.c_str(), 0700);
    struct stat st;
    return stat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode) ? dir : "";
}

bool loadMarks(ContactStore& store, const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::string kind, radio, mac, note;
        if (!(ss >> kind >> radio >> mac)) continue;
        std::getline(ss, note);
        if (!note.empty() && note[0] == ' ') note.erase(0, 1);
        unsigned v[6]; uint8_t m[6];
        if (mac.size() != 17 || std::sscanf(mac.c_str(), "%2x:%2x:%2x:%2x:%2x:%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) continue;
        for (int i = 0; i < 6; i++) m[i] = (uint8_t)v[i];
        const Radio r = radio == "WIFI" ? Radio::WIFI : Radio::BLE;
        if (kind == "IGNORE") store.setIgnored(r, m, true, note);
        else if (kind == "WATCH") store.setWatched(r, m, true, note);
    }
    return true;
}

bool saveMarks(const ContactStore& store, const std::string& path) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return false;
        auto put = [&](const char* kind, const std::vector<Mark>& v) {
            for (const Mark& m : v)
                out << kind << ' ' << (m.radio == Radio::BLE ? "BLE" : "WIFI") << ' ' << macStr(m.mac) << ' ' << m.note << '\n';
        };
        put("IGNORE", store.ignoredMarks());
        put("WATCH", store.watchedMarks());
        if (!out.flush()) return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;     // replace in one step, so a crash cannot leave half a file
}

bool loadPatterns(ContactStore& store, const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::vector<std::string> p; std::string line;
    while (std::getline(in, line)) { while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back(); if (!line.empty()) p.push_back(line.substr(0, 16)); }
    store.setPatterns(p);
    return true;
}
bool savePatterns(const ContactStore& store, const std::string& path) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return false;
        for (const std::string& p : store.patterns()) out << p << '\n';
        if (!out.flush()) return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

bool loadBeaconLabels(ContactStore& store, const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        if (line.size() < 34 || line[32] != ' ') continue;
        uint8_t uuid[16]; bool ok = true;
        for (int i = 0; i < 16 && ok; i++) {
            unsigned v; ok = std::sscanf(line.c_str() + 2 * i, "%2x", &v) == 1; uuid[i] = (uint8_t)v;
        }
        if (ok) store.setBeaconLabel(uuid, line.substr(33, 12));
    }
    return true;
}
bool saveBeaconLabels(const ContactStore& store, const std::string& path) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return false;
        for (const auto& l : store.beaconLabels()) {
            char hex[33]; for (int i = 0; i < 16; i++) std::snprintf(hex + 2 * i, 3, "%02X", l.uuid[i]);
            out << hex << ' ' << l.name << '\n';
        }
        if (!out.flush()) return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

bool appendLog(const std::string& path, const Contact& c, time_t when, const char* event) {
    struct stat st;
    if (stat(path.c_str(), &st) == 0 && st.st_size > 1000000) std::rename(path.c_str(), (path + ".1").c_str());
    const bool fresh = stat(path.c_str(), &st) != 0;
    std::ofstream out(path, std::ios::app);
    if (!out) return false;
    if (fresh) out << "time,event,radio,address,type,match,signal_dbm\n";
    char t[32]; tm lt; localtime_r(&when, &lt);
    std::strftime(t, sizeof t, "%Y-%m-%d %H:%M:%S", &lt);
    std::string label = c.label;
    if (!c.beaconName.empty()) label += " name=" + c.beaconName;
    if (c.beacon.have) label += " uuid=" + beaconUuid(c.beacon) + " major=" + std::to_string(c.beacon.major) + " minor=" + std::to_string(c.beacon.minor);
    for (char& ch : label) if (ch == ',' || ch == '\n' || ch == '\r') ch = ' ';
    out << t << ',' << event << ',' << (c.radio == Radio::BLE ? "BLE" : "WIFI") << ',' << macStr(c.mac) << ','
        << detectionTypeName(c.type) << ',' << label << ',' << (int)c.rssi << '\n';
    return (bool)out.flush();
}

bool loadSettings(Settings& s, const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq); const int v = std::atoi(line.c_str() + eq + 1);
        if (k == "alerts") s.alerts = v != 0;
        else if (k == "alert_seconds") s.alertSeconds = v == 0 || v == 6 || v == 15 ? v : 6;
        else if (k == "sound") s.sound = v != 0;
        else if (k == "screen_mode") s.screenMode = v >= 0 && v <= 2 ? v : 0;
        else if (k == "alert_filter") s.alertFilter = v >= 0 && v <= 2 ? v : 0;
        else if (k == "types_off") s.typesOff = (uint32_t)std::strtoul(line.c_str() + eq + 1, nullptr, 10);
        else if (k == "tracker_alerts") s.trackerAlerts = v != 0;
        else if (k == "wifi_seconds") s.wifiSeconds = v == 0 || v == 15 || v == 60 ? v : 15;
    }
    return true;
}

bool saveSettings(const Settings& s, const std::string& path) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return false;
        out << "alerts=" << (s.alerts ? 1 : 0) << "\nalert_seconds=" << s.alertSeconds
            << "\nsound=" << (s.sound ? 1 : 0) << "\nscreen_mode=" << s.screenMode << "\nalert_filter=" << s.alertFilter << "\ntypes_off=" << s.typesOff << "\ntracker_alerts=" << (s.trackerAlerts ? 1 : 0) << "\nwifi_seconds=" << s.wifiSeconds << "\n";
        if (!out.flush()) return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}
