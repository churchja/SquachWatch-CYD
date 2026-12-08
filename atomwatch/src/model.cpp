#include <cmath>
#include <cstdio>
// ATOMWATCH model. New code for this fork (GPL-3.0-or-later).
#include "model.h"
#include "signatures.h"   // upstream tables and lookups
#include <algorithm>
#include <cstdio>
#include <cstring>

std::string macStr(const uint8_t* m) {
    char b[18];
    std::snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    return b;
}

Severity severityOf(DetectionType t) {
    switch (t) {
        case DetectionType::UNKNOWN: return Severity::ORDINARY;
        case DetectionType::DEAUTH:
        case DetectionType::EVILTWIN:
        case DetectionType::HACKER:  return Severity::ATTACK;
        default:                     return Severity::FLAGGED;
    }
}

const char* shortKind(DetectionType t) {
    switch (t) {
        case DetectionType::AIRTAG:
        case DetectionType::SAMSUNG_TAG:
        case DetectionType::GOOGLE_TAG:
        case DetectionType::TILE:     return "TRACKER";
        case DetectionType::FLOCK:
        case DetectionType::ALPR:     return "PLATE CAM";
        case DetectionType::AXON:     return "BODY CAM";
        case DetectionType::META:     return "GLASSES";
        case DetectionType::SKIMMER:  return "SKIMMER";
        case DetectionType::RAVEN:    return "GUNSHOT";
        case DetectionType::DRONE:    return "DRONE";
        case DetectionType::CAMERA:
        case DetectionType::RING:     return "CAMERA";
        case DetectionType::DEAUTH:
        case DetectionType::EVILTWIN:
        case DetectionType::HACKER:   return "ATTACK";
        case DetectionType::MINE:     return "MY ALERT";
        case DetectionType::IBEACON:  return "BEACON";
        case DetectionType::LISTENER: return "SPEAKER";
        default:                      return "DEVICE";
    }
}

static Verdict hit(DetectionType t, Confidence c, const char* label) {
    Verdict v; v.type = t; v.conf = c; v.label = label ? label : ""; return v;
}

static Verdict classifyBle(const Observation& o) {
    const uint8_t* p = o.payload.data();
    const uint8_t  n = (uint8_t)std::min<size_t>(o.payload.size(), 255);

    if (n && RemoteId::present(p, n))
        return hit(DetectionType::DRONE, confidenceFor(DetectionType::DRONE), "REMOTE ID");
    if (n && isAirTagPayload(p, n))
        return hit(DetectionType::AIRTAG, confidenceFor(DetectionType::AIRTAG), "FIND MY");
    if (n && isFmdnPayload(p, n))
        return hit(DetectionType::GOOGLE_TAG, confidenceFor(DetectionType::GOOGLE_TAG), "FIND HUB");
    if (n && isAxonBwcPayload(p, n))
        return hit(DetectionType::AXON, confidenceFor(DetectionType::AXON), "AXON BWC");
    if (n) {
        const uint16_t sd = serviceDataUuid(p, n);
        if (sd) {
            const DetectionType t = lookupUuid(sd);
            if (t != DetectionType::UNKNOWN) return hit(t, confidenceFor(t), uuidName(sd));
        }
    }
    // Walk the advertisement's length-type-data structures.
    for (size_t i = 0; i + 1 < n;) {
        const uint8_t len = p[i];
        if (!len || i + 1 + len > n) break;
        const uint8_t type = p[i + 1];
        const uint8_t* d = p + i + 2;
        const size_t dn = len - 1;
        if ((type == 0x02 || type == 0x03) && dn >= 2) {            // 16-bit service UUIDs
            for (size_t j = 0; j + 1 < dn; j += 2) {
                const uint16_t u = (uint16_t)(d[j] | (d[j + 1] << 8));
                const DetectionType t = lookupUuid(u);
                if (t != DetectionType::UNKNOWN) return hit(t, confidenceFor(t), uuidName(u));
            }
        } else if (type == 0xFF && dn >= 2) {                        // manufacturer data
            const uint16_t id = (uint16_t)(d[0] | (d[1] << 8));
            // An iBeacon is an exact, fixed layout, so this is certain where the company ID alone is not.
            if (isIBeacon(d, (uint8_t)std::min<size_t>(dn, 255))) return hit(DetectionType::IBEACON, Confidence::HIGH_CONF, "IBEACON");
            const DetectionType t = lookupMfgId(id);
            // Apple's company ID alone is every iPhone, Mac and pair of AirPods. Upstream
            // only calls it a tracker when the Find My payload check passes as well, and
            // that check already ran above and said no. So an AIRTAG verdict from the
            // company ID by itself is not a detection.
            if (t != DetectionType::UNKNOWN && t != DetectionType::AIRTAG) return hit(t, confidenceFor(t), mfgIdName(id));
        } else if ((type == 0x08 || type == 0x09) && dn >= 1) {      // local name
            char name[32];
            const size_t k = std::min(dn, sizeof name - 1);
            std::memcpy(name, d, k); name[k] = '\0';
            DetectionType t = lookupBtName(name);
            if (t == DetectionType::UNKNOWN && (isBareSerialName(name) || isFlockFsName(name)))
                t = DetectionType::FLOCK;
            if (t != DetectionType::UNKNOWN) return hit(t, confidenceFor(t), name);
        }
        i += 1 + len;
    }
    Confidence c = Confidence::LOW_CONF;
    const DetectionType t = lookupOui(o.mac, &c);
    if (t != DetectionType::UNKNOWN) return hit(t, c, "MAC PREFIX");
    return Verdict();
}

