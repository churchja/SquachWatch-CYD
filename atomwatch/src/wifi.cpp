#include "wifi.h"
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <linux/capability.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sstream>
#include <unistd.h>

static bool isHex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

void parseIwScan(const std::string& text, uint32_t nowMs, std::vector<Observation>& out) {
    std::istringstream in(text);
    std::string line;
    Observation cur; bool have = false;
    auto flush = [&] { if (have) out.push_back(cur); have = false; };
    while (std::getline(in, line)) {
        if (line.compare(0, 4, "BSS ") == 0) {            // an unindented "BSS" line always starts a new record
            flush();
            cur = Observation(); cur.radio = Radio::WIFI; cur.tMs = nowMs;
            unsigned m[6];
            if (line.size() < 21 || line[6] != ':' ||
                std::sscanf(line.c_str() + 4, "%2x:%2x:%2x:%2x:%2x:%2x", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5]) != 6) continue;
            for (int i = 0; i < 6; i++) cur.mac[i] = (uint8_t)m[i];
            have = true;
            continue;
        }
        if (!have) continue;
        const size_t s = line.find_first_not_of(" \t");
        if (s == std::string::npos) continue;
        const char* p = line.c_str() + s;
        if (std::strncmp(p, "signal: ", 8) == 0) {
            double v = std::atof(p + 8); if (v < -127) v = -127; if (v > 0) v = 0;
            cur.rssi = (int8_t)v;
        } else if (std::strncmp(p, "capability: ", 12) == 0) {
            cur.security = std::strstr(p, "Privacy") ? 2 : 1;                      // the Privacy bit: encrypted or open
        } else if (std::strncmp(p, "SSID: ", 6) == 0) {
            cur.ssid = p + 6;
            if (cur.ssid.find("\\x00") != std::string::npos) cur.ssid.clear();     // a hidden network
        } else if (std::strncmp(p, "freq: ", 6) == 0) {
            const int f = (int)std::atof(p + 6);
            if (f == 2484) cur.channel = 14;
            else if (f >= 2412 && f <= 2472) cur.channel = (uint8_t)((f - 2407) / 5);
            else if (f >= 5000 && f < 6000) cur.channel = (uint8_t)((f - 5000) / 5);
        } else if (std::strncmp(p, "Vendor specific: OUI ", 21) == 0) {
            // "Vendor specific: OUI fa:0b:bc, data: 0d 00 f2 19 ..."  ->  one vendor element (id 221)
            unsigned o[3];
            if (std::sscanf(p + 21, "%2x:%2x:%2x", &o[0], &o[1], &o[2]) != 3) continue;
            std::vector<uint8_t> body = {(uint8_t)o[0], (uint8_t)o[1], (uint8_t)o[2]};
            const char* d = std::strstr(p, "data:");
            if (d) for (d += 5; *d; ) {
                while (*d == ' ') d++;
                if (!isHex(d[0]) || !isHex(d[1])) break;
                body.push_back((uint8_t)std::strtol(std::string(d, 2).c_str(), nullptr, 16));
                d += 2;
            }
            if (body.size() <= 255 && cur.payload.size() + body.size() + 2 <= 2048) {
                cur.payload.push_back(221); cur.payload.push_back((uint8_t)body.size());
                cur.payload.insert(cur.payload.end(), body.begin(), body.end());
            }
        }
    }
    flush();
}

// When ATOMWATCH runs from the launcher it is an ordinary user holding only the
// network capabilities granted by `setcap`. Those do not pass to a child process
// unless they are made "ambient", so do that before running `iw`.
static void passNetAdminToChildren() {
    __user_cap_header_struct h = {_LINUX_CAPABILITY_VERSION_3, 0};
    __user_cap_data_struct d[2];
    if (syscall(SYS_capget, &h, d) != 0) return;
    d[0].inheritable |= 1u << CAP_NET_ADMIN;
    if (syscall(SYS_capset, &h, d) != 0) return;
    prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_RAISE, CAP_NET_ADMIN, 0, 0);
}

static std::string iwPath() {
    for (const char* p : {"/usr/sbin/iw", "/sbin/iw", "/usr/bin/iw"}) if (access(p, X_OK) == 0) return p;
    return "";
}

static std::string firstWireless() {
    DIR* d = opendir("/sys/class/net");
    if (!d) return "";
    std::string found;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        const std::string w = std::string("/sys/class/net/") + e->d_name + "/wireless";
        if (access(w.c_str(), F_OK) == 0) { found = e->d_name; break; }
    }
    closedir(d);
    return found;
}

bool WifiScanner::open(const std::string& iface, int periodSeconds, std::string& err) {
    iface_ = iface.empty() ? firstWireless() : iface;
    if (iface_.empty()) { err = "no wireless interface found"; return false; }
    for (char c : iface_) if (!(std::isalnum((unsigned char)c) || c == '-' || c == '_')) { err = "bad interface name"; return false; }
    if (iwPath().empty()) { err = "the 'iw' tool is not installed (sudo apt install iw)"; return false; }
    passNetAdminToChildren();
    stop_ = false; period_ = periodSeconds;
    thread_ = std::thread(&WifiScanner::loop, this);
    return true;
}

void WifiScanner::loop() {
    const std::string cmd = iwPath() + " dev " + iface_ + " scan -u 2>/dev/null";
    // Wi-Fi power saving lets the radio doze between beacons, which makes the device slow or deaf to the
    // network (an SSH session, for one). Switch it off for as long as the system leaves it off.
    powerSaveOff_ = std::system((iwPath() + " dev " + iface_ + " set power_save off 2>/dev/null").c_str()) == 0;
    while (!stop_) {
        if (period_ <= 0) { std::this_thread::sleep_for(std::chrono::milliseconds(200)); continue; }   // paused
        std::string text;
        if (FILE* f = popen(cmd.c_str(), "r")) {
            char buf[4096]; size_t n;
            while ((n = fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
            const int rc = pclose(f);
            if (rc == 0 && !text.empty()) {
                std::vector<Observation> got;
                parseIwScan(text, 0, got);
                std::lock_guard<std::mutex> g(lock_);
                ready_.insert(ready_.end(), got.begin(), got.end());
                scans_++;
            } else failures_++;                      // usually "busy": the system was scanning too
        } else failures_++;
        for (int i = 0; i < period_ * 10 && !stop_; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

void WifiScanner::drain(uint32_t nowMs, std::vector<Observation>& out) {
    std::lock_guard<std::mutex> g(lock_);
    for (Observation& o : ready_) { o.tMs = nowMs; out.push_back(o); }
    ready_.clear();
}

void WifiScanner::close() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}
