#include "app.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

const char* App::name(Screen s) {
    switch (s) {
        case Screen::BOOT: return "BOOT"; case Screen::HOME: return "HOME"; case Screen::LOG: return "LOG";
        case Screen::ALERT: return "CARD"; case Screen::HUNT: return "HUNT"; case Screen::INFO: return "INFO";
        case Screen::SETTINGS: return "SETTINGS"; case Screen::TYPES: return "TYPES"; case Screen::MINE: return "MY ALERTS"; case Screen::SPAM: return "SPAM WARNING"; case Screen::NAME: return "NAME ENTRY"; case Screen::POWER_OFF: return "POWER OFF"; default: return "CONFIRM_EXIT";
    }
}

const char* App::name(List l) {
    switch (l) {
        case List::FLAGGED: return "FLAGGED"; case List::ALL: return "ALL DEVICES"; case List::WIFI: return "WI-FI";
        case List::BLUETOOTH: return "BLUETOOTH"; case List::BEACONS: return "BEACONS"; default: return "IGNORED";
    }
}

std::vector<const Contact*> App::liveRows() const {
    if (list_ == List::FLAGGED) return store_.flagged();
    std::vector<const Contact*> out;
    for (const Contact& c : store_.all()) {
        if (c.ignored != (list_ == List::IGNORED)) continue;
        if (list_ == List::WIFI && c.radio != Radio::WIFI) continue;
        if (list_ == List::BLUETOOTH && c.radio != Radio::BLE) continue;
        if (list_ == List::BEACONS && c.type != DetectionType::IBEACON) continue;
        out.push_back(&c);
    }
    // Strongest signal first, in 8 dB steps so rows do not swap on every small flicker.
    std::stable_sort(out.begin(), out.end(), [](const Contact* a, const Contact* b) {
        const int sa = (a->rssi - 127) / 8, sb = (b->rssi - 127) / 8;
        return sa != sb ? sa > sb : a->firstMs < b->firstMs; });
    return out;
}

// A card opened from a list steps through that list. Any other card steps through the
// flagged devices, or through every device if the one showing is not among them.
std::vector<const Contact*> App::cardRows() const {
    const Contact* cur = opened();
    auto has = [&](const std::vector<const Contact*>& v) { return std::find(v.begin(), v.end(), cur) != v.end(); };
    if (back_ == Screen::LOG) { auto v = rows(); if (has(v)) return v; }
    auto v = store_.flagged();
    if (has(v)) return v;
    v.clear();
    for (const Contact& c : store_.all()) if (cur && c.ignored == cur->ignored) v.push_back(&c);
    return v;
}

// The most likely new address of a hunted device that has gone quiet: an unnamed Bluetooth device
// with the same guessed kind, first heard around or after the old one's last advert, at a similar
// strength. Only ordinary devices with a guessed kind qualify: this is for phones, whose addresses
// change every quarter of an hour or so.
const Contact* App::successor(const Contact& gone) const {
    if (gone.radio != Radio::BLE || gone.type != DetectionType::UNKNOWN || !gone.looksLike || !gone.name.empty()) return nullptr;
    const Contact* best = nullptr; int bestGap = 16;                    // within 15 dB of where the old one was
    for (const Contact& c : store_.all()) {
        if (&c == &gone || c.radio != Radio::BLE || c.type != DetectionType::UNKNOWN || c.ignored) continue;
        if (c.looksLike != gone.looksLike || !c.name.empty()) continue;
        if (c.firstMs + 5000 < gone.lastMs) continue;                   // it was already around while the old one was talking
        bool no = false;
        for (const auto& d : declined_) no |= std::memcmp(d.data(), c.mac, 6) == 0;
        if (no) continue;
        const int gap = std::abs((int)c.rssi - (int)huntEma_);
        if (gap < bestGap) { best = &c; bestGap = gap; }
    }
    return best;
}

std::vector<const Contact*> App::rows() const {
    std::vector<const Contact*> live = liveRows();
    if (held_.empty()) return live;
    std::vector<const Contact*> out;
    for (const auto& h : held_) {                       // the held order first, minus anything that has left the list
        const Contact* c = store_.find(h.first, h.second.data());
        if (c && std::find(live.begin(), live.end(), c) != live.end()) out.push_back(c);
    }
    for (const Contact* c : live) if (std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);   // newcomers at the bottom
    return out;
}