static Verdict classifyWifi(const Observation& o) {
    // Remote ID carried in a beacon's vendor element (payload holds the elements a scan reported)
    if (!o.payload.empty()) {
        RemoteId::Info probe;
        if (RemoteId::mergeBeacon(o.payload.data(), (uint16_t)o.payload.size(), probe, o.tMs))
            return hit(DetectionType::DRONE, confidenceFor(DetectionType::DRONE), "REMOTE ID");
    }
    if (!o.ssid.empty()) {
        const DetectionType t = lookupSsid(o.ssid.c_str());
        if (t != DetectionType::UNKNOWN) {
            const char* v = ssidVendorName(o.ssid.c_str());
            return hit(t, confidenceFor(t), v ? v : "NETWORK NAME");
        }
        if (isP2pCamSsid(o.ssid.c_str()))
            return hit(DetectionType::CAMERA, confidenceFor(DetectionType::CAMERA), "P2P CAMERA");
    }
    Confidence c = Confidence::LOW_CONF;
    const DetectionType t = lookupOui(o.mac, &c);
    if (t != DetectionType::UNKNOWN) return hit(t, c, "MAC PREFIX");
    return Verdict();
}

Verdict classify(const Observation& o) {
    if (o.hint != DetectionType::UNKNOWN) return hit(o.hint, Confidence::HIGH_CONF, o.hintLabel.c_str());
    return o.radio == Radio::BLE ? classifyBle(o) : classifyWifi(o);
}

static void mergeRid(Contact& c, const Observation& o) {
    if (c.type != DetectionType::DRONE || o.payload.empty()) return;
    if (o.radio == Radio::BLE) RemoteId::merge(o.payload.data(), (uint8_t)std::min<size_t>(o.payload.size(), 255), c.rid, o.tMs);
    else RemoteId::mergeBeacon(o.payload.data(), (uint16_t)o.payload.size(), c.rid, o.tMs);
}

std::string beaconUuid(const Beacon& b) {
    char s[40];
    std::snprintf(s, sizeof s, "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                  b.uuid[0], b.uuid[1], b.uuid[2], b.uuid[3], b.uuid[4], b.uuid[5], b.uuid[6], b.uuid[7],
                  b.uuid[8], b.uuid[9], b.uuid[10], b.uuid[11], b.uuid[12], b.uuid[13], b.uuid[14], b.uuid[15]);
    return s;
}
double beaconMetres(const Beacon& b, int rssi) {
    if (!b.have || b.txPower >= 0 || b.txPower < -100) return -1;       // an unset or nonsense calibration value
    return std::pow(10.0, (b.txPower - rssi) / 20.0);
}
// Fill in the beacon's own numbers from its advertisement.
static void mergeBeacon(Contact& c, const Observation& o) {
    if (c.type != DetectionType::IBEACON || o.radio != Radio::BLE) return;
    const std::vector<uint8_t>& p = o.payload;
    for (size_t i = 0; i + 1 < p.size(); ) {
        const size_t len = p[i];
        if (len == 0 || i + 1 + len > p.size()) break;
        if (p[i + 1] == 0xFF && len - 1 >= 25 && isIBeacon(&p[i + 2], (uint8_t)(len - 1))) {
            const uint8_t* d = &p[i + 2];
            c.beacon.have = true; std::memcpy(c.beacon.uuid, d + 4, 16);
            c.beacon.major = (uint16_t)(d[20] << 8 | d[21]); c.beacon.minor = (uint16_t)(d[22] << 8 | d[23]);
            c.beacon.txPower = (int8_t)d[24];
            return;
        }
        i += 1 + len;
    }
}

