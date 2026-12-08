#include "rawwifi.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <arpa/inet.h>
#include <cctype>
#include <net/if.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include "remote_id.h"
#include "signatures.h"
#include "wifi.h"

namespace RawWifi {

static uint64_t key(const uint8_t m[6]) { uint64_t k = 0; for (int i = 0; i < 6; i++) k = k << 8 | m[i]; return k; }
static uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

uint8_t channelOf(uint16_t f) {
    if (f == 2484) return 14;
    if (f >= 2412 && f <= 2472) return (uint8_t)((f - 2407) / 5);
    if (f >= 5000 && f < 5900) return (uint8_t)((f - 5000) / 5);
    return 0;
}
const char* securityName(uint8_t s) {
    switch (s) { case 1: return "OPEN"; case 2: return "WEP"; case 3: return "WPA"; case 4: return "WPA2"; case 5: return "WPA3"; case 6: return "ENTERPRISE"; default: return "?"; }
}

// The capture header (radiotap) is a list of optional fields, each present or not by a bit, each
// aligned to its own size. Only three are wanted: flags, the channel's frequency, the signal.
void parseCaptured(const uint8_t* p, size_t len, Frame& f) {
    f = Frame();
    if (len < 8 || p[0] != 0) return;
    const size_t hdr = le16(p + 2);
    if (hdr < 8 || hdr > len) return;
    size_t at = 4; uint32_t present = le32(p + at); at += 4;
    for (uint32_t more = present; more & 0x80000000u; ) {          // further "present" words: skip them
        if (at + 4 > hdr) return;
        more = le32(p + at); at += 4;
    }
    static const struct { uint8_t size, align; } FIELD[] = {{8, 8}, {1, 1}, {1, 1}, {4, 2}, {2, 2}, {1, 1}};   // bits 0..5
    uint8_t flags = 0;
    for (int bit = 0; bit < 6; bit++) {
        if (!(present & (1u << bit))) continue;
        at = (at + FIELD[bit].align - 1) / FIELD[bit].align * FIELD[bit].align;
        if (at + FIELD[bit].size > hdr) return;
        if (bit == 1) flags = p[at];
        else if (bit == 3) f.freq = le16(p + at);
        else if (bit == 5) { f.rssi = (int8_t)p[at]; f.haveRssi = true; }
        at += FIELD[bit].size;
    }
    if (flags & 0x40) return;                                       // failed its checksum: not to be trusted
    size_t n = len - hdr;
    if (flags & 0x10) { if (n < 4) return; n -= 4; }                // a trailing checksum: not part of the frame
    const uint8_t* d = p + hdr;
    if (n < 24) return;
    if (((d[0] >> 2) & 3) != 0 || (d[0] & 3) != 0) return;          // management frames, protocol version 0
    f.subtype = d[0] >> 4;
    std::memcpy(f.to, d + 4, 6); std::memcpy(f.from, d + 10, 6); std::memcpy(f.bssid, d + 16, 6);
    f.dot11 = d; f.dot11Len = n; f.body = d + 24; f.bodyLen = n - 24;
    f.ok = true;
}

bool parseBeacon(const Frame& f, Network& n) {
    n = Network();
    if (!f.ok || (f.subtype != 8 && f.subtype != 5) || f.bodyLen < 12) return false;
    const bool privacy = le16(f.body + 10) & 0x0010;
    n.ies = f.body + 12; n.iesLen = f.bodyLen - 12;
    bool rsn = false, wpa = false, psk = false, sae = false, eap = false;
    for (size_t i = 0; i + 2 <= n.iesLen; ) {
        const uint8_t id = n.ies[i]; const size_t l = n.ies[i + 1];
        if (i + 2 + l > n.iesLen) break;
        const uint8_t* d = n.ies + i + 2;
        if (id == 0) {                                              // the network's name; all zeros or empty means hidden
            bool blank = true; for (size_t k = 0; k < l; k++) blank &= d[k] == 0;
            if (!blank) for (size_t k = 0; k < l && k < 32; k++) n.ssid += (d[k] >= 32 && d[k] < 127) ? (char)d[k] : '?';
        } else if (id == 3 && l >= 1) n.channel = d[0];
        else if (id == 48 && l >= 8) {                              // RSN: which key agreements the network accepts
            rsn = true;
            size_t at = 6; const size_t pair = le16(d + at); at += 2 + 4 * pair;
            if (at + 2 <= l) {
                const size_t akms = le16(d + at); at += 2;
                for (size_t k = 0; k < akms && at + 4 <= l; k++, at += 4) {
                    if (d[at] != 0x00 || d[at + 1] != 0x0F || d[at + 2] != 0xAC) continue;
                    const uint8_t t = d[at + 3];
                    if (t == 2 || t == 6) psk = true; else if (t == 8 || t == 24) sae = true; else if (t == 1 || t == 5) eap = true;
                }
            }
        } else if (id == 221 && l >= 4 && d[0] == 0x00 && d[1] == 0x50 && d[2] == 0xF2 && d[3] == 0x01) wpa = true;
        i += 2 + l;
    }
    n.security = !privacy ? 1 : eap ? 6 : (rsn && sae && !psk) ? 5 : rsn ? 4 : wpa ? 3 : 2;
    if (!n.channel) n.channel = channelOf(f.freq);
    return true;
}

bool DeauthWatch::feed(uint32_t t, const uint8_t from[6], bool toBroadcast, std::string& why) {
    const uint32_t WINDOW = 3000, AGAIN = 60000;
    auto trim = [&](std::vector<uint32_t>& v) { size_t k = 0; for (uint32_t x : v) if (t - x <= WINDOW) v[k++] = x; v.resize(k); };
    if (by_.size() > 500) by_.clear();                              // a spoofing tool can invent senders without end
    Seen& s = by_[key(from)];
    trim(s.all); s.all.push_back(t);
    if (toBroadcast) { trim(s.broadcast); s.broadcast.push_back(t); trim(anyBroadcast_); anyBroadcast_.push_back(t); }
    const bool quiet = s.reported && t - s.reportedAt < AGAIN;
    if (!quiet && s.all.size() >= 12) { why = "DEAUTH FLOOD"; s.reported = true; s.reportedAt = t; return true; }
    if (!quiet && s.broadcast.size() >= 6) { why = "DEAUTH FLOOD TO ALL"; s.reported = true; s.reportedAt = t; return true; }
    if (anyBroadcast_.size() >= 24 && !(anyReported_ && t - anyReportedAt_ < AGAIN)) {
        why = "DEAUTH FLOOD, MANY SENDERS"; anyReported_ = true; anyReportedAt_ = t; s.reported = true; s.reportedAt = t; return true;
    }
    return false;
}

void observe(const uint8_t* pkt, size_t len, uint32_t now, DeauthWatch& watch,
             std::map<uint64_t, uint32_t>& lastSent, std::vector<Observation>& out) {
    Frame f; parseCaptured(pkt, len, f);
    if (!f.ok) return;
    if (f.subtype == 12 || f.subtype == 10) {
        static const uint8_t ALL[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
        std::string why;
        if (!watch.feed(now, f.from, std::memcmp(f.to, ALL, 6) == 0, why)) return;
        Observation o; o.radio = Radio::WIFI; o.tMs = now; std::memcpy(o.mac, f.from, 6);
        o.rssi = f.haveRssi ? f.rssi : 0; o.channel = channelOf(f.freq);
        o.hint = DetectionType::DEAUTH; o.hintLabel = why;
        out.push_back(o);
        return;
    }
    Network n;
    if (!parseBeacon(f, n)) return;
    char pwn[40];
    const bool isPwn = f.subtype == 8 && pwnagotchiName(f.dot11, (uint32_t)f.dot11Len, pwn, sizeof pwn);
    RemoteId::Info probe;
    const bool drone = RemoteId::mergeBeacon(n.ies, (uint16_t)(n.iesLen > 0xFFFF ? 0xFFFF : n.iesLen), probe, now);
    // An ordinary network is passed on every two seconds; a drone's every message, since each carries new position.
    uint32_t& last = lastSent[key(f.bssid)];
    if (!drone && !isPwn && last && now - last < 2000) return;
    last = now ? now : 1;
    if (lastSent.size() > 4000) lastSent.clear();
    Observation o; o.radio = Radio::WIFI; o.tMs = now; std::memcpy(o.mac, f.bssid, 6);
    o.rssi = f.haveRssi ? f.rssi : 0; o.channel = n.channel; o.ssid = n.ssid; o.security = n.security;
    // Keep the vendor elements: that is where Remote ID rides, and what the classifier looks through.
    for (size_t i = 0; i + 2 <= n.iesLen; ) {
        const size_t l = n.ies[i + 1];
        if (i + 2 + l > n.iesLen) break;
        if (n.ies[i] == 221 && o.payload.size() + 2 + l <= 2048) o.payload.insert(o.payload.end(), n.ies + i, n.ies + i + 2 + l);
        i += 2 + l;
    }
    if (isPwn) { o.hint = DetectionType::HACKER; o.hintLabel = std::string("PWNAGOTCHI ") + pwn; }
    out.push_back(o);
}

// ---- finding and driving the adapter ---------------------------------------
std::vector<std::string> wirelessInterfaces() {
    std::vector<std::string> out;
    if (DIR* d = opendir("/sys/class/net")) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            if (access((std::string("/sys/class/net/") + e->d_name + "/phy80211").c_str(), F_OK) == 0) out.push_back(e->d_name);
        }
        closedir(d);
    }
    return out;
}

