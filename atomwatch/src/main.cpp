// ATOMWATCH command line. New code for this fork (GPL-3.0-or-later).
//   atomwatch classify --replay FILE
//   atomwatch render boot|home|log|alert|hunt|info|settings|confirm --replay FILE --out FILE.png [--select N]
//   atomwatch run --live | --replay FILE [--fb /dev/fb_lcd] [--geometry WxHxBPP] [--keys /dev/input/eventN] [--frames N]
//   atomwatch scan [--seconds N]          print what the Bluetooth scanner hears
//   atomwatch selftest                    decode a built-in HCI packet
//   atomwatch iwparse FILE                classify a saved `iw scan -u` listing
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <string>
#include <ctime>
#include "ble.h"
#include "canvas.h"
#include "device.h"
#include "lists.h"
#include "model.h"
#include "replay.h"
#include "ui.h"
#include "wifi.h"
#include "signatures.h"

static int usage() {
    std::fprintf(stderr,
        "usage: atomwatch classify --replay FILE\n"
        "       atomwatch render boot|home|log|alert|hunt|info|settings|confirm --replay FILE --out FILE.png [--select N]\n"
        "       atomwatch run --live | --replay FILE [--fb /dev/fb_lcd] [--geometry WxHxBPP] [--keys DEV] [--frames N]\n"
        "       atomwatch scan [--seconds N]\n"
        "       atomwatch selftest\n"
        "       atomwatch iwparse FILE\n"
        "       atomwatch marks | forget          list, or clear, the saved ignore and watch lists\n");
    return 2;
}

static volatile sig_atomic_t stopping = 0;
static void onSignal(int) { stopping = 1; }

static uint32_t monoMs() {
    timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000ull + t.tv_nsec / 1000000);
}
static int batteryPercent() {                 // best effort: the fuel gauge, if the kernel exposes one
    for (const char* p : {"/sys/class/power_supply/bq27220-0/capacity", "/sys/class/power_supply/battery/capacity",
                          "/sys/class/power_supply/BAT0/capacity"}) {
        if (FILE* f = std::fopen(p, "r")) { int v = -1; const int n = std::fscanf(f, "%d", &v); std::fclose(f); if (n == 1) return v; }
    }
    return -1;
}