static bool marked(const std::vector<Mark>& v, Radio r, const uint8_t* mac) {
    for (const Mark& m : v) if (m.radio == r && std::memcmp(m.mac, mac, 6) == 0) return true;
    return false;
}
static void setMark(std::vector<Mark>& v, Radio r, const uint8_t* mac, bool on, const std::string& note) {
    for (auto it = v.begin(); it != v.end(); ++it)
        if (it->radio == r && std::memcmp(it->mac, mac, 6) == 0) { if (!on) v.erase(it); return; }
    if (!on) return;
    Mark m; m.radio = r; std::memcpy(m.mac, mac, 6); m.note = note;
    v.push_back(m);
}

void ContactStore::setIgnored(Radio r, const uint8_t* mac, bool on, const std::string& note) {
    setMark(ignored_, r, mac, on, note);
    for (Contact& c : contacts_) if (c.radio == r && std::memcmp(c.mac, mac, 6) == 0) c.ignored = on;
}
void ContactStore::setWatched(Radio r, const uint8_t* mac, bool on, const std::string& note) {
    setMark(watched_, r, mac, on, note);
    for (Contact& c : contacts_) if (c.radio == r && std::memcmp(c.mac, mac, 6) == 0) c.watched = on;
}

void ContactStore::clearIgnored() { ignored_.clear(); for (Contact& c : contacts_) c.ignored = false; }
void ContactStore::clearWatched() { watched_.clear(); for (Contact& c : contacts_) c.watched = false; }

// The name a device gives itself, if it gives one.
static std::string nameIn(const Observation& o) {
    if (o.radio == Radio::WIFI) return o.ssid;
    const std::vector<uint8_t>& p = o.payload;
    for (size_t i = 0; i + 1 < p.size(); ) {
        const size_t len = p[i];
        if (len == 0 || i + 1 + len > p.size()) break;
        if (p[i + 1] == 0x08 || p[i + 1] == 0x09) {
            std::string n;
            for (size_t j = i + 2; j < i + 1 + len; j++) n += (p[j] >= 32 && p[j] < 127) ? (char)p[j] : '?';
            return n;
        }
        i += 1 + len;
    }
    return "";
}

const char* looksLikeName(uint8_t rank) {
    switch (rank) {
        case 5: return "IPHONE?"; case 4: return "ANDROID?"; case 3: return "AIRPODS?";
        case 2: return "SAMSUNG?"; case 1: return "APPLE"; default: return "";
    }
}
// What an unnamed Bluetooth device's advert suggests it is. The same rules upstream uses:
// who made the advert (the company ID) and what it is for (Apple's message types, Google's
// Nearby service). An "iPhone" may equally be an iPad, Mac or Watch in use.
static uint8_t guessKind(const std::vector<uint8_t>& p) {
    uint8_t k = 0;
    auto raise = [&](uint8_t v) { if (v > k) k = v; };
    for (size_t i = 0; i + 1 < p.size(); ) {
        const size_t len = p[i];
        if (len == 0 || i + 1 + len > p.size()) break;
        const uint8_t type = p[i + 1];
        const uint8_t* d = &p[i + 2];
        const size_t dn = len - 1;
        if (type == 0xFF && dn >= 2) {
            const uint16_t cid = (uint16_t)(d[0] | (d[1] << 8));
            if (cid == 0x004C) {
                raise(1);
                for (size_t j = 2; j + 1 < dn; ) {          // Apple's messages: type, length, data
                    const uint8_t t = d[j], l = d[j + 1];
                    if (t == 0x10 || t == 0x0C) raise(5);   // Nearby Info, Handoff
                    else if (t == 0x07) raise(3);           // proximity pairing
                    j += 2 + (size_t)l;
                }
            } else if (cid == 0x0075) raise(2);
        } else if ((type == 0x16 && dn >= 2) || type == 0x02 || type == 0x03) {
            for (size_t j = 0; j + 1 < dn; j += 2) {        // service data, or a list of 16-bit services
                if ((uint16_t)(d[j] | (d[j + 1] << 8)) == 0xFEF3) raise(4);   // Google Nearby / Quick Share
                if (type == 0x16) break;
            }
        }
        i += 1 + len;
    }
    return k;
}

