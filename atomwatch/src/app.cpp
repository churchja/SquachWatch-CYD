#include "app.h"
#include <algorithm>
#include <cstring>

const char* App::name(Screen s) {
    switch (s) {
        case Screen::BOOT: return "BOOT"; case Screen::HOME: return "HOME"; case Screen::LOG: return "LOG";
        case Screen::ALERT: return "CARD"; case Screen::HUNT: return "HUNT"; case Screen::INFO: return "INFO";
        case Screen::SETTINGS: return "SETTINGS"; default: return "CONFIRM_EXIT";
    }
}

const char* App::name(List l) {
    switch (l) {
        case List::FLAGGED: return "FLAGGED"; case List::ALL: return "ALL DEVICES"; case List::WIFI: return "WI-FI";
        case List::BLUETOOTH: return "BLUETOOTH"; default: return "IGNORED";
    }
}

std::vector<const Contact*> App::rows() const {
    if (list_ == List::FLAGGED) return store_.flagged();
    std::vector<const Contact*> out;
    for (const Contact& c : store_.all()) {
        if (c.ignored != (list_ == List::IGNORED)) continue;
        if (list_ == List::WIFI && c.radio != Radio::WIFI) continue;
        if (list_ == List::BLUETOOTH && c.radio != Radio::BLE) continue;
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

void App::showList(List l) { list_ = l; ui.selected = 0; ui.logTop = 0; haveSel_ = false; screen_ = Screen::LOG; }

void App::follow(const std::vector<const Contact*>& r) {
    haveSel_ = ui.selected >= 0 && ui.selected < (int)r.size();
    if (haveSel_) { std::memcpy(selMac_, r[ui.selected]->mac, 6); selRadio_ = r[ui.selected]->radio; }
}

static bool isTracker(DetectionType t) {
    return t == DetectionType::AIRTAG || t == DetectionType::TILE || t == DetectionType::SAMSUNG_TAG || t == DetectionType::GOOGLE_TAG;
}

void App::open(const Contact& k, Screen back, uint32_t untilMs) {
    std::memcpy(openedMac_, k.mac, 6); openedRadio_ = k.radio; haveOpened_ = true;
    back_ = back; screen_ = Screen::ALERT; alertUntil_ = untilMs;
}

std::vector<std::pair<std::string, std::string>> App::settingsRows() const {
    return {
        {"ALERTS", cfg_.alerts ? "ON" : "OFF"},
        {"SOUND", cfg_.sound ? "ON" : "OFF"},
        {"ALERT TIME", cfg_.alertSeconds == 0 ? "UNTIL KEY" : std::to_string(cfg_.alertSeconds) + " S"},
        {"TRACKERS", cfg_.trackerAlerts ? "ALERT" : "LOG ONLY"},
        {"WI-FI SCAN", cfg_.wifiSeconds == 0 ? "OFF" : std::to_string(cfg_.wifiSeconds) + " S"},
        {"UNIGNORE ALL", std::to_string(store_.ignoredMarks().size())},
        {"UNWATCH ALL", std::to_string(store_.watchedMarks().size())},
    };
}

void App::heard(const Observation& o, uint32_t nowMs) {
    const Heard h = store_.ingest(o);
    if (h == Heard::NOTHING) return;
    const Contact* k = store_.find(o.radio, o.mac);
    if (!k) return;
    if (hooks_.flagged) hooks_.flagged(*k, h);
    if (!cfg_.alerts) return;                                           // quiet: it is in the log
    if (isTracker(k->type) && !cfg_.trackerAlerts && h == Heard::NEW_FLAGGED) return;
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
bool App::key(Key k, uint32_t nowMs) {
    if (k == Key::NONE) return true;
    const Screen was = screen_; const int row = ui.selected, srow = setRow_; const bool hadOpen = haveOpened_;
    uint8_t mac[6]; std::memcpy(mac, openedMac_, 6);
    const bool stay = press(k, nowMs);
    if (screen_ == Screen::HUNT && was != Screen::HUNT) nextTick_ = nowMs;
    if (screen_ != was) { if (was != Screen::BOOT) sfx(Sfx::CLACK); }
    else if (row != ui.selected || srow != setRow_ || hadOpen != haveOpened_ || std::memcmp(mac, openedMac_, 6) != 0
             || (was == Screen::SETTINGS && (k == Key::OK || k == Key::LEFT || k == Key::RIGHT))
             || (was == Screen::ALERT && (k == Key::W || k == Key::I))) sfx(Sfx::CLICK);
    return stay;
}

bool App::press(Key k, uint32_t nowMs) {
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
        else if (k == Key::D) showList(List::WIFI);     // scan view: every network, then every Bluetooth device
        else if (k == Key::OK) {                        // newest contact's card; with nothing flagged, every device heard
            if (const Contact* last = store_.latestFlagged()) open(*last, Screen::HOME, 0);
            else showList(List::ALL);
        }
        else if (k == Key::S) { setRow_ = 0; screen_ = Screen::SETTINGS; }
        else if (k == Key::BACK || k == Key::QUIT) screen_ = Screen::CONFIRM_EXIT;      // leaving the app asks first
        return true;

    case Screen::CONFIRM_EXIT:
        if (k == Key::OK) return false;
        screen_ = Screen::HOME;
        return true;

    case Screen::LOG:
        if (k == Key::UP) { if (ui.selected > 0) ui.selected--; follow(r); }
        else if (k == Key::DOWN) { if (ui.selected + 1 < rows) ui.selected++; follow(r); }
        else if (k == Key::RIGHT) showList((List)(((int)list_ + 1) % 5));
        else if (k == Key::LEFT) showList((List)(((int)list_ + 4) % 5));
        else if (k == Key::OK) { if (ui.selected < rows) open(*r[ui.selected], Screen::LOG, 0); }   // opened by hand: stays until a key
        else if (k == Key::BACK || k == Key::L || k == Key::D) screen_ = Screen::HOME;
        return true;

    case Screen::ALERT: {
        const Contact* cur = opened();
        alertUntil_ = 0;                                // touched: it stays until the owner leaves it
        if (cur && k == Key::H) {
            huntEma_ = huntSnap_ = cur->rssi; huntHeard_ = cur->lastMs; huntSnapAt_ = nowMs;
            ui.huntDbm = cur->rssi; ui.huntTrend = 0; screen_ = Screen::HUNT;
        } else if (cur && k == Key::M) {
            screen_ = Screen::INFO;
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

    case Screen::HUNT: case Screen::INFO:
        screen_ = Screen::ALERT; alertUntil_ = 0;       // any key: back to the card
        return true;

    case Screen::SETTINGS: {
        const int n = (int)settingsRows().size();
        if (k == Key::UP) { if (setRow_ > 0) setRow_--; }
        else if (k == Key::DOWN) { if (setRow_ + 1 < n) setRow_++; }
        else if (k == Key::OK || k == Key::LEFT || k == Key::RIGHT) {
            if (setRow_ == 0) cfg_.alerts = !cfg_.alerts;
            else if (setRow_ == 1) cfg_.sound = !cfg_.sound;
            else if (setRow_ == 2) cfg_.alertSeconds = cfg_.alertSeconds == 6 ? 15 : cfg_.alertSeconds == 15 ? 0 : 6;
            else if (setRow_ == 3) cfg_.trackerAlerts = !cfg_.trackerAlerts;
            else if (setRow_ == 4) { cfg_.wifiSeconds = cfg_.wifiSeconds == 15 ? 60 : cfg_.wifiSeconds == 60 ? 0 : 15; if (hooks_.wifiPeriod) hooks_.wifiPeriod(cfg_.wifiSeconds); }
            else if (setRow_ == 5 && k == Key::OK) { store_.clearIgnored(); if (hooks_.saveLists) hooks_.saveLists(); }
            else if (setRow_ == 6 && k == Key::OK) { store_.clearWatched(); if (hooks_.saveLists) hooks_.saveLists(); }
            if (hooks_.saveSettings) hooks_.saveSettings();
        }
        else if (k == Key::BACK || k == Key::S) screen_ = Screen::HOME;
        return true;
    }
    }
    return true;
}

void App::draw(Canvas& c) {
    switch (screen_) {
        case Screen::BOOT:  drawBoot(c, ui); break;
        case Screen::HOME:  drawHome(c, ui, store_); break;
        case Screen::LOG:   drawLog(c, ui, rows(), name(list_)); break;
        case Screen::ALERT: drawAlert(c, ui, store_, opened()); break;
        case Screen::HUNT:  drawHunt(c, ui, opened()); break;
        case Screen::INFO:  drawInfo(c, ui, opened()); break;
        case Screen::SETTINGS: drawSettings(c, settingsRows(), setRow_); break;
        case Screen::CONFIRM_EXIT: drawConfirm(c, "EXIT ATOMWATCH?", "OK: EXIT      ANY OTHER KEY: STAY"); break;
    }
}