// The on-device loop. With a replay, observations arrive in real time so the counts
// climb as you watch. With live = true they come from the Bluetooth scanner.
static int runDevice(const std::vector<Observation>& obs, bool live, const std::string& fbPath, const std::string& geometry,
                     const std::string& keyPath, int maxFrames) {
    Framebuffer fb; Keyboard kb; BleScanner ble; WifiScanner wifi; std::string err;
    if (!fb.open(fbPath, geometry, err)) { std::fprintf(stderr, "atomwatch: %s\n", err.c_str()); return 1; }
    std::fprintf(stderr, "atomwatch: screen %s: %s\n", fbPath.c_str(), fb.describe().c_str());
    std::fprintf(stderr, "atomwatch: backlight: %s\n", backlightOn().c_str());
    const bool keys = kb.open(keyPath, err);
    if (keys) std::fprintf(stderr, "atomwatch: keys %s\n", kb.path().c_str());
    else std::fprintf(stderr, "atomwatch: no keyboard (%s); showing screens only\n", err.c_str());
    std::string radios = "LISTENING";
    if (live) {
        // A radio that will not start is reported on the screen; the app carries on with the other.
        const bool bt = ble.open(0, err);
        if (!bt) std::fprintf(stderr, "atomwatch: Bluetooth: %s\n", err.c_str());
        else {
            if (ble.switchedOn()) std::fprintf(stderr, "atomwatch: Bluetooth was switched off; switched it on\n");
            std::fprintf(stderr, "atomwatch: Bluetooth scanning on hci0 (passive)\n");
        }
        const bool wf = wifi.open("", 15, err);
        if (wf) std::fprintf(stderr, "atomwatch: Wi-Fi scanning on %s every 15 s\n", wifi.iface().c_str());
        else std::fprintf(stderr, "atomwatch: no Wi-Fi scanning (%s)\n", err.c_str());
        radios = std::string("BLUETOOTH ") + (bt ? "ON" : "OFF") + "   WI-FI " + (wf ? "ON" : "OFF");
    }
    std::signal(SIGINT, onSignal); std::signal(SIGTERM, onSignal);

    enum class Screen { BOOT, HOME, LOG, ALERT, HUNT, INFO, SETTINGS, CONFIRM_EXIT } screen = Screen::BOOT, back = Screen::HOME;
    ContactStore store; UiCtx ui; Canvas c;
    ui.status = radios;
    if (live) ui.battery = -1;                       // unknown until the fuel gauge answers; never show a made-up figure

    // Kept between runs, live mode only: the ignore and watch lists and a log of flagged contacts.
    std::string marksPath, logPath, settingsPath;
    Settings cfg; int setRow = 0;
    if (live) {
        const std::string dir = dataDir();
        if (dir.empty()) std::fprintf(stderr, "atomwatch: no home directory to save to; lists and log are off\n");
        else {
            marksPath = dir + "/marks.txt"; logPath = dir + "/log.csv"; settingsPath = dir + "/settings.txt";
            loadMarks(store, marksPath);
            loadSettings(cfg, settingsPath);
            wifi.setPeriod(cfg.wifiSeconds);
            std::fprintf(stderr, "atomwatch: %u ignored, %u watched; saving to %s\n",
                         (unsigned)store.ignoredMarks().size(), (unsigned)store.watchedMarks().size(), dir.c_str());
        }
    }
    auto saveLists = [&] { if (!marksPath.empty() && !saveMarks(store, marksPath)) std::fprintf(stderr, "atomwatch: could not save %s\n", marksPath.c_str()); };

    auto saveCfg = [&] { if (!settingsPath.empty() && !saveSettings(cfg, settingsPath)) std::fprintf(stderr, "atomwatch: could not save %s\n", settingsPath.c_str()); };
    auto isTracker = [](DetectionType t) { return t == DetectionType::AIRTAG || t == DetectionType::TILE ||
                                                  t == DetectionType::SAMSUNG_TAG || t == DetectionType::GOOGLE_TAG; };
    auto settingsRows = [&] {
        std::vector<std::pair<std::string, std::string>> r;
        r.push_back({"ALERTS", cfg.alerts ? "ON" : "OFF"});
        r.push_back({"ALERT TIME", cfg.alertSeconds == 0 ? "UNTIL KEY" : std::to_string(cfg.alertSeconds) + " S"});
        r.push_back({"TRACKERS", cfg.trackerAlerts ? "ALERT" : "LOG ONLY"});
        r.push_back({"WI-FI SCAN", cfg.wifiSeconds == 0 ? "OFF" : std::to_string(cfg.wifiSeconds) + " S"});
        r.push_back({"UNIGNORE ALL", std::to_string(store.ignoredMarks().size())});
        r.push_back({"UNWATCH ALL", std::to_string(store.watchedMarks().size())});
        return r;
    };
    bool pending = false; uint8_t pendingMac[6] = {0}; Radio pendingRadio = Radio::BLE;   // an alert held back during the boot screen

    size_t next = 0;
    bool haveOpened = false; uint8_t openedMac[6] = {0}; Radio openedRadio = Radio::BLE;
    auto opened = [&]() -> const Contact* { return haveOpened ? store.find(openedRadio, openedMac) : nullptr; };
    uint32_t alertUntil = 0, noticeUntil = 0;
    double huntEma = 0, huntSnap = 0; uint32_t huntHeard = 0, huntSnapAt = 0;
    const int frameMs = 200;
    const uint32_t t0 = monoMs();
    if (live) { const time_t now = time(nullptr); tm lt; localtime_r(&now, &lt); ui.clockMin = lt.tm_hour * 60 + lt.tm_min; }
    std::vector<Observation> heard;
    for (int frame = 0; !stopping && (maxFrames <= 0 || frame < maxFrames); frame++) {
        ui.nowMs = live ? monoMs() - t0 : (uint32_t)frame * frameMs;
        heard.clear();
        if (live) { ble.drain(ui.nowMs, heard); wifi.drain(ui.nowMs, heard); }
        else while (next < obs.size() && obs[next].tMs <= ui.nowMs) heard.push_back(obs[next++]);
        for (const Observation& o : heard) {
            const Heard h = store.ingest(o);
            if (h == Heard::NOTHING) continue;
            if (!logPath.empty()) if (const Contact* k = store.find(o.radio, o.mac)) appendLog(logPath, *k, time(nullptr), h == Heard::NEW_FLAGGED ? "new" : "back");
            const Contact* nk = store.find(o.radio, o.mac);
            if (!cfg.alerts) continue;                                          // quiet: it is in the log
            if (nk && isTracker(nk->type) && !cfg.trackerAlerts && h == Heard::NEW_FLAGGED) continue;
            // The boot screen waits for a key. Hold the alert until you are past it.
            if (screen == Screen::BOOT) { pending = true; std::memcpy(pendingMac, o.mac, 6); pendingRadio = o.radio; continue; }
            if (screen != Screen::HOME && screen != Screen::LOG && screen != Screen::ALERT) continue;   // never pull you off a hunt, a card or settings
            if (screen == Screen::ALERT && (alertUntil == 0 || ui.nowMs < alertUntil)) continue;   // one alert at a time
            // a new flagged contact, or a watched one coming back: take over the screen for a while
            if (screen != Screen::ALERT) back = screen;
            std::memcpy(openedMac, o.mac, 6); openedRadio = o.radio; haveOpened = true;
            screen = Screen::ALERT; alertUntil = cfg.alertSeconds ? ui.nowMs + (uint32_t)cfg.alertSeconds * 1000u : 0;
        }
        if (frame % 25 == 0) {
            if (live) store.prune(ui.nowMs, 120000);                            // forget ordinary devices after 2 minutes
            const int b = batteryPercent(); if (b >= 0) ui.battery = b;
        }
        if (screen == Screen::ALERT && alertUntil && ui.nowMs >= alertUntil) { screen = back; alertUntil = 0; }
        if (noticeUntil && ui.nowMs >= noticeUntil) { ui.notice.clear(); noticeUntil = 0; }
        if (screen == Screen::HUNT) if (const Contact* k = opened()) {
            if (k->lastMs != huntHeard) { huntHeard = k->lastMs; huntEma = 0.6 * huntEma + 0.4 * k->rssi; }
            if (ui.nowMs - huntSnapAt >= 2000) {
                ui.huntTrend = huntEma - huntSnap > 2 ? 1 : huntEma - huntSnap < -2 ? -1 : 0;
                huntSnap = huntEma; huntSnapAt = ui.nowMs;
            }
            ui.huntDbm = (int)(huntEma - 0.5);
        }
        const int rows = (int)store.flagged().size();
        if (ui.selected >= rows) ui.selected = rows > 0 ? rows - 1 : 0;
        switch (screen) {
            case Screen::BOOT:  drawBoot(c, ui); break;
            case Screen::HOME:  drawHome(c, ui, store); break;
            case Screen::LOG:   drawLog(c, ui, store); break;
            case Screen::ALERT: drawAlert(c, ui, store, opened()); break;
            case Screen::HUNT:  drawHunt(c, ui, opened()); break;
            case Screen::INFO:  drawInfo(c, ui, opened()); break;
            case Screen::SETTINGS: drawSettings(c, settingsRows(), setRow); break;
            case Screen::CONFIRM_EXIT: drawConfirm(c, "EXIT ATOMWATCH?", "OK: EXIT      ANY OTHER KEY: STAY"); break;
        }
        fb.show(c);
        const Key k = keys ? kb.poll(frameMs) : (usleep(frameMs * 1000), Key::NONE);
        if (k == Key::NONE) { if (!keys && frame == 15 && screen == Screen::BOOT) screen = Screen::HOME; continue; }
        if (screen == Screen::BOOT) {                       // any key leaves the boot screen
            screen = Screen::HOME;
            if (pending) {                                  // show what turned up while it was waiting
                pending = false; back = Screen::HOME;
                std::memcpy(openedMac, pendingMac, 6); openedRadio = pendingRadio; haveOpened = true;
                screen = Screen::ALERT; alertUntil = cfg.alertSeconds ? ui.nowMs + (uint32_t)cfg.alertSeconds * 1000u : 0;
            }
            continue;
        }
        if (screen == Screen::CONFIRM_EXIT) { if (k == Key::OK) break; screen = Screen::HOME; continue; }
        if (screen == Screen::SETTINGS) {
            const int n = (int)settingsRows().size();
            if (k == Key::UP && setRow > 0) setRow--;
            else if (k == Key::DOWN && setRow + 1 < n) setRow++;
            else if (k == Key::OK || k == Key::LEFT || k == Key::RIGHT) {
                if (setRow == 0) cfg.alerts = !cfg.alerts;
                else if (setRow == 1) cfg.alertSeconds = cfg.alertSeconds == 6 ? 15 : cfg.alertSeconds == 15 ? 0 : 6;
                else if (setRow == 2) cfg.trackerAlerts = !cfg.trackerAlerts;
                else if (setRow == 3) { cfg.wifiSeconds = cfg.wifiSeconds == 15 ? 60 : cfg.wifiSeconds == 60 ? 0 : 15; wifi.setPeriod(cfg.wifiSeconds); }
                else if (setRow == 4 && k == Key::OK) { store.clearIgnored(); saveLists(); }
                else if (setRow == 5 && k == Key::OK) { store.clearWatched(); saveLists(); }
                saveCfg();
            }
            else if (k == Key::BACK || k == Key::S) screen = Screen::HOME;
            continue;
        }
        if (screen == Screen::HOME) {
            if (k == Key::L) screen = Screen::LOG;
            else if (k == Key::S) { setRow = 0; screen = Screen::SETTINGS; }
            else if (k == Key::BACK || k == Key::QUIT) screen = Screen::CONFIRM_EXIT;   // leaving the app asks first
        } else if (screen == Screen::LOG) {
            if (k == Key::UP && ui.selected > 0) ui.selected--;
            else if (k == Key::DOWN && ui.selected + 1 < rows && ui.selected < 5) ui.selected++;
            else if (k == Key::OK && rows > 0) {
                const Contact* k2 = store.flagged()[ui.selected];
                std::memcpy(openedMac, k2->mac, 6); openedRadio = k2->radio; haveOpened = true;
                back = Screen::LOG; screen = Screen::ALERT; alertUntil = 0;       // opened by hand: stays until a key
            }
            else if (k == Key::BACK || k == Key::L || k == Key::S) screen = Screen::HOME;
        } else if (screen == Screen::ALERT) {
            const Contact* cur = opened();
            alertUntil = 0;                                 // you touched it: it stays until you leave
            if (cur && k == Key::H) {
                huntEma = huntSnap = cur->rssi; huntHeard = cur->lastMs; huntSnapAt = ui.nowMs;
                ui.huntDbm = cur->rssi; ui.huntTrend = 0; screen = Screen::HUNT;
            } else if (cur && k == Key::M) {
                screen = Screen::INFO;
            } else if (cur && k == Key::W) {
                const bool on = !cur->watched;
                store.setWatched(openedRadio, openedMac, on, std::string(shortKind(cur->type)) + " " + cur->label);
                saveLists();
                ui.notice = on ? "WATCHING" : "WATCH OFF"; noticeUntil = ui.nowMs + 1500;
            } else if (cur && k == Key::I) {
                store.setIgnored(openedRadio, openedMac, true, std::string(shortKind(cur->type)) + " " + cur->label);
                store.setWatched(openedRadio, openedMac, false);
                saveLists();
                haveOpened = false; screen = back;          // it leaves the log and will not alert again
            } else {
                screen = back;
            }
        } else if (screen == Screen::HUNT || screen == Screen::INFO) {
            screen = Screen::ALERT;                         // any key: back to the card
        }
    }
    if (maxFrames <= 0) { Canvas blank; blank.clear(Rgb{0, 0, 0}); fb.show(blank); }   // leave the screen dark on exit
    return 0;
}