void App::hold(const std::vector<const Contact*>& r) {
    held_.clear();
    for (const Contact* c : r) { std::array<uint8_t, 6> m; std::memcpy(m.data(), c->mac, 6); held_.push_back({c->radio, m}); }
}

void App::showList(List l) { list_ = l; ui.selected = 0; ui.logTop = 0; haveSel_ = false; held_.clear(); screen_ = Screen::LOG; }

void App::follow(const std::vector<const Contact*>& r) {
    haveSel_ = ui.selected >= 0 && ui.selected < (int)r.size();
    if (haveSel_) { std::memcpy(selMac_, r[ui.selected]->mac, 6); selRadio_ = r[ui.selected]->radio; }
}


void App::open(const Contact& k, Screen back, uint32_t untilMs) {
    std::memcpy(openedMac_, k.mac, 6); openedRadio_ = k.radio; haveOpened_ = true;
    back_ = back; screen_ = Screen::ALERT; alertUntil_ = untilMs;
}

static bool isTracker(DetectionType t) {
    return t == DetectionType::AIRTAG || t == DetectionType::TILE || t == DetectionType::SAMSUNG_TAG || t == DetectionType::GOOGLE_TAG;
}

// The types the owner can switch on and off, in the order shown.
static const DetectionType FILTERABLE[] = {
    DetectionType::FLOCK, DetectionType::ALPR, DetectionType::AXON, DetectionType::RAVEN, DetectionType::CAMERA, DetectionType::RING,
    DetectionType::META, DetectionType::DRONE, DetectionType::AIRTAG, DetectionType::SAMSUNG_TAG, DetectionType::GOOGLE_TAG,
    DetectionType::TILE, DetectionType::SKIMMER, DetectionType::HACKER, DetectionType::EVILTWIN, DetectionType::DEAUTH, DetectionType::IBEACON, DetectionType::LISTENER,
};
static const int QUIET_MIN[] = {0, 30, 60, 240};

std::vector<std::pair<std::string, std::string>> App::settingsRows() const {
    int off = 0; for (DetectionType t : FILTERABLE) off += cfg_.typesOff >> (unsigned)t & 1u;
    return {
        {"ALERTS", cfg_.alerts ? "ON" : "OFF"},
        {"SOUND", cfg_.sound ? "ON" : "OFF"},
        {"SCREEN", cfg_.screenMode == 0 ? "GREEN+AMBER" : cfg_.screenMode == 1 ? "GREEN" : "AMBER"},
        {"QUIET FOR", ui.quietLeftMin > 0 ? std::to_string(ui.quietLeftMin) + " MIN" : "OFF"},
        {"ALERT FILTER", cfg_.alertFilter == 0 ? "ALL" : cfg_.alertFilter == 1 ? "LIKELY+" : "SURE ONLY"},
        {"TYPES", off == 0 ? "ALL ON  >" : std::to_string(off) + " OFF  >"},
        {"MY ALERTS", std::to_string(store_.patterns().size()) + " SET  >"},
        {"ALERT TIME", cfg_.alertSeconds == 0 ? "UNTIL KEY" : std::to_string(cfg_.alertSeconds) + " S"},
        {"TRACKERS", cfg_.trackerAlerts ? "ALERT" : "LOG ONLY"},
        {"WI-FI SCAN", cfg_.wifiSeconds == 0 ? "OFF" : std::to_string(cfg_.wifiSeconds) + " S"},
        {"UNIGNORE ALL", std::to_string(store_.ignoredMarks().size())},
        {"UNWATCH ALL", std::to_string(store_.watchedMarks().size())},
    };
}

std::vector<std::pair<std::string, std::string>> App::mineRows() const {
    std::vector<std::pair<std::string, std::string>> rows;
    const auto& p = store_.patterns();
    for (size_t i = 0; i < ContactStore::MAX_PATTERNS; i++)
        rows.push_back({"NAME " + std::to_string(i + 1), i < p.size() ? p[i] : "-"});
    return rows;
}

std::vector<std::pair<std::string, std::string>> App::typeRows() const {
    std::vector<std::pair<std::string, std::string>> rows;
    for (DetectionType t : FILTERABLE) rows.push_back({detectionTypeName(t), cfg_.typesOff >> (unsigned)t & 1u ? "OFF" : "ON"});
    return rows;
}