const char* kindOf(const Contact& k) {
    return k.type != DetectionType::UNKNOWN ? shortKind(k.type) : k.radio == Radio::BLE ? "BLUETOOTH" : "WI-FI";
}
std::string titleOf(const Contact& k) {
    if (k.type == DetectionType::IBEACON && k.beacon.have) {           // deployment (start of its UUID), then site/unit
        char s[24]; std::snprintf(s, sizeof s, "%02X%02X %u/%u", k.beacon.uuid[0], k.beacon.uuid[1], k.beacon.major, k.beacon.minor);
        if (!k.beaconName.empty()) return k.beaconName.substr(0, 7) + " " + std::to_string(k.beacon.minor);   // named: the name, then the unit
        return s;
    }
    if (k.type != DetectionType::UNKNOWN && !k.label.empty()) return k.label;
    if (!k.name.empty()) return k.name;
    if (k.looksLike) {                                  // the guess, then the end of the address to tell rows apart
        char s[24]; std::snprintf(s, sizeof s, "%s %02X%02X", looksLikeName(k.looksLike), k.mac[4], k.mac[5]);
        return s;
    }
    return macStr(k.mac);
}

void ContactStore::setTypesOff(uint32_t mask) {
    typesOff_ = mask;
    for (Contact& c : contacts_)                       // what is already listed follows the switch at once
        if (c.type != DetectionType::UNKNOWN && (mask >> (unsigned)c.type & 1u)) { c.type = DetectionType::UNKNOWN; c.label.clear(); }
}
void ContactStore::setSnooze(Radio r, const uint8_t* mac, uint32_t untilMs) {
    for (Contact& c : contacts_) if (c.radio == r && std::memcmp(c.mac, mac, 6) == 0) c.snoozeUntilMs = untilMs;
}

