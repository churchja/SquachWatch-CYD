// ATOMWATCH - which screen is showing and what each key does.
// Kept apart from the radios, the display and the clock so the whole flow can
// be driven by a script and checked (see `atomwatch flowtest`).
// New code for this fork (GPL-3.0-or-later).
#pragma once
#include <array>
#include <functional>
#include <vector>
#include <string>
#include "canvas.h"
#include "device.h"
#include "lists.h"
#include "model.h"
#include "sound.h"
#include "ui.h"

class App {
public:
    enum class Screen { BOOT, HOME, LOG, ALERT, HUNT, INFO, SETTINGS, TYPES, MINE, SPAM, NAME, CONFIRM_EXIT, POWER_OFF };
    // The list screen shows one of six lists; left and right step between them.
    enum class List { FLAGGED, ALL, WIFI, BLUETOOTH, BEACONS, IGNORED };

    // What the app asks of the outside world. Any may be left empty.
    struct Hooks {
        std::function<void()> saveLists;                       // the ignore or watch list changed
        std::function<void()> saveSettings;                    // a setting changed
        std::function<void(int)> wifiPeriod;                   // the Wi-Fi scan interval changed
        std::function<void(const Contact&, Heard)> flagged;    // something for the log file
        std::function<bool(const Contact&)> ring;              // start asking a tracker to play its sound; false if it cannot start
        std::function<bool()> powerOff;                        // shut the whole device down cleanly; false if it could not be asked
        std::function<void(Sfx)> sound;                        // make a noise
    };

    App(ContactStore& store, Settings& cfg, Hooks hooks) : store_(store), cfg_(cfg), hooks_(hooks) { settingsLoaded(); }
    void settingsLoaded() { store_.setTypesOff(cfg_.typesOff); }
    // The hue a screen is drawn in. `flaggedCard`: an alert card for a flagged device.
    static Pal::Hue hueFor(Screen s, bool flaggedCard, int screenMode);      // call after reading settings from disk

    void heard(const Observation& o, uint32_t nowMs);   // one observation from a radio or a recording
    void tick(uint32_t nowMs);                          // once a frame, before drawing
    // `typed` is the character on the key, for the one screen that takes typing (see Keyboard::lastChar).
    bool key(Key k, uint32_t nowMs, char typed = 0);
    //                  // returns false when the owner has chosen to leave
    void draw(Canvas& c);
    // How a RING ended. `title` is a few words for the card.
    void ringEnded(const char* title, uint32_t nowMs) { ringing_ = false; ui.notice = title; noticeUntil_ = nowMs + 5000; }
    static bool canRing(DetectionType t) { return t == DetectionType::AIRTAG || t == DetectionType::SAMSUNG_TAG || t == DetectionType::GOOGLE_TAG || t == DetectionType::TILE; }

    Screen screen() const { return screen_; }
    static const char* name(Screen s);
    List list() const { return list_; }
    static const char* name(List l);
    UiCtx ui;                                           // the caller sets status, battery and clock

private:
    const Contact* opened() const { return haveOpened_ ? store_.find(openedRadio_, openedMac_) : nullptr; }
    void open(const Contact& k, Screen back, uint32_t untilMs);
    bool press(Key k, uint32_t nowMs, char typed);                  // what the key does; key() adds the sound
    std::vector<const Contact*> liveRows() const;       // the list in its live order, strongest first
    // Once the highlight leaves the top row the list is held: rows keep their places (their figures
    // still update) and newly heard devices join at the bottom, so the row being reached for does not
    // move. Back on the top row, it is live again.
    std::vector<std::pair<Radio, std::array<uint8_t, 6>>> held_;
    void hold(const std::vector<const Contact*>& r);
    std::vector<const Contact*> rows() const;           // what the showing list holds, in order
    void showList(List l);
    std::vector<const Contact*> cardRows() const;       // the devices the open card can step through
    void follow(const std::vector<const Contact*>& r);  // remember which device the highlight is on
    std::vector<std::pair<std::string, std::string>> settingsRows() const;
    std::vector<std::pair<std::string, std::string>> typeRows() const;
    bool mayAlert(const Contact& k, Heard h, uint32_t nowMs) const;
    uint32_t alertEnd(uint32_t nowMs) const { return cfg_.alertSeconds ? nowMs + (uint32_t)cfg_.alertSeconds * 1000u : 0; }

    ContactStore& store_; Settings& cfg_; Hooks hooks_;
    Screen screen_ = Screen::BOOT, back_ = Screen::HOME;
    bool haveOpened_ = false; uint8_t openedMac_[6] = {0}; Radio openedRadio_ = Radio::BLE;
    bool pending_ = false; uint8_t pendingMac_[6] = {0}; Radio pendingRadio_ = Radio::BLE;   // an alert held back during boot
    uint32_t alertUntil_ = 0, noticeUntil_ = 0;         // alertUntil_ 0: the card stays until a key
    double huntEma_ = 0, huntSnap_ = 0; uint32_t huntHeard_ = 0, huntSnapAt_ = 0;
    int setRow_ = 0, typeRow_ = 0;
    bool ringing_ = false;
    std::string exitNote_;                              // a line on the exit question, when shutting down could not be started
    int mineRow_ = 0; bool typingPattern_ = false; std::string typeError_;   // MY ALERTS: the slot being edited
    std::vector<std::pair<std::string, std::string>> mineRows() const;
    std::string nameBuf_;                               // the name being typed for a beacon's owner
    uint32_t quietUntil_ = 0; int quietChoice_ = 0;    // QUIET FOR: every alert held off until this time
    // Hunting a phone: when it goes quiet and a device of the same kind appears, offer to follow that one.
    // Hunt screen only, always asked, never applied to the watch list or the log.
    static constexpr uint32_t FOLLOW_QUIET_MS = 20000;
    bool offer_ = false; uint8_t offerMac_[6] = {0};
    std::vector<std::array<uint8_t, 6>> declined_;      // successors already turned down in this hunt
    const Contact* successor(const Contact& gone) const;
    uint32_t nextTick_ = 0;                             // hunt screen: when the next Geiger tick is due
    void sfx(Sfx s) { if (cfg_.sound && hooks_.sound) hooks_.sound(s); }
    List list_ = List::FLAGGED;
    bool haveSel_ = false; uint8_t selMac_[6] = {0}; Radio selRadio_ = Radio::BLE;   // the highlighted device, so it stays put as the list reorders
};