// Whether a flagged device may take over the screen and sound. It is in the log either way.
bool App::mayAlert(const Contact& k, Heard h, uint32_t nowMs) const {
    if (!cfg_.alerts) return false;
    if (quietUntil_ && nowMs < quietUntil_) return false;                               // QUIET FOR
    if (k.snoozeUntilMs > nowMs) return false;                                          // this device is snoozed
    if (isTracker(k.type) && !cfg_.trackerAlerts && h == Heard::NEW_FLAGGED) return false;
    if (h == Heard::NEW_FLAGGED && (int)k.conf < cfg_.alertFilter) return false;        // a watched device always gets through
    return true;
}

void App::heard(const Observation& o, uint32_t nowMs) {
    const Heard h = store_.ingest(o);
    if (h == Heard::NOTHING) return;
    if (h == Heard::SPAM_FLOOD) {                       // one warning for the whole storm, then quiet until it dies down
        const bool live = cfg_.alerts && !(quietUntil_ && nowMs < quietUntil_);
        // The first few fake tags will each have raised a card before the storm was recognised:
        // a card showing one of them gives way to the warning.
        const bool fakeCard = screen_ == Screen::ALERT && opened() && opened()->spam;
        if (fakeCard) { screen_ = back_; haveOpened_ = false; alertUntil_ = 0; }
        if (live && (screen_ == Screen::HOME || screen_ == Screen::LOG)) { back_ = screen_; screen_ = Screen::SPAM; sfx(Sfx::DANGER); }
        return;
    }
    const Contact* k = store_.find(o.radio, o.mac);
    if (!k) return;
    if (hooks_.flagged) hooks_.flagged(*k, h);
    if (!mayAlert(*k, h, nowMs)) return;                                // quiet: it is in the log
    // The boot screen waits for a key. Hold the alert until the owner is past it.
    if (screen_ == Screen::BOOT) { pending_ = true; std::memcpy(pendingMac_, o.mac, 6); pendingRadio_ = o.radio; return; }
    // Only the home screen, the log and an alert that has run its time can be taken over.
    // Never a card someone is reading, a hunt, an info page, settings or the exit question.
    if (screen_ == Screen::ALERT) { if (alertUntil_ == 0 || nowMs < alertUntil_) return; }
    else if (screen_ != Screen::HOME && screen_ != Screen::LOG) return;
    open(*k, screen_ == Screen::ALERT ? back_ : screen_, alertEnd(nowMs));
    sfx(severityOf(k->type) == Severity::ATTACK ? Sfx::DANGER : Sfx::ALERT);
}