static void printContact(const Contact& k) {
    std::printf("%-4s %s %-11s %-9s %-5s seen=%u rssi=%d %s\n", k.radio == Radio::BLE ? "BLE" : "WIFI",
                macStr(k.mac).c_str(), detectionTypeName(k.type), shortKind(k.type),
                k.type == DetectionType::UNKNOWN ? "-" :
                k.conf == Confidence::HIGH_CONF ? "HIGH" : k.conf == Confidence::MED_CONF ? "MED" : "LOW",
                k.seen, (int)k.rssi, k.label.c_str());
}

// Listen for a while and print a summary. No screen, no keyboard: a radio check.
static int runScan(int seconds) {
    BleScanner ble; std::string err;
    if (!ble.open(0, err)) { std::fprintf(stderr, "atomwatch: Bluetooth: %s\n", err.c_str()); return 1; }
    if (ble.switchedOn()) std::fprintf(stderr, "atomwatch: Bluetooth was switched off; switched it on\n");
    std::signal(SIGINT, onSignal); std::signal(SIGTERM, onSignal);
    ContactStore store; std::vector<Observation> heard; unsigned long adverts = 0;
    WifiScanner wifi;
    if (wifi.open("", 10, err)) std::fprintf(stderr, "atomwatch: Wi-Fi scanning on %s\n", wifi.iface().c_str());
    else std::fprintf(stderr, "atomwatch: no Wi-Fi scanning (%s)\n", err.c_str());
    const uint32_t t0 = monoMs();
    while (!stopping && monoMs() - t0 < (uint32_t)seconds * 1000u) {
        heard.clear(); ble.drain(monoMs() - t0, heard);
        adverts += heard.size();
        wifi.drain(monoMs() - t0, heard);
        for (const Observation& o : heard)
            if (store.ingest(o) != Heard::NOTHING) if (const Contact* k = store.find(o.radio, o.mac)) { std::printf("FLAGGED "); printContact(*k); std::fflush(stdout); }
        usleep(100000);
    }
    wifi.close();
    std::printf("Bluetooth: %lu advertisements from %u devices. Wi-Fi: %u access points from %u scan(s), %u failed. %d s, %u flagged\n",
                adverts, store.countRadio(Radio::BLE), store.countRadio(Radio::WIFI), wifi.scans(), wifi.failures(), seconds, store.countFlagged());
    for (const Contact* k : store.flagged()) printContact(*k);
    return adverts > 0 ? 0 : 3;
}