static bool safeName(const std::string& s) {
    if (s.empty() || s.size() > 15) return false;
    for (char c : s) if (!(std::isalnum((unsigned char)c) || c == '-' || c == '_')) return false;
    return true;
}
// Run `iw` with these arguments and collect what it prints. -1 if it could not be run.
static int iw(const std::vector<std::string>& args, std::string* out = nullptr) {
    const std::string tool = iwPath();
    if (tool.empty()) return -1;
    int fds[2];
    if (pipe(fds) != 0) return -1;
    const pid_t pid = fork();
    if (pid < 0) { ::close(fds[0]); ::close(fds[1]); return -1; }
    if (pid == 0) {
        dup2(fds[1], 1); dup2(fds[1], 2); ::close(fds[0]); ::close(fds[1]);
        std::vector<char*> argv; argv.push_back((char*)"iw");
        for (const std::string& a : args) argv.push_back((char*)a.c_str());
        argv.push_back(nullptr);
        execv(tool.c_str(), argv.data());
        _exit(127);
    }
    ::close(fds[1]);
    char buf[2048]; ssize_t n;
    while ((n = read(fds[0], buf, sizeof buf)) > 0) if (out && out->size() < 65536) out->append(buf, (size_t)n);
    ::close(fds[0]);
    int st = 0; waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

std::string findMonitorInterface() {
    for (const std::string& name : wirelessInterfaces()) {
        if (!safeName(name)) continue;
        char phy[32] = {0};
        if (FILE* f = std::fopen(("/sys/class/net/" + name + "/phy80211/name").c_str(), "r")) {
            if (!std::fgets(phy, sizeof phy, f)) phy[0] = 0;
            std::fclose(f);
        }
        std::string p = phy; while (!p.empty() && (p.back() == '\n' || p.back() == ' ')) p.pop_back();
        if (!safeName(p)) continue;
        std::string info;
        if (iw({"phy", p, "info"}, &info) != 0) continue;
        const size_t modes = info.find("Supported interface modes:");
        if (modes == std::string::npos) continue;
        const size_t end = info.find("Band ", modes);
        if (info.substr(modes, end == std::string::npos ? std::string::npos : end - modes).find("* monitor") != std::string::npos) return name;
    }
    return "";
}

static bool setLink(const std::string& name, bool up) {
    const int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s < 0) return false;
    ifreq r{}; std::strncpy(r.ifr_name, name.c_str(), IFNAMSIZ - 1);
    bool ok = ioctl(s, SIOCGIFFLAGS, &r) == 0;
    if (ok) { if (up) r.ifr_flags |= IFF_UP; else r.ifr_flags &= ~IFF_UP; ok = ioctl(s, SIOCSIFFLAGS, &r) == 0; }
    ::close(s);
    return ok;
}