void App::tick(uint32_t nowMs) {
    ui.nowMs = nowMs;
    if (screen_ == Screen::ALERT && alertUntil_ && nowMs >= alertUntil_) { screen_ = back_; alertUntil_ = 0; }
    if (noticeUntil_ && nowMs >= noticeUntil_) { ui.notice.clear(); noticeUntil_ = 0; }
    // A card, hunt or info page whose device is no longer being heard closes itself.
    if ((screen_ == Screen::ALERT || screen_ == Screen::HUNT || screen_ == Screen::INFO) && !opened()) {
        haveOpened_ = false; alertUntil_ = 0; screen_ = back_;
    }
    if (quietUntil_ && nowMs >= quietUntil_) { quietUntil_ = 0; quietChoice_ = 0; }
    ui.quietLeftMin = quietUntil_ ? (int)((quietUntil_ - nowMs + 59999) / 60000) : 0;
    ui.spamCount = store_.flooding() ? (int)store_.floodCount() : 0;
    ui.listHeld = !held_.empty();
    ui.cardPos = ui.cardCount = 0;
    if (screen_ == Screen::ALERT) {
        const auto v = cardRows();
        const auto it = std::find(v.begin(), v.end(), opened());
        if (it != v.end()) { ui.cardCount = (int)v.size(); ui.cardPos = (int)(it - v.begin()) + 1; }
    }
    if (screen_ == Screen::HUNT) if (const Contact* k = opened()) {
        if (k->lastMs != huntHeard_) { huntHeard_ = k->lastMs; huntEma_ = 0.6 * huntEma_ + 0.4 * k->rssi; }
        if (nowMs - huntSnapAt_ >= 2000) {
            ui.huntTrend = huntEma_ - huntSnap_ > 2 ? 1 : huntEma_ - huntSnap_ < -2 ? -1 : 0;
            huntSnap_ = huntEma_; huntSnapAt_ = nowMs;
        }
        ui.huntDbm = (int)(huntEma_ - 0.5);
        if (nowMs - k->lastMs >= FOLLOW_QUIET_MS) {
            const Contact* next = successor(*k);
            offer_ = next != nullptr;
            if (next) {
                std::memcpy(offerMac_, next->mac, 6);
                ui.huntOffer = std::string("A NEW ") + looksLikeName(next->looksLike) + " APPEARED AT " + std::to_string((int)next->rssi) + " dBm";
            }
        } else offer_ = false;
        if (!offer_) ui.huntOffer.clear();
        // Geiger ticks that quicken as the signal strengthens: about one a second far away, five a second close.
        if (nowMs >= nextTick_) {
            double near = (huntEma_ + 95.0) / 55.0; near = near < 0 ? 0 : near > 1 ? 1 : near;      // -95 dBm = 0, -40 dBm = 1
            sfx(Sfx::TICK); nextTick_ = nowMs + (uint32_t)(1200 - 1000 * near);
        }
    }
    const auto r = rows();
    const int rows = (int)r.size();
    if (haveSel_) {                                                     // the list reorders as signals change: stay on the same device
        for (int i = 0; i < rows; i++) if (r[i]->radio == selRadio_ && std::memcmp(r[i]->mac, selMac_, 6) == 0) { ui.selected = i; break; }
    }
    if (ui.selected >= rows) ui.selected = rows > 0 ? rows - 1 : 0;
    if (ui.selected < ui.logTop) ui.logTop = ui.selected;               // keep the highlighted row on screen
    if (ui.selected > ui.logTop + 5) ui.logTop = ui.selected - 5;
    if (ui.logTop > 0 && ui.logTop + 6 > rows) ui.logTop = rows > 6 ? rows - 6 : 0;
}

// Every key press gets a sound: a clack when the screen changes, a click when something on it moves.
bool App::key(Key k, uint32_t nowMs, char typed) {
    if (k == Key::NONE) return true;
    const Screen was = screen_; const int row = ui.selected, srow = setRow_; const bool hadOpen = haveOpened_;
    uint8_t mac[6]; std::memcpy(mac, openedMac_, 6);
    const std::string typedBefore = nameBuf_;
    const bool stay = press(k, nowMs, typed);
    if (screen_ == Screen::HUNT && was != Screen::HUNT) { nextTick_ = nowMs; declined_.clear(); offer_ = false; ui.huntOffer.clear(); }
    if (screen_ != was) { if (was != Screen::BOOT) sfx(Sfx::CLACK); }
    else if (typedBefore != nameBuf_ || row != ui.selected || srow != setRow_ || hadOpen != haveOpened_ || std::memcmp(mac, openedMac_, 6) != 0
             || (was == Screen::SETTINGS && (k == Key::OK || k == Key::LEFT || k == Key::RIGHT))
             || ((was == Screen::SETTINGS || was == Screen::TYPES || was == Screen::MINE) && (k == Key::OK || k == Key::LEFT || k == Key::RIGHT || k == Key::UP || k == Key::DOWN))
             || (was == Screen::ALERT && (k == Key::W || k == Key::I || k == Key::S || k == Key::R))) sfx(Sfx::CLICK);
    return stay;
}