Heard ContactStore::ingest(const Observation& o) {
    Verdict v = classify(o);
    if (o.radio == Radio::WIFI && v.type == DetectionType::UNKNOWN && !o.ssid.empty()) {
        // An open network using the name of an encrypted one nearby: the classic rogue access point.
        if (o.security == 1)
            for (const Contact& c : contacts_)
                if (c.radio == Radio::WIFI && c.security >= 2 && c.name == o.ssid && std::memcmp(c.mac, o.mac, 6) != 0 &&
                    o.tMs - c.lastMs <= TWIN_WINDOW_MS) { v.type = DetectionType::EVILTWIN; v.conf = Confidence::MED_CONF; v.label = "OPEN TWIN OF " + o.ssid; break; }
        // Raw capture only: two networks with one name from different makers that disagree about how they
        // are encrypted. The weaker one may be a copy set up to be easier to join. A maybe, not a sure thing.
        if (v.type == DetectionType::UNKNOWN && o.security >= 3)
            for (const Contact& c : contacts_)
                if (c.radio == Radio::WIFI && c.security >= 3 && c.security > o.security && c.security != 6 && c.name == o.ssid &&
                    std::memcmp(c.mac, o.mac, 3) != 0 && o.tMs - c.lastMs <= TWIN_WINDOW_MS) {
                    v.type = DetectionType::EVILTWIN; v.conf = Confidence::LOW_CONF; v.label = "WEAKER TWIN OF " + o.ssid; break;
                }
        // One of the owner's own patterns.
        if (v.type == DetectionType::UNKNOWN)
            if (const std::string* p = matchPattern(o.ssid)) { v.type = DetectionType::MINE; v.conf = Confidence::HIGH_CONF; v.label = "MATCHES " + *p; }
    }
    if (v.type != DetectionType::UNKNOWN && (typesOff_ >> (unsigned)v.type & 1u)) v = Verdict();
    const std::string heardName = nameIn(o);
    for (Contact& c : contacts_) {
        if (c.radio != o.radio || std::memcmp(c.mac, o.mac, 6) != 0) continue;
        const uint32_t gap = o.tMs - c.lastMs;
        c.rssi = o.rssi; c.lastMs = o.tMs; c.seen++;
        if (!heardName.empty()) c.name = heardName;
        if (o.radio == Radio::BLE) { const uint8_t g = guessKind(o.payload); if (g > c.looksLike) c.looksLike = g; }
        if (o.security > 2 || (o.security && c.security <= 2)) c.security = o.security;   // a raw capture knows the kind; a scan only knows "encrypted"
        c.randomAddr = o.randomAddr; c.connectable = o.connectable;
        bool promoted = false;
        if (c.type == DetectionType::UNKNOWN && v.type != DetectionType::UNKNOWN) {
            c.type = v.type; c.conf = v.conf; c.label = v.label; promoted = true;
        } else if (o.hint != DetectionType::UNKNOWN && v.type == o.hint && c.type != v.type &&
                   severityOf(v.type) == Severity::ATTACK && severityOf(c.type) != Severity::ATTACK) {
            // An attack seen in the act outranks what the device was already listed as.
            c.type = v.type; c.conf = v.conf; c.label = v.label; promoted = true;
        }
        mergeRid(c, o); mergeBeacon(c, o); nameBeacon(c);
        if (c.spam) {                                  // swept up in a flood, but it has stayed around: a real tag after all
            if (c.seen >= 6 && o.tMs - c.firstMs > FLOOD_QUIET_MS) { c.spam = false; return c.ignored ? Heard::NOTHING : Heard::NEW_FLAGGED; }
            return Heard::NOTHING;
        }
        if (c.ignored) return Heard::NOTHING;
        if (promoted) return Heard::NEW_FLAGGED;
        if (c.watched && gap > WATCH_GAP_MS) return Heard::WATCH_RETURN;
        return Heard::NOTHING;
    }
    Contact c;
    std::memcpy(c.mac, o.mac, 6);
    c.radio = o.radio; c.type = v.type; c.conf = v.conf; c.label = v.label;
    c.rssi = o.rssi; c.firstMs = c.lastMs = o.tMs; c.seen = 1; c.name = heardName; c.security = o.security;
    c.randomAddr = o.randomAddr; c.connectable = o.connectable;
    if (o.radio == Radio::BLE) c.looksLike = guessKind(o.payload);
    c.ignored = marked(ignored_, o.radio, o.mac);
    c.watched = marked(watched_, o.radio, o.mac);
    mergeRid(c, o); mergeBeacon(c, o); nameBeacon(c);
    if (contacts_.size() >= MAX_CONTACTS) {          // full: drop the stalest ordinary contact
        auto victim = contacts_.end();
        for (auto it = contacts_.begin(); it != contacts_.end(); ++it)
            if ((it->type == DetectionType::UNKNOWN || it->spam) && !it->watched && (victim == contacts_.end() || it->lastMs < victim->lastMs)) victim = it;
        if (victim == contacts_.end()) return Heard::NOTHING;   // every slot holds a flagged contact; keep them
        contacts_.erase(victim);
    }
    const bool tag = (c.type == DetectionType::AIRTAG || c.type == DetectionType::TILE || c.type == DetectionType::SAMSUNG_TAG ||
                      c.type == DetectionType::GOOGLE_TAG) && !c.ignored && !c.watched;
    if (tag) {
        trackerNew_.erase(std::remove_if(trackerNew_.begin(), trackerNew_.end(), [&](uint32_t t) { return o.tMs - t > FLOOD_WINDOW_MS; }), trackerNew_.end());
        trackerNew_.push_back(o.tMs);
        if (flood_) { c.spam = true; floodCount_++; floodLastMs_ = o.tMs; contacts_.push_back(c); return Heard::NOTHING; }
        if (trackerNew_.size() >= FLOOD_NEW) {         // a flood has started: sweep up the tags that set it off
            flood_ = true; floodCount_ = 1; floodLastMs_ = o.tMs; c.spam = true;
            for (Contact& k : contacts_) {
                const bool t2 = k.type == DetectionType::AIRTAG || k.type == DetectionType::TILE || k.type == DetectionType::SAMSUNG_TAG || k.type == DetectionType::GOOGLE_TAG;
                if (t2 && !k.watched && !k.ignored && !k.spam && o.tMs - k.firstMs <= FLOOD_WINDOW_MS && k.seen <= 3) { k.spam = true; floodCount_++; }
            }
            contacts_.push_back(c);
            return Heard::SPAM_FLOOD;
        }
    }
    contacts_.push_back(c);
    if (c.ignored) return Heard::NOTHING;
    if (c.watched) return Heard::WATCH_RETURN;       // a watched device, first heard this run
    return v.type != DetectionType::UNKNOWN ? Heard::NEW_FLAGGED : Heard::NOTHING;
}

