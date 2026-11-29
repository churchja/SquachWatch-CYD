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
    return o.radio == Radio::BLE ? classifyBle(o) : classifyWifi(o);
}

static void mergeRid(Contact& c, const Observation& o) {
    if (c.type != DetectionType::DRONE || o.payload.empty()) return;
    if (o.radio == Radio::BLE) RemoteId::merge(o.payload.data(), (uint8_t)std::min<size_t>(o.payload.size(), 255), c.rid, o.tMs);
    else RemoteId::mergeBeacon(o.payload.data(), (uint16_t)o.payload.size(), c.rid, o.tMs);
}

bool ContactStore::ingest(const Observation& o) {
    const Verdict v = classify(o);
    for (Contact& c : contacts_) {
        if (c.radio != o.radio || std::memcmp(c.mac, o.mac, 6) != 0) continue;
        c.rssi = o.rssi; c.lastMs = o.tMs; c.seen++;
        bool promoted = false;
        if (c.type == DetectionType::UNKNOWN && v.type != DetectionType::UNKNOWN) {
            c.type = v.type; c.conf = v.conf; c.label = v.label; promoted = true;
        }
        mergeRid(c, o);
        return promoted;
    }
    Contact c;
    std::memcpy(c.mac, o.mac, 6);
    c.radio = o.radio; c.type = v.type; c.conf = v.conf; c.label = v.label;
    c.rssi = o.rssi; c.firstMs = c.lastMs = o.tMs; c.seen = 1;
    mergeRid(c, o);
    if (contacts_.size() >= MAX_CONTACTS) {          // full: drop the stalest ordinary contact
        auto victim = contacts_.end();
        for (auto it = contacts_.begin(); it != contacts_.end(); ++it)
            if (it->type == DetectionType::UNKNOWN && (victim == contacts_.end() || it->lastMs < victim->lastMs)) victim = it;
        if (victim == contacts_.end()) return false; // every slot holds a flagged contact; keep them
        contacts_.erase(victim);
    }
    contacts_.push_back(c);
    return v.type != DetectionType::UNKNOWN;
}

const Contact* ContactStore::find(Radio r, const uint8_t* mac) const {
    for (const Contact& c : contacts_) if (c.radio == r && std::memcmp(c.mac, mac, 6) == 0) return &c;
    return nullptr;
}

void ContactStore::prune(uint32_t nowMs, uint32_t ageMs) {
    contacts_.erase(std::remove_if(contacts_.begin(), contacts_.end(), [&](const Contact& c) {
        return c.type == DetectionType::UNKNOWN && nowMs - c.lastMs > ageMs; }), contacts_.end());
}

std::vector<const Contact*> ContactStore::flagged() const {
    std::vector<const Contact*> out;
    for (const Contact& c : contacts_) if (c.type != DetectionType::UNKNOWN) out.push_back(&c);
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
unsigned ContactStore::countFlagged() const {
    unsigned n = 0; for (const Contact& c : contacts_) n += c.type != DetectionType::UNKNOWN; return n;
}