static int selfTest() {
    // One LE advertising report event holding two reports: a Tile (service 0xFEED) and a plain named device.
    const uint8_t pkt[] = {0x04, 0x3E, 0x1F, 0x02, 0x02,
        0x00, 0x01, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x04, 0x03, 0x03, 0xED, 0xFE, 0xC4,
        0x03, 0x00, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11, 0x05, 0x04, 0x09, 'P', 'A', 'D', 0xB0};
    std::vector<Observation> out;
    const bool ok = parseHciAdvertising(pkt, sizeof pkt, 0, out);
    std::printf("parse=%d reports=%u\n", ok, (unsigned)out.size());
    for (const Observation& o : out) {
        const Verdict v = classify(o);
        std::printf("%s rssi=%d bytes=%u %s\n", macStr(o.mac).c_str(), (int)o.rssi, (unsigned)o.payload.size(), detectionTypeName(v.type));
    }
    const uint8_t bad[] = {0x04, 0x3E, 0x1F, 0x02, 0x05, 0x00, 0x01};          // claims five reports, holds none
    std::vector<Observation> none;
    std::printf("truncated=%d reports=%u\n", parseHciAdvertising(bad, sizeof bad, 0, none), (unsigned)none.size());
    // Marks: ignoring hides a flagged device; a watched one alerts again when it comes back.
    ContactStore st;
    Observation tile = out[0];
    const int first = (int)st.ingest(tile);
    std::printf("first=%d flagged=%u\n", first, st.countFlagged());
    st.setIgnored(tile.radio, tile.mac, true, "test");
    tile.tMs = 1000; const int whileIgnored = (int)st.ingest(tile);
    std::printf("ignored: heard=%d flagged=%u listed=%u\n", whileIgnored, st.countFlagged(), (unsigned)st.flagged().size());
    st.setIgnored(tile.radio, tile.mac, false);
    st.setWatched(tile.radio, tile.mac, true, "test");
    tile.tMs = 2000; const int soon = (int)st.ingest(tile);
    tile.tMs = 2000 + ContactStore::WATCH_GAP_MS + 1; const int later = (int)st.ingest(tile);
    std::printf("watched: soon=%d after_gap=%d\n", soon, later);
    const char* tmp = "tests/out/marks_selftest.txt";
    st.setIgnored(out[1].radio, out[1].mac, true, "second device");
    ContactStore st2;
    const bool saved = saveMarks(st, tmp), loaded = loadMarks(st2, tmp);
    std::printf("marks: saved=%d loaded=%d ignored=%u watched=%u note=%s\n", saved, loaded, (unsigned)st2.ignoredMarks().size(),
                (unsigned)st2.watchedMarks().size(), st2.ignoredMarks().empty() ? "-" : st2.ignoredMarks()[0].note.c_str());
    return ok && out.size() == 2 ? 0 : 1;
}