const Contact* ContactStore::find(Radio r, const uint8_t* mac) const {
    for (const Contact& c : contacts_) if (c.radio == r && std::memcmp(c.mac, mac, 6) == 0) return &c;
    return nullptr;
}

void ContactStore::prune(uint32_t nowMs, uint32_t ageMs) {
    contacts_.erase(std::remove_if(contacts_.begin(), contacts_.end(), [&](const Contact& c) {
        if (c.spam) return nowMs - c.lastMs > SPAM_FORGET_MS;          // fake tags are heard once and never again
        return c.type == DetectionType::UNKNOWN && !c.watched && nowMs - c.lastMs > ageMs; }), contacts_.end());
    if (flood_ && nowMs - floodLastMs_ > FLOOD_QUIET_MS) { flood_ = false; trackerNew_.clear(); }   // it has died down
}

std::vector<const Contact*> ContactStore::flagged() const {
    std::vector<const Contact*> out;
    for (const Contact& c : contacts_) if (c.type != DetectionType::UNKNOWN && !c.ignored && !c.spam) out.push_back(&c);
    std::stable_sort(out.begin(), out.end(), [](const Contact* a, const Contact* b) { return a->lastMs > b->lastMs; });
    return out;
}
const Contact* ContactStore::latestFlagged() const {
    const auto f = flagged();
    return f.empty() ? nullptr : f.front();
}
unsigned ContactStore::countRadio(Radio r) const {
    unsigned n = 0; for (const Contact& c : contacts_) n += c.radio == r; return n;
}
unsigned ContactStore::countType(DetectionType t) const {
    unsigned n = 0; for (const Contact& c : contacts_) n += c.type == t; return n;
}
static char lowerCh(char ch) { return (ch >= 'A' && ch <= 'Z') ? (char)(ch + 32) : ch; }
static bool globMatch(const char* p, const char* s) {
    for (; *p; p++, s++) {
        if (*p == '*') { for (const char* t = s; ; t++) { if (globMatch(p + 1, t)) return true; if (!*t) return false; } }
        if (!*s) return false;
        if (*p != '?' && lowerCh(*p) != lowerCh(*s)) return false;
    }
    return *s == 0;
}
bool ContactStore::patternOk(const std::string& p) {
    int fixed = 0; for (char ch : p) fixed += ch != '*' && ch != '?' && ch != ' ';
    return fixed >= 2;
}
bool ContactStore::patternMatches(const std::string& p, const std::string& name) {
    if (!patternOk(p)) return false;
    const bool wild = p.find('*') != std::string::npos || p.find('?') != std::string::npos;
    return globMatch((wild ? p : p + "*").c_str(), name.c_str());       // plain text: names that start with it
}
const std::string* ContactStore::matchPattern(const std::string& name) const {
    for (const std::string& p : patterns_) if (patternMatches(p, name)) return &p;
    return nullptr;
}
void ContactStore::setPatterns(const std::vector<std::string>& p) {
    patterns_.clear();
    for (const std::string& x : p) if (patternOk(x) && patterns_.size() < MAX_PATTERNS) patterns_.push_back(x);
    for (Contact& c : contacts_) {
        if (c.radio != Radio::WIFI) continue;
        const std::string* hit = c.name.empty() ? nullptr : matchPattern(c.name);
        if (c.type == DetectionType::MINE && !hit) { c.type = DetectionType::UNKNOWN; c.label.clear(); }
        else if (c.type == DetectionType::UNKNOWN && hit && !(typesOff_ >> (unsigned)DetectionType::MINE & 1u)) {
            c.type = DetectionType::MINE; c.conf = Confidence::HIGH_CONF; c.label = "MATCHES " + *hit;
        }
        else if (c.type == DetectionType::MINE && hit) c.label = "MATCHES " + *hit;
    }
}

