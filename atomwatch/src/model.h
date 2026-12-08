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
    uint8_t     security = 0;             // Wi-Fi only: 0 not known, 1 open, 2 encrypted (kind not known), 3 WPA, 4 WPA2, 5 WPA3, 6 enterprise
    // Set by a source that has already worked out what this is from more than the classifier sees:
    // a deauth flood is a rate, a Pwnagotchi is recognised from its whole beacon.
    DetectionType hint = DetectionType::UNKNOWN;
    std::string hintLabel;
    bool        randomAddr = false;       // Bluetooth only: it advertised from a random address, not a public one
    bool        connectable = true;       // Bluetooth only: its advert says it takes connections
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
struct Contact;
// The same, but an ordinary device is named by its radio: "BLUETOOTH" or "WI-FI".
const char* kindOf(const Contact& k);
// "IPHONE?", "ANDROID?"... for Contact::looksLike, or "" for none. The question mark is part of it: these are guesses.
const char* looksLikeName(uint8_t rank);
// The best few words to tell one device from another: what matched, else its name, else its address.
std::string titleOf(const Contact& k);

// What an iBeacon says about itself. The UUID names the deployment (one company's or one
// chain's beacons share it), major usually the site, minor the individual unit.
struct Beacon {
    bool     have = false;
    uint8_t  uuid[16] = {0};
    uint16_t major = 0, minor = 0;
    int8_t   txPower = 0;                 // the signal it claims to have at one metre, dBm
};
std::string beaconUuid(const Beacon& b);                  // 8-4-4-4-12 hex
// A rough distance in metres from the claimed one-metre power and the signal heard. Walls,
// bodies and shelving throw it off by a factor of two or more; -1 if it cannot be worked out.
double beaconMetres(const Beacon& b, int rssi);

struct Contact {
    uint8_t       mac[6] = {0};
    Radio         radio = Radio::BLE;
    DetectionType type = DetectionType::UNKNOWN;
    Confidence    conf = Confidence::LOW_CONF;
    std::string   label;
    uint8_t       security = 0;           // Wi-Fi: as Observation::security
    bool          randomAddr = false, connectable = true;   // Bluetooth: how to reach it, for RING
    // Bluetooth devices that give no name: a best guess at what one is from the form of its advert,
    // ranked so a later advert only ever raises it. 0 none, 1 Apple, 2 Samsung, 3 AirPods, 4 Android, 5 iPhone.
    uint8_t       looksLike = 0;
    std::string   name;                   // what it calls itself: Wi-Fi network name or Bluetooth name, if any
    int8_t        rssi = 0;
    uint32_t      firstMs = 0, lastMs = 0;
    uint32_t      seen = 0;
    std::string   beaconName;             // the owner's own name for this beacon's UUID, if they gave one
    Beacon        beacon;                 // iBeacons only
    RemoteId::Info rid;                   // drones only
    bool          ignored = false;        // on the owner's ignore list: counted, never flagged or alerted
    uint32_t      snoozeUntilMs = 0;      // no alerts from this device before this time; not kept between runs
    bool          spam = false;           // one of a storm of fake tracker tags: kept out of the flagged list
    bool          watched = false;        // on the watch list: alerts again each time it comes back
};

// What one observation amounted to.
enum class Heard : uint8_t { NOTHING, NEW_FLAGGED, WATCH_RETURN, SPAM_FLOOD };

// A device the owner has marked, kept between runs.
struct Mark { Radio radio; uint8_t mac[6]; std::string note; };

// A few sentences on what a type of device is, in plain English. This fork's own words.
const char* explainType(DetectionType t);

class ContactStore {
public:
    Heard ingest(const Observation& o);
    // Marks. Setting one applies it to the live contact too.
    void setIgnored(Radio r, const uint8_t* mac, bool on, const std::string& note = "");
    void setWatched(Radio r, const uint8_t* mac, bool on, const std::string& note = "");
    // Types switched off by the owner: one bit per DetectionType. A device of an off type is
    // treated as ordinary: listed, never flagged, never logged.
    void setTypesOff(uint32_t mask);
    void setSnooze(Radio r, const uint8_t* mac, uint32_t untilMs);
    void clearIgnored();
    void clearWatched();
    const std::vector<Mark>& ignoredMarks() const { return ignored_; }
    const std::vector<Mark>& watchedMarks() const { return watched_; }
    // A watched device counts as "back" if it was silent for this long.
    static constexpr uint32_t WATCH_GAP_MS = 60000;
    const std::vector<Contact>& all() const { return contacts_; }
    // Flagged contacts, newest first.
    std::vector<const Contact*> flagged() const;
    const Contact* latestFlagged() const;
    unsigned countRadio(Radio r) const;
    unsigned countType(DetectionType t) const;
    unsigned countFlagged() const;
    // MY ALERTS: up to MAX_PATTERNS Wi-Fi names of the owner's own to flag. Plain text catches names
    // that start with it; * stands for anything and ? for one character. Letter case is ignored.
    static constexpr size_t MAX_PATTERNS = 8;
    static bool patternOk(const std::string& p);              // at least two fixed characters
    static bool patternMatches(const std::string& p, const std::string& name);
    void setPatterns(const std::vector<std::string>& p);      // relabels what is already listed
    const std::vector<std::string>& patterns() const { return patterns_; }
    // The owner's names for beacon UUIDs ("WALMART"). An empty name removes one. Applied to every beacon listed.
    struct BeaconLabel { uint8_t uuid[16]; std::string name; };
    void setBeaconLabel(const uint8_t* uuid, const std::string& name);
    const std::vector<BeaconLabel>& beaconLabels() const { return labels_; }
    unsigned countBeaconUuid(const uint8_t* uuid) const;      // beacons in range sharing a UUID, this one included
    const Contact* find(Radio r, const uint8_t* mac) const;
    // Ordinary contacts not heard for `ageMs` are forgotten; flagged ones are kept.
    void prune(uint32_t nowMs, uint32_t ageMs);
    static constexpr size_t MAX_CONTACTS = 600;
    // A spam flood: this many new tracker tags inside FLOOD_WINDOW_MS. Real tags do not arrive like that.
    // Only tracker tags count, so a shop full of retail beacons is never mistaken for one.
    static constexpr unsigned FLOOD_NEW = 10;
    static constexpr uint32_t FLOOD_WINDOW_MS = 10000, FLOOD_QUIET_MS = 30000, SPAM_FORGET_MS = 60000;
    bool flooding() const { return flood_; }
    unsigned floodCount() const { return floodCount_; }       // fake tags counted in the current or last flood
private:
    std::vector<Contact> contacts_;
    std::vector<Mark> ignored_, watched_;
    uint32_t typesOff_ = 0;
    std::vector<BeaconLabel> labels_;
    std::vector<std::string> patterns_;
    const std::string* matchPattern(const std::string& name) const;
    // An open network with the name of an encrypted one heard in the last two minutes.
    static constexpr uint32_t TWIN_WINDOW_MS = 120000;
    void nameBeacon(Contact& c) const;
    std::vector<uint32_t> trackerNew_;                        // when each recent new tracker tag was first heard
    bool flood_ = false; unsigned floodCount_ = 0; uint32_t floodLastMs_ = 0;
};

std::string macStr(const uint8_t* mac);