bool Capture::bringUp(std::string& err) {
    if (!fixedIface_) iface_ = findMonitorInterface();
    if (iface_.empty()) { err = "no adapter with monitor mode is plugged in"; return false; }
    if (!safeName(iface_)) { err = "bad interface name"; return false; }
    // Down, into monitor mode, up again. The order matters: the mode cannot be changed while it is up.
    setLink(iface_, false);
    std::string said;
    if (iw({"dev", iface_, "set", "type", "monitor"}, &said) != 0) { err = "could not switch " + iface_ + " to monitor mode: " + said; return false; }
    if (!setLink(iface_, true)) { err = "could not bring " + iface_ + " up: " + std::strerror(errno); return false; }
    fd_ = socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, htons(ETH_P_ALL));
    if (fd_ < 0) { err = std::string("capture socket: ") + std::strerror(errno); return false; }
    sockaddr_ll to{}; to.sll_family = AF_PACKET; to.sll_protocol = htons(ETH_P_ALL); to.sll_ifindex = (int)if_nametoindex(iface_.c_str());
    if (!to.sll_ifindex || bind(fd_, (sockaddr*)&to, sizeof to) != 0) { err = std::string("capture socket: ") + std::strerror(errno); ::close(fd_); fd_ = -1; return false; }
    up_ = true;
    return true;
}

