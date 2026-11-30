#include "app.h"
#include <cstring>

const char* App::name(Screen s) {
    switch (s) {
        case Screen::BOOT: return "BOOT"; case Screen::HOME: return "HOME"; case Screen::LOG: return "LOG";
        case Screen::ALERT: return "CARD"; case Screen::HUNT: return "HUNT"; case Screen::INFO: return "INFO";
        case Screen::SETTINGS: return "SETTINGS"; default: return "CONFIRM_EXIT";
    }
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
}

void App::tick(uint32_t nowMs) {
    ui.nowMs = nowMs;
    if (screen_ == Screen::ALERT && alertUntil_ && nowMs >= alertUntil_) { screen_ = back_; alertUntil_ = 0; }
    if (noticeUntil_ && nowMs >= noticeUntil_) { ui.notice.clear(); noticeUntil_ = 0; }
    // A card, hunt or info page whose device is gone or has been ignored closes itself.
    if ((screen_ == Screen::ALERT || screen_ == Screen::HUNT || screen_ == Screen::INFO) && (!opened() || opened()->ignored)) {
        haveOpened_ = false; alertUntil_ = 0; screen_ = back_;
    }
    if (screen_ == Screen::HUNT) if (const Contact* k = opened()) {
        if (k->lastMs != huntHeard_) { huntHeard_ = k->lastMs; huntEma_ = 0.6 * huntEma_ + 0.4 * k->rssi; }
        if (nowMs - huntSnapAt_ >= 2000) {
            ui.huntTrend = huntEma_ - huntSnap_ > 2 ? 1 : huntEma_ - huntSnap_ < -2 ? -1 : 0;
            huntSnap_ = huntEma_; huntSnapAt_ = nowMs;
        }
        ui.huntDbm = (int)(huntEma_ - 0.5);
    }
    const int rows = (int)store_.flagged().size();
    if (ui.selected >= rows) ui.selected = rows > 0 ? rows - 1 : 0;
    if (ui.selected < ui.logTop) ui.logTop = ui.selected;               // keep the highlighted row on screen
    if (ui.selected > ui.logTop + 5) ui.logTop = ui.selected - 5;
    if (ui.logTop > 0 && ui.logTop + 6 > rows) ui.logTop = rows > 6 ? rows - 6 : 0;
}

bool App::key(Key k, uint32_t nowMs) {
    if (k == Key::NONE) return true;
    const int rows = (int)store_.flagged().size();
    switch (screen_) {
    case Screen::BOOT:                                  // any key leaves the boot screen
        screen_ = Screen::HOME;
        if (pending_) {                                 // show what turned up while it was waiting
            pending_ = false;
            if (const Contact* p = store_.find(pendingRadio_, pendingMac_)) if (!p->ignored) open(*p, Screen::HOME, alertEnd(nowMs));
        }
        return true;

    case Screen::HOME:
        if (k == Key::L) screen_ = Screen::LOG;
        else if (k == Key::OK) { if (const Contact* last = store_.latestFlagged()) open(*last, Screen::HOME, 0); }   // newest contact's card
        else if (k == Key::S) { setRow_ = 0; screen_ = Screen::SETTINGS; }
        else if (k == Key::BACK || k == Key::QUIT) screen_ = Screen::CONFIRM_EXIT;      // leaving the app asks first
        return true;

    case Screen::CONFIRM_EXIT:
        if (k == Key::OK) return false;
        screen_ = Screen::HOME;
        return true;

    case Screen::LOG:
        if (k == Key::UP) { if (ui.selected > 0) ui.selected--; }
        else if (k == Key::DOWN) { if (ui.selected + 1 < rows) ui.selected++; }
        else if (k == Key::OK) { if (rows > 0) open(*store_.flagged()[ui.selected], Screen::LOG, 0); }   // opened by hand: stays until a key
        else if (k == Key::BACK || k == Key::L) screen_ = Screen::HOME;
        return true;

    case Screen::ALERT: {
        const Contact* cur = opened();
        alertUntil_ = 0;                                // touched: it stays until the owner leaves it
        if (cur && k == Key::H) {
            huntEma_ = huntSnap_ = cur->rssi; huntHeard_ = cur->lastMs; huntSnapAt_ = nowMs;
            ui.huntDbm = cur->rssi; ui.huntTrend = 0; screen_ = Screen::HUNT;
        } else if (cur && k == Key::M) {
            screen_ = Screen::INFO;
        } else if (cur && k == Key::W) {
            const bool on = !cur->watched;
            store_.setWatched(openedRadio_, openedMac_, on, std::string(shortKind(cur->type)) + " " + cur->label);
            if (hooks_.saveLists) hooks_.saveLists();
            ui.notice = on ? "WATCHING" : "WATCH OFF"; noticeUntil_ = nowMs + 1500;
        } else if (cur && k == Key::I) {
            store_.setIgnored(openedRadio_, openedMac_, true, std::string(shortKind(cur->type)) + " " + cur->label);
            store_.setWatched(openedRadio_, openedMac_, false);
            if (hooks_.saveLists) hooks_.saveLists();
            haveOpened_ = false; screen_ = back_;       // it leaves the log and will not alert again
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
            else if (setRow_ == 1) cfg_.alertSeconds = cfg_.alertSeconds == 6 ? 15 : cfg_.alertSeconds == 15 ? 0 : 6;
            else if (setRow_ == 2) cfg_.trackerAlerts = !cfg_.trackerAlerts;
            else if (setRow_ == 3) { cfg_.wifiSeconds = cfg_.wifiSeconds == 15 ? 60 : cfg_.wifiSeconds == 60 ? 0 : 15; if (hooks_.wifiPeriod) hooks_.wifiPeriod(cfg_.wifiSeconds); }
            else if (setRow_ == 4 && k == Key::OK) { store_.clearIgnored(); if (hooks_.saveLists) hooks_.saveLists(); }
            else if (setRow_ == 5 && k == Key::OK) { store_.clearWatched(); if (hooks_.saveLists) hooks_.saveLists(); }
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
        case Screen::LOG:   drawLog(c, ui, store_); break;
        case Screen::ALERT: drawAlert(c, ui, store_, opened()); break;
        case Screen::HUNT:  drawHunt(c, ui, opened()); break;
        case Screen::INFO:  drawInfo(c, ui, opened()); break;
        case Screen::SETTINGS: drawSettings(c, settingsRows(), setRow_); break;
        case Screen::CONFIRM_EXIT: drawConfirm(c, "EXIT ATOMWATCH?", "OK: EXIT      ANY OTHER KEY: STAY"); break;
    }
}