int main(int argc, char** argv) {
    // Started with no arguments (as the launcher does): be the detector.
    if (argc < 2) return runDevice({}, true, "/dev/fb_lcd", "", "", 0);
    const std::string cmd = argv[1];
    if (cmd == "-h" || cmd == "--help" || cmd == "help") { usage(); return 0; }
    std::string screen, replay, out, fbPath = "/dev/fb_lcd", geometry, keyPath;
    int select = 0, frames = 0, seconds = 20;
    bool live = false;
    int i = 2;
    if (cmd == "render") { if (argc < 3) return usage(); screen = argv[2]; i = 3; }
    if (cmd == "iwparse") i = 3;                       // its file name is not an option
    for (; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--replay" && i + 1 < argc) replay = argv[++i];
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--select" && i + 1 < argc) select = std::atoi(argv[++i]);
        else if (a == "--fb" && i + 1 < argc) fbPath = argv[++i];
        else if (a == "--geometry" && i + 1 < argc) geometry = argv[++i];
        else if (a == "--keys" && i + 1 < argc) keyPath = argv[++i];
        else if (a == "--frames" && i + 1 < argc) frames = std::atoi(argv[++i]);
        else if (a == "--seconds" && i + 1 < argc) seconds = std::atoi(argv[++i]);
        else if (a == "--live") live = true;
        else return usage();
    }

    if (cmd == "selftest") return selfTest();
    if (cmd == "marks" || cmd == "forget") {       // show, or clear, the saved ignore and watch lists
        const std::string dir = dataDir();
        if (dir.empty()) { std::fprintf(stderr, "atomwatch: no home directory\n"); return 1; }
        const std::string path = dir + "/marks.txt";
        ContactStore st; loadMarks(st, path);
        if (cmd == "forget") {
            ContactStore empty;
            if (!saveMarks(empty, path)) { std::fprintf(stderr, "atomwatch: could not write %s\n", path.c_str()); return 1; }
            std::printf("cleared %u ignored and %u watched from %s\n", (unsigned)st.ignoredMarks().size(), (unsigned)st.watchedMarks().size(), path.c_str());
            return 0;
        }
        std::printf("%s\n", path.c_str());
        for (const Mark& m : st.ignoredMarks()) std::printf("IGNORE %-4s %s %s\n", m.radio == Radio::BLE ? "BLE" : "WIFI", macStr(m.mac).c_str(), m.note.c_str());
        for (const Mark& m : st.watchedMarks()) std::printf("WATCH  %-4s %s %s\n", m.radio == Radio::BLE ? "BLE" : "WIFI", macStr(m.mac).c_str(), m.note.c_str());
        std::printf("%u ignored, %u watched; log at %s/log.csv\n", (unsigned)st.ignoredMarks().size(), (unsigned)st.watchedMarks().size(), dir.c_str());
        return 0;
    }
    if (cmd == "iwparse") {
        if (argc < 3) return usage();
        FILE* f = std::fopen(argv[2], "r");
        if (!f) { std::fprintf(stderr, "atomwatch: cannot open %s\n", argv[2]); return 1; }
        std::string text; char buf[4096]; size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
        std::fclose(f);
        std::vector<Observation> got; parseIwScan(text, 0, got);
        ContactStore st;
        for (const Observation& o : got) st.ingest(o);
        for (const Observation& o : got)
            if (const Contact* k = st.find(o.radio, o.mac)) {
                std::printf("ch%-3u \"%s\" ", (unsigned)o.channel, o.ssid.c_str()); printContact(*k);
                if (k->type == DetectionType::DRONE) std::printf("      serial=%s type=%s\n", k->rid.serial, RemoteId::uaTypeName(k->rid.uaType));
            }
        std::printf("access points=%u flagged=%u\n", (unsigned)got.size(), st.countFlagged());
        return 0;
    }
    if (cmd == "scan") return runScan(seconds);
    if (cmd == "run" && live) return runDevice({}, true, fbPath, geometry, keyPath, frames);

    std::vector<Observation> obs;
    ContactStore store;
    UiCtx ui;
    ui.selected = select;
    if (!replay.empty()) {
        std::string err;
        if (!loadReplay(replay, obs, err)) { std::fprintf(stderr, "atomwatch: %s\n", err.c_str()); return 1; }
        if (cmd == "run") return runDevice(obs, false, fbPath, geometry, keyPath, frames);
        for (const Observation& o : obs) { store.ingest(o); if (o.tMs > ui.nowMs) ui.nowMs = o.tMs; }
    }

    if (cmd == "classify") {
        if (replay.empty()) return usage();
        for (const Contact& k : store.all()) {
            std::printf("%-4s %s %-11s %-9s %-5s seen=%u %s", k.radio == Radio::BLE ? "BLE" : "WIFI",
                        macStr(k.mac).c_str(), detectionTypeName(k.type), shortKind(k.type),
                        k.type == DetectionType::UNKNOWN ? "-" :
                        k.conf == Confidence::HIGH_CONF ? "HIGH" : k.conf == Confidence::MED_CONF ? "MED" : "LOW",
                        k.seen, k.label.c_str());
            if (k.type == DetectionType::DRONE)
                std::printf(" | serial=%s type=%s lat=%.4f lon=%.4f alt=%.0f", k.rid.serial,
                            RemoteId::uaTypeName(k.rid.uaType), k.rid.lat, k.rid.lon, k.rid.altM);
            std::printf("\n");
        }
        std::printf("contacts=%u flagged=%u\n", (unsigned)store.all().size(), store.countFlagged());
        return 0;
    }
    if (cmd == "render") {
        if (out.empty()) return usage();
        Canvas c;
        if (screen == "boot") drawBoot(c, ui);
        else if (screen == "home") drawHome(c, ui, store);
        else if (screen == "log") drawLog(c, ui, store);
        else if (screen == "alert") drawAlert(c, ui, store);
        else if (screen == "hunt") { const Contact* k = store.latestFlagged(); if (k) { ui.huntDbm = k->rssi; ui.huntTrend = 1; } drawHunt(c, ui, k); }
        else if (screen == "info") drawInfo(c, ui, store.latestFlagged());
        else if (screen == "settings") drawSettings(c, {{"ALERTS", "ON"}, {"ALERT TIME", "6 S"}, {"TRACKERS", "LOG ONLY"}, {"WI-FI SCAN", "15 S"},
                                                         {"UNIGNORE ALL", "2"}, {"UNWATCH ALL", "0"}}, select);
        else if (screen == "confirm") drawConfirm(c, "EXIT ATOMWATCH?", "OK: EXIT      ANY OTHER KEY: STAY");
        else return usage();
        if (!c.writePng(out)) { std::fprintf(stderr, "atomwatch: cannot write %s\n", out.c_str()); return 1; }
        std::printf("%s %dx%d %08x\n", screen.c_str(), Canvas::W, Canvas::H, c.hash());
        return 0;
    }
    return usage();
}