bool Capture::open(const std::string& iface, std::string& err) {
    if (iwPath().empty()) { err = "the 'iw' tool is not installed"; return false; }
    passNetAdminToChildren();
    iface_ = iface; fixedIface_ = !iface.empty();
    if (!bringUp(err)) return false;
    stop_ = false;
    thread_ = std::thread(&Capture::loop, this);
    return true;
}

// The channels worth the most time first: 1, 6 and 11 carry most 2.4 GHz traffic, so they come
// round twice as often. Then the rest of 2.4 GHz and the 5 GHz channels that need no radar check.
static const int HOP[] = {1, 6, 11, 2, 1, 6, 11, 3, 1, 6, 11, 4, 1, 6, 11, 5, 1, 6, 11, 7, 1, 6, 11, 8, 1, 6, 11, 9, 1, 6, 11, 10,
                          36, 40, 44, 48, 1, 6, 11, 149, 153, 157, 161};

void Capture::loop() {
    passNetAdminToChildren();                           // per thread: the `iw` it runs needs it too
    std::vector<int> hop(HOP, HOP + sizeof HOP / sizeof HOP[0]);
    size_t at = 0; int idle = 0;
    std::vector<uint8_t> buf(4096);
    while (!stop_) {
        if (!up_) {                                     // the adapter went away: look for it again every few seconds
            for (int i = 0; i < 50 && !stop_; i++) usleep(100000);
            std::string err;
            if (!stop_) bringUp(err);
            continue;
        }
        // Tune, then listen there for a quarter of a second.
        if (!hop.empty()) {
            const int ch = hop[at % hop.size()];
            if (iw({"dev", iface_, "set", "channel", std::to_string(ch)}) == 0) { channel_ = (unsigned)ch; at++; }
            else if (hop.size() > 3) hop.erase(hop.begin() + (long)(at % hop.size()));     // this adapter or country does not allow it
            else at++;
        }
        for (int slice = 0; slice < 5 && !stop_ && up_; slice++) {
            pollfd p{fd_, POLLIN, 0};
            const int r = ::poll(&p, 1, 50);
            if (r < 0 && errno != EINTR) { up_ = false; break; }
            if (r <= 0) { idle++; continue; }
            if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) { up_ = false; break; }
            for (int burst = 0; burst < 200; burst++) {
                const ssize_t n = recv(fd_, buf.data(), buf.size(), MSG_DONTWAIT);
                if (n < 0) { if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) up_ = false; break; }
                if (n < 32) continue;
                const size_t hdr = le16(buf.data() + 2);
                if (hdr + 1 > (size_t)n || ((buf[hdr] >> 2) & 3) != 0) continue;           // management frames only
                frames_++;
                std::lock_guard<std::mutex> g(lock_);
                if (packets_.size() < 2000) packets_.emplace_back(buf.begin(), buf.begin() + n);
            }
        }
        if (!up_ && fd_ >= 0) { ::close(fd_); fd_ = -1; }
    }
}

void Capture::drain(uint32_t now, std::vector<Observation>& out) {
    std::vector<std::vector<uint8_t>> got;
    { std::lock_guard<std::mutex> g(lock_); got.swap(packets_); }
    for (const auto& p : got) observe(p.data(), p.size(), now, watch_, lastSent_, out);
}

void Capture::close() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
    up_ = false;
}

}  // namespace RawWifi
