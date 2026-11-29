// ATOMWATCH - observations, classification and the contact store.
// New code for this fork (GPL-3.0-or-later). The signature tables and the
// Remote ID decoder it calls are SquachWatch-CYD's own, reused unchanged from
// ../src/signatures.cpp and ../src/remote_id.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "state.h"       // DetectionType, Confidence (upstream)
#include "remote_id.h"   // RemoteId::Info (upstream)

enum class Radio : uint8_t { BLE, WIFI };

// One thing heard on the air, before any judgement about what it is.
struct Observation {
    Radio       radio = Radio::BLE;
    uint32_t    tMs = 0;
    uint8_t     mac[6] = {0};
    int8_t      rssi = 0;
    uint8_t     channel = 0;              // Wi-Fi only
    std::vector<uint8_t> payload;         // BLE: raw advertisement bytes
    std::string ssid;                     // Wi-Fi only
};

struct Verdict {
    DetectionType type = DetectionType::UNKNOWN;
    Confidence    conf = Confidence::LOW_CONF;
    std::string   label;                  // what matched, in a few words
};

// Decide what an observation is. The ORDER of the checks is this fork's own
// and is simpler than upstream's DetectionEngine (no rate-based detections:
// DEAUTH and EVILTWIN need frame capture and are not handled here yet).
Verdict classify(const Observation& o);

enum class Severity : uint8_t { ORDINARY, FLAGGED, ATTACK };
Severity severityOf(DetectionType t);
// A short, screen-friendly name: "TRACKER", "CAMERA", "DRONE"...
const char* shortKind(DetectionType t);

struct Contact {
    uint8_t       mac[6] = {0};
    Radio         radio = Radio::BLE;
    DetectionType type = DetectionType::UNKNOWN;
    Confidence    conf = Confidence::LOW_CONF;
    std::string   label;
    int8_t        rssi = 0;
    uint32_t      firstMs = 0, lastMs = 0;
    uint32_t      seen = 0;
    RemoteId::Info rid;                   // drones only
};

class ContactStore {
public:
    // Returns true when this observation produced a NEW flagged contact.
    bool ingest(const Observation& o);
    const std::vector<Contact>& all() const { return contacts_; }
    // Flagged contacts, newest first.
    std::vector<const Contact*> flagged() const;
    const Contact* latestFlagged() const;
    unsigned countRadio(Radio r) const;
    unsigned countType(DetectionType t) const;
    unsigned countFlagged() const;
    const Contact* find(Radio r, const uint8_t* mac) const;
    // Ordinary contacts not heard for `ageMs` are forgotten; flagged ones are kept.
    void prune(uint32_t nowMs, uint32_t ageMs);
    static constexpr size_t MAX_CONTACTS = 600;
private:
    std::vector<Contact> contacts_;
};

std::string macStr(const uint8_t* mac);