void ContactStore::nameBeacon(Contact& c) const {
    c.beaconName.clear();
    if (!c.beacon.have) return;
    for (const BeaconLabel& l : labels_) if (std::memcmp(l.uuid, c.beacon.uuid, 16) == 0) { c.beaconName = l.name; return; }
}
void ContactStore::setBeaconLabel(const uint8_t* uuid, const std::string& name) {
    labels_.erase(std::remove_if(labels_.begin(), labels_.end(), [&](const BeaconLabel& l) { return std::memcmp(l.uuid, uuid, 16) == 0; }), labels_.end());
    if (!name.empty()) { BeaconLabel l; std::memcpy(l.uuid, uuid, 16); l.name = name; labels_.push_back(l); }
    for (Contact& c : contacts_) nameBeacon(c);
}
unsigned ContactStore::countBeaconUuid(const uint8_t* uuid) const {
    unsigned n = 0;
    for (const Contact& c : contacts_) n += c.beacon.have && std::memcmp(c.beacon.uuid, uuid, 16) == 0;
    return n;
}
unsigned ContactStore::countFlagged() const {
    unsigned n = 0; for (const Contact& c : contacts_) n += c.type != DetectionType::UNKNOWN && !c.ignored && !c.spam; return n;
}

const char* explainType(DetectionType t) {
    switch (t) {
        case DetectionType::AIRTAG:
            return "A device on Apple's Find My network: an AirTag, or an iPhone, Mac or set of AirPods that is away from its owner. "
                   "One that stays near you and moves when you move may be tracking you. Most are just a neighbour's things.";
        case DetectionType::SAMSUNG_TAG: case DetectionType::GOOGLE_TAG: case DetectionType::TILE:
            return "A Bluetooth tracker tag, the kind clipped to keys and bags. "
                   "One that stays near you and moves when you move may be tracking you.";
        case DetectionType::FLOCK: case DetectionType::ALPR:
            return "An automatic licence plate reader. It photographs passing vehicles and records each plate with the time and place.";
        case DetectionType::AXON:
            return "Police body camera equipment, or kit from the same maker, broadcasting nearby.";
        case DetectionType::META:
            return "Camera glasses, or another device from the same maker. The wearer can record video and sound without it being obvious.";
        case DetectionType::SKIMMER:
            return "A Bluetooth serial module of the kind hidden inside card skimmers on fuel pumps and cash machines. "
                   "The same module is common in hobby electronics, so where you are matters.";
        case DetectionType::RAVEN:
            return "A gunshot detection sensor: a set of microphones that listens to the street.";
        case DetectionType::DRONE:
            return "A drone broadcasting Remote ID, the identity signal aviation rules require. "
                   "The broadcast carries its serial number and, when it has a fix, its position and its pilot's.";
        case DetectionType::CAMERA: case DetectionType::RING:
            return "A network camera or video doorbell, recognised by its maker's address block.";
        case DetectionType::HACKER:
            return "Wireless audit or attack hardware, recognised by a signature it broadcasts about itself.";
        case DetectionType::MINE:
            return "A Wi-Fi network whose name matches one of your own MY ALERTS patterns.";
        case DetectionType::EVILTWIN:
            return "An open Wi-Fi network using the name of an encrypted one nearby. It may be a fake set up to get "
                   "devices to join it. It can also be a harmless guest network, so check before trusting or blaming it.";
        case DetectionType::IBEACON:
            return "A proximity beacon, used by shops and venues to tell apps where a phone is.";
        case DetectionType::LISTENER:
            return "A smart speaker with microphones.";
        default:
            return "A device matching one of the detector's signatures.";
    }
}