bool App::press(Key k, uint32_t nowMs, char typed) {
    const auto r = rows();
    const int rows = (int)r.size();
    switch (screen_) {
    case Screen::BOOT:                                  // any key leaves the boot screen
        screen_ = Screen::HOME;
        if (pending_) {                                 // show what turned up while it was waiting
            pending_ = false;
            if (const Contact* p = store_.find(pendingRadio_, pendingMac_)) if (!p->ignored) {
                open(*p, Screen::HOME, alertEnd(nowMs));
                sfx(severityOf(p->type) == Severity::ATTACK ? Sfx::DANGER : Sfx::ALERT);
                return true;
            }
        }
        sfx(Sfx::CLACK);
        return true;

    case Screen::HOME:
        if (k == Key::L) showList(store_.countFlagged() ? List::FLAGGED : List::ALL);
        else if (k == Key::B) showList(List::BEACONS);  // every retail beacon in range
        else if (k == Key::D) showList(List::WIFI);     // scan view: every network, then every Bluetooth device
        else if (k == Key::OK) {                        // newest contact's card; with nothing flagged, every device heard
            if (const Contact* last = store_.latestFlagged()) open(*last, Screen::HOME, 0);
            else showList(List::ALL);
        }
        else if (k == Key::S) { setRow_ = 0; screen_ = Screen::SETTINGS; }
        else if (k == Key::BACK || k == Key::QUIT) screen_ = Screen::CONFIRM_EXIT;      // leaving the app asks first
        return true;

    case Screen::NAME: {                                // typing a name for a beacon's owner
        if (typingPattern_) {                           // a MY ALERTS pattern
            if (typed == '\b') { if (!nameBuf_.empty()) nameBuf_.pop_back(); typeError_.clear(); }
            else if (typed) { if (nameBuf_.size() < 16) nameBuf_ += typed; typeError_.clear(); }
            else if (k == Key::OK) {
                while (!nameBuf_.empty() && nameBuf_.back() == ' ') nameBuf_.pop_back();
                if (!nameBuf_.empty() && !ContactStore::patternOk(nameBuf_)) { typeError_ = "TOO VAGUE: IT NEEDS AT LEAST TWO LETTERS OR NUMBERS"; return true; }
                std::vector<std::string> p = store_.patterns();
                if (mineRow_ < (int)p.size()) { if (nameBuf_.empty()) p.erase(p.begin() + mineRow_); else p[mineRow_] = nameBuf_; }
                else if (!nameBuf_.empty()) p.push_back(nameBuf_);
                store_.setPatterns(p);
                if (hooks_.saveLists) hooks_.saveLists();
                typingPattern_ = false; nameBuf_.clear(); screen_ = Screen::MINE;
            }
            else if (k == Key::BACK) { typingPattern_ = false; nameBuf_.clear(); screen_ = Screen::MINE; }
            return true;
        }
        const Contact* cur = opened();
        if (!cur || !cur->beacon.have) { screen_ = Screen::ALERT; return true; }
        if (typed == '\b') { if (!nameBuf_.empty()) nameBuf_.pop_back(); }
        else if (typed == '?' || typed == '*' || typed == '.') { }      // not for names
        else if (typed) { if (nameBuf_.size() < 12) nameBuf_ += typed; }
        else if (k == Key::OK) {                        // Enter: save, or remove if left empty
            while (!nameBuf_.empty() && nameBuf_.back() == ' ') nameBuf_.pop_back();
            store_.setBeaconLabel(cur->beacon.uuid, nameBuf_);
            if (hooks_.saveLists) hooks_.saveLists();
            ui.notice = nameBuf_.empty() ? "NAME REMOVED" : "NAMED " + nameBuf_; noticeUntil_ = nowMs + 1500;
            screen_ = Screen::ALERT;
        }
        else if (k == Key::BACK) screen_ = Screen::ALERT;   // Esc: leave it as it was
        return true;
    }

    case Screen::SPAM:                                  // any key puts the warning away
        screen_ = back_ == Screen::LOG ? Screen::LOG : Screen::HOME;
        return true;

    case Screen::POWER_OFF:                             // the system is going down: nothing more to do
        return true;

    case Screen::CONFIRM_EXIT:
        if (k == Key::P) {                              // shut the device down, so it is safe to switch off
            if (hooks_.powerOff && hooks_.powerOff()) { screen_ = Screen::POWER_OFF; return true; }
            exitNote_ = "COULD NOT START A SHUTDOWN FROM HERE";
            return true;
        }
        exitNote_.clear();
        if (k == Key::OK) return false;
        screen_ = Screen::HOME;
        return true;

    case Screen::LOG:
        if (k == Key::UP) {
            if (ui.selected > 0) ui.selected--;
            follow(r);
            if (ui.selected == 0) { held_.clear(); haveSel_ = false; }      // back at the top: live again
        }
        else if (k == Key::DOWN) {
            if (held_.empty() && rows > 1) hold(r);                         // leaving the top row: hold the order
            if (ui.selected + 1 < rows) ui.selected++;
            follow(r);
        }
        else if (k == Key::RIGHT) showList((List)(((int)list_ + 1) % 6));
        else if (k == Key::LEFT) showList((List)(((int)list_ + 5) % 6));
        else if (k == Key::OK) { if (ui.selected < rows) open(*r[ui.selected], Screen::LOG, 0); }   // opened by hand: stays until a key
        else if (k == Key::BACK || k == Key::L || k == Key::D || k == Key::B) screen_ = Screen::HOME;
        return true;

    case Screen::ALERT: {
        const Contact* cur = opened();
        alertUntil_ = 0;                                // touched: it stays until the owner leaves it
        if (cur && k == Key::H) {
            huntEma_ = huntSnap_ = cur->rssi; huntHeard_ = cur->lastMs; huntSnapAt_ = nowMs;
            ui.huntDbm = cur->rssi; ui.huntTrend = 0; screen_ = Screen::HUNT;
        } else if (cur && k == Key::M) {
            screen_ = Screen::INFO;
        } else if (cur && k == Key::R && canRing(cur->type) && !ringing_) {
            if (hooks_.ring && hooks_.ring(*cur)) { ringing_ = true; ui.notice = "CALLING IT..."; noticeUntil_ = nowMs + 30000; }
            else { ui.notice = "CANNOT RING NOW"; noticeUntil_ = nowMs + 2000; }
        } else if (cur && k == Key::N && cur->beacon.have) {
            nameBuf_ = cur->beaconName; screen_ = Screen::NAME;
        } else if (cur && k == Key::S && !cur->ignored) {
            // Each press steps the snooze: 10 minutes, 30, an hour, four hours, then off again.
            static const int STEPS[] = {10, 30, 60, 240};
            const uint32_t left = cur->snoozeUntilMs > nowMs ? (cur->snoozeUntilMs - nowMs) / 60000 : 0;
            int next = -1;
            for (int i = 0; i < 4; i++) if ((uint32_t)STEPS[i] > left + (left ? 1 : 0)) { next = STEPS[i]; break; }
            store_.setSnooze(openedRadio_, openedMac_, next < 0 ? 0 : nowMs + (uint32_t)next * 60000u);
            ui.notice = next < 0 ? "SNOOZE OFF" : next < 60 ? "SNOOZED " + std::to_string(next) + " MIN" : "SNOOZED " + std::to_string(next / 60) + " HR";
            noticeUntil_ = nowMs + 1500;
        } else if (cur && k == Key::W && !cur->ignored) {
            const bool on = !cur->watched;
            store_.setWatched(openedRadio_, openedMac_, on, std::string(kindOf(*cur)) + " " + titleOf(*cur));
            if (hooks_.saveLists) hooks_.saveLists();
            ui.notice = on ? "WATCHING" : "WATCH OFF"; noticeUntil_ = nowMs + 1500;
        } else if (cur && k == Key::I && cur->ignored) {
            store_.setIgnored(openedRadio_, openedMac_, false);         // taken back off the ignore list; the card stays
            if (hooks_.saveLists) hooks_.saveLists();
            ui.notice = "NO LONGER IGNORED"; noticeUntil_ = nowMs + 1500;
        } else if (cur && k == Key::I) {
            store_.setIgnored(openedRadio_, openedMac_, true, std::string(kindOf(*cur)) + " " + titleOf(*cur));
            store_.setWatched(openedRadio_, openedMac_, false);
            if (hooks_.saveLists) hooks_.saveLists();
            haveOpened_ = false; haveSel_ = false; screen_ = back_;   // it moves to the ignored list and will not alert again
        } else if (cur && (k == Key::UP || k == Key::DOWN || k == Key::LEFT || k == Key::RIGHT)) {
            const auto v = cardRows();                  // step to the next or previous device without leaving the card
            const auto it = std::find(v.begin(), v.end(), cur);
            if (it != v.end() && v.size() > 1) {
                const int n = (int)v.size(), step = (k == Key::DOWN || k == Key::RIGHT) ? 1 : n - 1;
                const Contact* next = v[((int)(it - v.begin()) + step) % n];
                open(*next, back_, 0);
                if (back_ == Screen::LOG) {             // the list's highlight follows, for when the card is closed
                    haveSel_ = true; std::memcpy(selMac_, next->mac, 6); selRadio_ = next->radio;
                }
                ui.notice.clear(); noticeUntil_ = 0;
            }
        } else if (k == Key::BACK || k == Key::OK || k == Key::QUIT) {
            screen_ = back_;                            // close the card
        }                                               // any other key: stay on the card
        return true;
    }

    case Screen::HUNT:
        if (offer_) {                                   // the follow question is showing: answer it first
            offer_ = false; ui.huntOffer.clear();
            const Contact* next = store_.find(Radio::BLE, offerMac_);
            if (k == Key::OK && next) {
                open(*next, back_, 0); screen_ = Screen::HUNT;
                huntEma_ = huntSnap_ = next->rssi; huntHeard_ = next->lastMs; huntSnapAt_ = nowMs;
                ui.huntDbm = next->rssi; ui.huntTrend = 0;
            } else {                                    // no: do not offer that one again in this hunt
                std::array<uint8_t, 6> d; std::memcpy(d.data(), offerMac_, 6); declined_.push_back(d);
            }
            return true;
        }
        screen_ = Screen::ALERT; alertUntil_ = 0;       // any key: back to the card
        return true;

    case Screen::INFO:
        screen_ = Screen::ALERT; alertUntil_ = 0;       // any key: back to the card
        return true;

    case Screen::SETTINGS: {
        const auto rowsNow = settingsRows();
        const int n = (int)rowsNow.size();
        const std::string row = rowsNow[setRow_].first;
        if (k == Key::UP) { if (setRow_ > 0) setRow_--; }
        else if (k == Key::DOWN) { if (setRow_ + 1 < n) setRow_++; }
        else if (k == Key::OK || k == Key::LEFT || k == Key::RIGHT) {
            if (row == "ALERTS") cfg_.alerts = !cfg_.alerts;
            else if (row == "SOUND") cfg_.sound = !cfg_.sound;
            else if (row == "SCREEN") cfg_.screenMode = (cfg_.screenMode + 1) % 3;
            else if (row == "QUIET FOR") {              // not saved: it ends by itself
                quietChoice_ = (quietChoice_ + 1) % 4;
                quietUntil_ = QUIET_MIN[quietChoice_] ? nowMs + (uint32_t)QUIET_MIN[quietChoice_] * 60000u : 0;
            }
            else if (row == "ALERT FILTER") cfg_.alertFilter = (cfg_.alertFilter + 1) % 3;
            else if (row == "TYPES") { typeRow_ = 0; screen_ = Screen::TYPES; }
            else if (row == "MY ALERTS") { mineRow_ = 0; screen_ = Screen::MINE; }
            else if (row == "ALERT TIME") cfg_.alertSeconds = cfg_.alertSeconds == 6 ? 15 : cfg_.alertSeconds == 15 ? 0 : 6;
            else if (row == "TRACKERS") cfg_.trackerAlerts = !cfg_.trackerAlerts;
            else if (row == "WI-FI SCAN") { cfg_.wifiSeconds = cfg_.wifiSeconds == 15 ? 60 : cfg_.wifiSeconds == 60 ? 0 : 15; if (hooks_.wifiPeriod) hooks_.wifiPeriod(cfg_.wifiSeconds); }
            else if (row == "UNIGNORE ALL" && k == Key::OK) { store_.clearIgnored(); if (hooks_.saveLists) hooks_.saveLists(); }
            else if (row == "UNWATCH ALL" && k == Key::OK) { store_.clearWatched(); if (hooks_.saveLists) hooks_.saveLists(); }
            if (hooks_.saveSettings) hooks_.saveSettings();
        }
        else if (k == Key::BACK || k == Key::S) screen_ = Screen::HOME;
        return true;
    }

    case Screen::MINE: {                                // the owner's own Wi-Fi names to flag
        if (k == Key::UP) { if (mineRow_ > 0) mineRow_--; }
        else if (k == Key::DOWN) { if (mineRow_ + 1 < (int)ContactStore::MAX_PATTERNS) mineRow_++; }
        else if (k == Key::OK) {
            const auto& p = store_.patterns();
            if (mineRow_ > (int)p.size()) mineRow_ = (int)p.size();                 // new ones fill the first empty slot
            nameBuf_ = mineRow_ < (int)p.size() ? p[mineRow_] : std::string();
            typingPattern_ = true; typeError_.clear(); screen_ = Screen::NAME;
        }
        else if (k == Key::BACK || k == Key::S) screen_ = Screen::SETTINGS;
        return true;
    }

    case Screen::TYPES: {
        const int n = (int)(sizeof FILTERABLE / sizeof FILTERABLE[0]);
        if (k == Key::UP) { if (typeRow_ > 0) typeRow_--; }
        else if (k == Key::DOWN) { if (typeRow_ + 1 < n) typeRow_++; }
        else if (k == Key::OK || k == Key::LEFT || k == Key::RIGHT) {
            cfg_.typesOff ^= 1u << (unsigned)FILTERABLE[typeRow_];
            store_.setTypesOff(cfg_.typesOff);
            if (hooks_.saveSettings) hooks_.saveSettings();
        }
        else if (k == Key::BACK || k == Key::S) screen_ = Screen::SETTINGS;
        return true;
    }
    }
    return true;
}

// Green for the instruments: the boot screen, the radar, the lists, the hunt meter, and the card
// of an ordinary device. Amber for what asks for attention or a decision: an alert card, its info
// page, the settings and their sub-lists, typing, and the exit question. Red is the canvas's own
// business (attacks, spam floods).
Pal::Hue App::hueFor(Screen s, bool flaggedCard, int screenMode) {
    if (screenMode == 1) return Pal::Hue::GREEN_;
    if (screenMode == 2) return Pal::Hue::AMBER;
    switch (s) {
        case Screen::BOOT: case Screen::HOME: case Screen::LOG: case Screen::HUNT: return Pal::Hue::GREEN_;
        case Screen::ALERT: case Screen::INFO: return flaggedCard ? Pal::Hue::AMBER : Pal::Hue::GREEN_;
        default: return Pal::Hue::AMBER;
    }
}

void App::draw(Canvas& c) {
    Pal::setHue(hueFor(screen_, opened() && opened()->type != DetectionType::UNKNOWN, cfg_.screenMode));
    switch (screen_) {
        case Screen::BOOT:  drawBoot(c, ui); break;
        case Screen::HOME:  drawHome(c, ui, store_); break;
        case Screen::LOG:   drawLog(c, ui, rows(), name(list_)); break;
        case Screen::ALERT: drawAlert(c, ui, store_, opened()); break;
        case Screen::HUNT:  drawHunt(c, ui, opened()); break;
        case Screen::INFO:  drawInfo(c, ui, opened()); break;
        case Screen::SETTINGS: drawSettings(c, settingsRows(), setRow_); break;
        case Screen::TYPES: drawSettings(c, typeRows(), typeRow_, "TYPES TO FLAG"); break;
        case Screen::MINE: drawSettings(c, mineRows(), mineRow_, "MY ALERTS"); break;
        case Screen::NAME:
            if (typingPattern_) { drawTextEntry(c, "WI-FI NAME TO FLAG", typeError_.empty() ? "FLAGS ANY NETWORK WHOSE NAME STARTS WITH THIS" : typeError_, nameBuf_,
                                                "ENTER:SAVE   BACKSPACE:DELETE   ESC:CANCEL", "= IS * (ANYTHING).   / IS ? (ANY ONE CHARACTER).",
                                                "CAPITALS AND SMALL LETTERS COUNT AS THE SAME."); break; }
            drawTextEntry(c, "NAME THIS OWNER", opened() ? "ALL BEACONS WITH UUID " + beaconUuid(opened()->beacon).substr(0, 13) + "..." : std::string(), nameBuf_, "ENTER:SAVE   BACKSPACE:DELETE   ESC:CANCEL"); break;
        case Screen::SPAM: drawConfirm(c, "SPAM: " + std::to_string(store_.floodCount()) + " FAKE TAGS", "SOMEONE NEARBY IS FAKING TRACKERS.  ANY KEY", true); break;
        case Screen::CONFIRM_EXIT: drawConfirm(c, "EXIT ATOMWATCH?", exitNote_.empty() ? "OK  EXIT THE APP\nP  POWER OFF\nOTHER KEY  STAY" : exitNote_); break;
        case Screen::POWER_OFF: drawConfirm(c, "SHUTTING DOWN", "WHEN THE SCREEN GOES DARK, SWITCH THE POWER OFF"); break;
    }
}
