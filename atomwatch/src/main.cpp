// ATOMWATCH command line. New code for this fork (GPL-3.0-or-later).
//   atomwatch classify --replay FILE
//   atomwatch render boot|home|log|alert|hunt|info|device|settings|confirm --replay FILE --out FILE.png [--select N]
//   atomwatch run --live | --replay FILE [--fb /dev/fb_lcd] [--geometry WxHxBPP] [--keys /dev/input/eventN] [--frames N]
//   atomwatch scan [--seconds N]          print what the Bluetooth scanner hears
//   atomwatch selftest                    decode a built-in HCI packet
//   atomwatch flowtest --replay FILE      walk the screen flow from a script and print each step
//   atomwatch iwparse FILE                classify a saved `iw scan -u` listing
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <string>
#include <ctime>
#include "app.h"
#include "ble.h"
#include "canvas.h"
#include "device.h"
#include "lists.h"
#include "model.h"
#include "rawwifi.h"
#include "replay.h"
#include "ring.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <cstddef>
#include <thread>
#include "sound.h"
#include <dirent.h>
#include "ui.h"
#include "wifi.h"
#include "signatures.h"

static int usage() {
    std::fprintf(stderr,
        "usage: atomwatch classify --replay FILE\n"
        "       atomwatch render boot|home|log|alert|hunt|info|device|settings|confirm --replay FILE --out FILE.png [--select N]\n"
        "       atomwatch run --live | --replay FILE [--fb /dev/fb_lcd] [--geometry WxHxBPP] [--keys DEV] [--frames N]\n"
        "       atomwatch scan [--seconds N]\n"
        "       atomwatch selftest\n"
        "       atomwatch awake                   check that the system lets ATOMWATCH keep it awake\n"
        "       atomwatch battery                 say what the battery reading comes from\n"
        "       atomwatch sound click|clack|tick|alert|danger [FILE.wav]   play a sound, or write it to a file\n"
        "       atomwatch iwparse FILE\n"
        "       atomwatch marks | forget          list, or clear, the saved ignore and watch lists\n");
    return 2;
}

// Asks the system not to suspend or idle-sleep while the app is running, by holding a
// `systemd-inhibit` lock in a helper that ends by itself when this process does.
class KeepAwake {
public:
    // Empty on success, else why it could not be done; `got` then says what was granted.
    // The full request stops suspend and idle-sleep. Without permission for that, the lesser one
    // stops only the idle timer, which any user may do. It never asks for a password: there is
    // no one to type it when the app is started from the launcher.
    std::string start() {
        const char* tool = nullptr;
        for (const char* p : {"/usr/bin/systemd-inhibit", "/bin/systemd-inhibit"}) if (access(p, X_OK) == 0) { tool = p; break; }
        if (!tool) return "systemd-inhibit is not installed";
        const std::string me = "--pid=" + std::to_string((long)getpid());
        for (const char* what : {"--what=sleep:idle", "--what=idle"}) {
            pid_ = fork();
            if (pid_ < 0) return "could not start a helper";
            if (pid_ == 0) {
                const int nul = ::open("/dev/null", O_RDWR);
                if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
                execl(tool, "systemd-inhibit", "--no-ask-password", what, "--who=ATOMWATCH", "--why=Scanning for devices", "--mode=block",
                      "tail", me.c_str(), "-f", "/dev/null", (char*)nullptr);
                _exit(127);
            }
            usleep(700000);                             // a refusal shows up at once
            int st;
            if (waitpid(pid_, &st, WNOHANG) == 0) { got = std::strcmp(what, "--what=idle") == 0 ? "idle-sleep only" : "suspend and idle-sleep"; return ""; }
            pid_ = -1;
        }
        return "the system refused both requests";
    }
    std::string got;
    ~KeepAwake() { if (pid_ > 0) { kill(pid_, SIGTERM); waitpid(pid_, nullptr, 0); } }
private:
    pid_t pid_ = -1;
};

static volatile sig_atomic_t stopping = 0;
static void onSignal(int) { stopping = 1; }

static uint32_t monoMs() {
    timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000ull + t.tv_nsec / 1000000);
}
static bool readLine(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    char buf[64] = {0}; const bool ok = std::fgets(buf, sizeof buf, f) != nullptr; std::fclose(f);
    out = buf; while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
    return ok;
}
// The battery, as a percentage, from whatever the kernel exposes under /sys/class/power_supply.
// A supply that reports a charge level is used as is. One that reports only a voltage is
// estimated from it (single lithium cell: 3.30 V empty, 4.15 V full). -1 if there is neither.
// `why`, if given, receives a line saying what was found, for `atomwatch battery`.
static int batteryPercent(std::string* why = nullptr) {
    const std::string root = "/sys/class/power_supply";
    int fromVolts = -1; std::string seen;
    if (DIR* d = opendir(root.c_str())) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            const std::string dir = root + "/" + e->d_name; std::string type, v;
            readLine(dir + "/type", type);
            seen += std::string(seen.empty() ? "" : ", ") + e->d_name + " (" + (type.empty() ? "?" : type) + ")";
            if (type == "Mains" || type == "USB") continue;
            if (readLine(dir + "/capacity", v) && !v.empty()) {
                closedir(d);
                if (why) *why = std::string(e->d_name) + " reports " + v + "%";
                return std::atoi(v.c_str());
            }
            if (fromVolts < 0 && readLine(dir + "/voltage_now", v) && !v.empty()) {
                const double volts = std::atof(v.c_str()) / 1e6;
                if (volts > 2.5 && volts < 4.6) {
                    double p = (volts - 3.30) / (4.15 - 3.30) * 100.0; p = p < 0 ? 0 : p > 100 ? 100 : p;
                    fromVolts = (int)(p + 0.5);
                    if (why) { char b[96]; std::snprintf(b, sizeof b, "%s reports %.2f V, estimated %d%%", e->d_name, volts, fromVolts); *why = b; }
                }
            }
        }
        closedir(d);
    }
    if (fromVolts < 0 && why) *why = seen.empty() ? "no power supplies under " + root : "nothing usable among: " + seen;
    return fromVolts;
}

// The on-device loop. With a replay, observations arrive in real time so the counts
// climb as you watch. With live = true they come from the Bluetooth scanner.
static int runDevice(const std::vector<Observation>& obs, bool live, const std::string& fbPath, const std::string& geometry,
                     const std::string& keyPath, int maxFrames) {
    Framebuffer fb; Keyboard kb; BleScanner ble; WifiScanner wifi; RawWifi::Capture raw; Sound sound; Ring::Ringer ringer; std::string err;
    // Only one copy may drive the screen. Two at once (one from the launcher, one from a terminal)
    // take turns painting over each other and the display flickers between their screens. The lock
    // is a named socket that exists for as long as this process does, whoever started it.
    if (live) {
        const int lock = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        sockaddr_un name{}; name.sun_family = AF_UNIX;
        static const char NAME[] = "\0atomwatch-screen";          // the leading zero keeps it out of the file system
        std::memcpy(name.sun_path, NAME, sizeof NAME - 1);
        if (lock >= 0 && bind(lock, (sockaddr*)&name, (socklen_t)(offsetof(sockaddr_un, sun_path) + sizeof NAME - 1)) != 0) {
            std::fprintf(stderr, "atomwatch: another copy is already running and has the screen.\n"
                                 "atomwatch: exit that one first (ESC then OK on the device), or stop it with: sudo pkill atomwatch\n");
            return 3;
        }
        // deliberately never closed: it is released when the process ends
    }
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
        // A USB adapter with monitor mode, if one is plugged in, is kept for raw capture; ordinary
        // scans go through the other radio, so the two never fight over one interface.
        const bool rw = raw.open("", err);
        if (rw) std::fprintf(stderr, "atomwatch: raw Wi-Fi capture on %s (monitor mode, listening only)\n", raw.iface().c_str());
        else std::fprintf(stderr, "atomwatch: no raw Wi-Fi capture (%s)\n", err.c_str());
        std::string scanOn;
        for (const std::string& w : RawWifi::wirelessInterfaces()) if (!rw || w != raw.iface()) { scanOn = w; break; }
        const bool wf = !scanOn.empty() && wifi.open(scanOn, 15, err);
        if (wf) std::fprintf(stderr, "atomwatch: Wi-Fi scanning on %s every 15 s\n", wifi.iface().c_str());
        else std::fprintf(stderr, "atomwatch: no Wi-Fi scanning (%s)\n", scanOn.empty() ? "no other wireless interface" : err.c_str());
        radios = std::string("BT ") + (bt ? "ON" : "OFF") + "  WI-FI " + (wf ? "ON" : "OFF");
    }
    std::signal(SIGINT, onSignal); std::signal(SIGTERM, onSignal);
    KeepAwake awake;
    if (live) {
        const std::string no = awake.start();
        if (no.empty()) std::fprintf(stderr, "atomwatch: kept awake while this runs (%s blocked)\n", awake.got.c_str());
        else std::fprintf(stderr, "atomwatch: cannot keep the system awake: %s\n", no.c_str());
    }

    ContactStore store; Settings cfg; Canvas c;

    // Kept between runs, live mode only: settings, the ignore and watch lists, and a log of flagged contacts.
    std::string marksPath, logPath, settingsPath, labelsPath, patternsPath, ringLogPath;
    if (live) {
        const std::string dir = dataDir();
        if (dir.empty()) std::fprintf(stderr, "atomwatch: no home directory to save to; lists, settings and log are off\n");
        else {
            marksPath = dir + "/marks.txt"; logPath = dir + "/log.csv"; settingsPath = dir + "/settings.txt";
            loadMarks(store, marksPath);
            ringLogPath = dir + "/ring.log";
            labelsPath = dir + "/beacons.txt"; loadBeaconLabels(store, labelsPath);
            patternsPath = dir + "/myalerts.txt"; loadPatterns(store, patternsPath);
            loadSettings(cfg, settingsPath);
            store.setTypesOff(cfg.typesOff);
            if (sound.open(dir, err)) std::fprintf(stderr, "atomwatch: sound on %s\n", sound.device().empty() ? "the system default output" : sound.device().c_str());
            else std::fprintf(stderr, "atomwatch: no sound (%s)\n", err.c_str());
            wifi.setPeriod(cfg.wifiSeconds);
            std::fprintf(stderr, "atomwatch: %u ignored, %u watched; saving to %s\n",
                         (unsigned)store.ignoredMarks().size(), (unsigned)store.watchedMarks().size(), dir.c_str());
        }
    }
    App::Hooks hooks;
    hooks.saveLists = [&] {
        if (!marksPath.empty() && !saveMarks(store, marksPath)) std::fprintf(stderr, "atomwatch: could not save %s\n", marksPath.c_str());
        if (!patternsPath.empty() && !savePatterns(store, patternsPath)) std::fprintf(stderr, "atomwatch: could not save %s\n", patternsPath.c_str());
        if (!labelsPath.empty() && !saveBeaconLabels(store, labelsPath)) std::fprintf(stderr, "atomwatch: could not save %s\n", labelsPath.c_str());
    };
    hooks.saveSettings = [&] { if (!settingsPath.empty() && !saveSettings(cfg, settingsPath)) std::fprintf(stderr, "atomwatch: could not save %s\n", settingsPath.c_str()); };
    hooks.wifiPeriod = [&](int seconds) { wifi.setPeriod(seconds); };
    hooks.flagged = [&](const Contact& k, Heard h) { if (!logPath.empty()) appendLog(logPath, k, time(nullptr), h == Heard::NEW_FLAGGED ? "new" : "back"); };
    hooks.sound = [&](Sfx s) { sound.play(s); };
    // A clean shutdown, so the power switch can be flipped without harming the storage card.
    hooks.powerOff = [&] {
        if (!live) return false;
        for (const char* cmd : {"systemctl poweroff >/dev/null 2>&1", "sudo -n systemctl poweroff >/dev/null 2>&1", "sudo -n poweroff >/dev/null 2>&1"})
            if (std::system(cmd) == 0) return true;
        return false;
    };
    // Every step of a ring goes to the terminal and to ring.log, so an attempt made from the
    // launcher, where there is no terminal, can still be read afterwards.
    auto ringNote = [&](const std::string& text) {
        std::fprintf(stderr, "atomwatch: ring: %s\n", text.c_str());
        if (ringLogPath.empty()) return;
        if (FILE* f = std::fopen(ringLogPath.c_str(), "a")) {
            char when[32]; const time_t now = time(nullptr); tm lt; localtime_r(&now, &lt);
            std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &lt);
            std::fprintf(f, "%s  %s\n", when, text.c_str()); std::fclose(f);
        }
    };
    // RING: the scan stops while the connection is made, and starts again when it is over.
    hooks.ring = [&](const Contact& k) {
        if (!live || k.radio != Radio::BLE || ringer.busy()) return false;
        ringNote("calling " + macStr(k.mac) + " (" + detectionTypeName(k.type) + ", " + (k.randomAddr ? "random" : "public") + " address, advert says it " +
                 (k.connectable ? "takes" : "does NOT take") + " connections, heard " + std::to_string(k.seen) + " times, " + std::to_string((int)k.rssi) + " dBm)");
        ble.pause();
        if (!ringer.start(k.mac, k.randomAddr)) { ble.resume(); return false; }
        return true;
    };
    App app(store, cfg, hooks);
    app.ui.status = radios;
    if (live) app.ui.battery = -1;                   // unknown until the fuel gauge answers; never show a made-up figure
    if (live) { const time_t now = time(nullptr); tm lt; localtime_r(&now, &lt); app.ui.clockMin = lt.tm_hour * 60 + lt.tm_min; }

    size_t next = 0;
    const int frameMs = 200;
    const uint32_t t0 = monoMs();
    std::vector<Observation> heard;
    for (int frame = 0; !stopping && (maxFrames <= 0 || frame < maxFrames); frame++) {
        const uint32_t now = live ? monoMs() - t0 : (uint32_t)frame * frameMs;
        heard.clear();
        if (live) { ble.drain(now, heard); wifi.drain(now, heard); raw.drain(now, heard); }
        else while (next < obs.size() && obs[next].tMs <= now) heard.push_back(obs[next++]);
        for (const Observation& o : heard) app.heard(o, now);
        if (frame % 25 == 0) {
            if (live) store.prune(now, 120000);                                 // forget ordinary devices after 2 minutes
            const int b = batteryPercent(); if (b >= 0) app.ui.battery = b;
            if (live) app.ui.status = radios + (raw.running() ? "  RAW ON CH " + std::to_string(raw.channel()) : raw.iface().empty() ? "" : "  RAW LOST");
        }
        if (const Ring::Result rr = ringer.poll(); rr != Ring::Result::NONE) {
            ble.resume();
            std::string steps = ringer.log();
            for (char& ch : steps) if (ch == '\n') ch = ';';
            ringNote(std::string("result: ") + Ring::title(rr) + ".  steps: " + steps);
            app.ringEnded(Ring::title(rr), now);
            if (rr == Ring::Result::RANG) sound.play(Sfx::CLACK);
        }
        app.tick(now);
        app.draw(c);
        fb.show(c);
        const Key k = keys ? kb.poll(frameMs) : (usleep(frameMs * 1000), Key::NONE);
        if (k == Key::NONE) { if (!keys && frame == 15 && app.screen() == App::Screen::BOOT) app.key(Key::OTHER, now); continue; }
        if (!app.key(k, now, kb.lastChar())) break;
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
    WifiScanner wifi; RawWifi::Capture raw;
    const bool rw = raw.open("", err);
    if (rw) std::fprintf(stderr, "atomwatch: raw Wi-Fi capture on %s\n", raw.iface().c_str());
    else std::fprintf(stderr, "atomwatch: no raw Wi-Fi capture (%s)\n", err.c_str());
    std::string scanOn;
    for (const std::string& w : RawWifi::wirelessInterfaces()) if (!rw || w != raw.iface()) { scanOn = w; break; }
    if (!scanOn.empty() && wifi.open(scanOn, 10, err)) std::fprintf(stderr, "atomwatch: Wi-Fi scanning on %s\n", wifi.iface().c_str());
    else std::fprintf(stderr, "atomwatch: no Wi-Fi scanning (%s)\n", scanOn.empty() ? "no other wireless interface" : err.c_str());
    const uint32_t t0 = monoMs();
    while (!stopping && monoMs() - t0 < (uint32_t)seconds * 1000u) {
        heard.clear(); ble.drain(monoMs() - t0, heard);
        adverts += heard.size();
        wifi.drain(monoMs() - t0, heard); raw.drain(monoMs() - t0, heard);
        for (const Observation& o : heard)
            if (store.ingest(o) != Heard::NOTHING) if (const Contact* k = store.find(o.radio, o.mac)) { std::printf("FLAGGED "); printContact(*k); std::fflush(stdout); }
        usleep(100000);
    }
    wifi.close();
    if (rw) std::printf("Raw Wi-Fi: %u management frames on %s, adapter %s at the end\n", raw.frames(), raw.iface().c_str(), raw.running() ? "still connected" : "LOST");
    raw.close();
    std::printf("Bluetooth: %lu advertisements from %u devices. Wi-Fi: %u access points from %u scan(s), %u failed. %d s, %u flagged\n",
                adverts, store.countRadio(Radio::BLE), store.countRadio(Radio::WIFI), wifi.scans(), wifi.failures(), seconds, store.countFlagged());
    for (const Contact* k : store.flagged()) printContact(*k);
    return adverts > 0 ? 0 : 3;
}

// Screens that only exist part-way through using the app (a list tab, a sub-menu, a warning) are
// drawn by running the app itself against the recording and pressing the keys that lead there, so
// the picture is what the device would show. False if `name` is not one of these.
static bool renderViaApp(const std::string& name, const std::string& replayPath, Canvas& c) {
    static const char* const NAMES[] = {"list-all", "list-wifi", "list-bt", "list-beacons", "list-ignored", "types", "myalerts", "pattern",
                                        "spam", "follow", "poweroff", "home-raw"};
    bool known = false; for (const char* n : NAMES) known |= name == n;
    if (!known) return false;
    std::vector<Observation> obs; std::string err;
    if (!replayPath.empty()) loadReplay(replayPath, obs, err);
    ContactStore store; Settings cfg; App::Hooks hooks; hooks.powerOff = [] { return true; };
    App app(store, cfg, hooks);
    uint32_t t = 0;
    for (const Observation& o : obs) { if (o.tMs > t) t = o.tMs; }
    auto key = [&](Key k, char ch = 0) { t += 200; app.key(k, t, ch); app.tick(t); };
    auto keys = [&](std::initializer_list<Key> ks) { for (Key k : ks) key(k); };
    if (name == "follow") {                                 // a hunted phone goes quiet and another like it appears
        auto phone = [&](int n, int rssi) { Observation o; o.radio = Radio::BLE; o.tMs = t; o.rssi = (int8_t)rssi; o.mac[4] = 0xCD; o.mac[5] = (uint8_t)n;
            o.payload = {0x02,0x01,0x1A, 0x0A,0xFF,0x4C,0x00,0x10,0x05,0x01,0x18,0xAA,0xBB,0xCC}; app.heard(o, t); app.tick(t); };
        key(Key::OTHER); phone(1, -60); keys({Key::OK, Key::OK, Key::H});
        t += 15000; phone(2, -62); t += 10000; app.tick(t);
        app.draw(c); return true;
    }
    for (const Observation& o : obs) app.heard(o, o.tMs);
    app.tick(t);
    keys({Key::OTHER, Key::BACK});                          // past the boot screen, and close the card that was waiting
    if (name == "home-raw") { app.ui.status = "BT ON  WI-FI ON  RAW ON CH 6"; }
    else if (name == "list-all") keys({Key::L, Key::RIGHT});
    else if (name == "list-wifi") keys({Key::D});
    else if (name == "list-bt") keys({Key::D, Key::RIGHT, Key::DOWN, Key::DOWN});          // two rows down: the order is held
    else if (name == "list-beacons") keys({Key::B});
    else if (name == "list-ignored") keys({Key::L, Key::DOWN, Key::DOWN, Key::DOWN, Key::OK, Key::I, Key::LEFT});
    else if (name == "types") keys({Key::S, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::OK});
    else if (name == "myalerts" || name == "pattern") {
        store.setPatterns({"VEH*", "*CAM*"});
        keys({Key::S, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::OK});
        if (name == "pattern") { keys({Key::DOWN, Key::DOWN, Key::OK}); for (char ch : std::string("FLOCK")) key(Key::OTHER, ch); key(Key::OTHER, '*'); }
    }
    else if (name == "spam") {                              // forty fake tags in eight seconds
        static const uint8_t findMy[] = {0x1E,0xFF,0x4C,0x00,0x12,0x19,0x10,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
        for (int i = 0; i < 40; i++) { t += 200; Observation o; o.radio = Radio::BLE; o.tMs = t; o.rssi = -60; o.mac[0] = 0xD0; o.mac[5] = (uint8_t)i;
                                       o.payload.assign(findMy, findMy + sizeof findMy); app.heard(o, t); }
        app.tick(t);
    }
    else if (name == "poweroff") keys({Key::BACK, Key::P});
    app.draw(c);
    return true;
}

// Drive the screen flow from a script and print where each step lands. No radios, display or clock.
static int flowTest(const std::vector<Observation>& obs) {
    ContactStore store; Settings cfg; int saves = 0;
    int sounds[(int)Sfx::COUNT] = {0};
    App::Hooks hooks; hooks.saveLists = [&] { saves++; }; hooks.saveSettings = [&] { saves++; };
    hooks.sound = [&](Sfx s) { sounds[(int)s]++; };
    App app(store, cfg, hooks);
    uint32_t now = 0; bool running = true;
    auto show = [&](const char* did) {
        app.tick(now);
        std::string where = running ? App::name(app.screen()) : "(left the app)";
        if (running && app.screen() == App::Screen::LOG) where += std::string(" ") + App::name(app.list());
        std::printf("%-34s -> %-16s flagged=%u row=%d\n", did, where.c_str(), store.countFlagged(), app.ui.selected);
    };
    auto press = [&](const char* nameOfKey, Key k) { now += 200; running = app.key(k, now); show((std::string("press ") + nameOfKey).c_str()); };
    auto hearAll = [&] { for (const Observation& o : obs) app.heard(o, now); };

    show("start");
    hearAll(); show("devices heard during boot");                // the boot screen must hold
    now += 30000; show("30 s later, still no key");
    press("any key", Key::OTHER);                                // the held alert appears
    now += 7000; show("7 s later (card timed out)");
    press("OK (newest contact)", Key::OK);
    press("down (next device's card)", Key::DOWN);               // step between cards without closing
    std::printf("%-34s    card %d of %d\n", "", app.ui.cardPos, app.ui.cardCount);
    press("up (back to the first)", Key::UP);
    std::printf("%-34s    card %d of %d\n", "", app.ui.cardPos, app.ui.cardCount);
    press("M (more info)", Key::M);
    press("ESC", Key::BACK);
    press("H (hunt)", Key::H);
    press("ESC", Key::BACK);
    press("an unrelated key (9)", Key::OTHER);                   // must not close the card
    press("W (watch)", Key::W);
    press("S (snooze 10 min)", Key::S);
    press("S (snooze 30 min)", Key::S);
    std::printf("%-34s    notice: %s\n", "", app.ui.notice.c_str());
    press("ESC", Key::BACK);
    press("L (log)", Key::L);
    for (int i = 0; i < 9; i++) press("down", Key::DOWN);        // past the sixth row and off the end
    press("OK (open row)", Key::OK);
    press("I (ignore)", Key::I);                                 // back to the log, one fewer
    press("right (all devices)", Key::RIGHT);                    // every device heard, flagged or not
    press("down", Key::DOWN);
    press("OK (open an ordinary device)", Key::OK);              // any device has a card
    press("W (watch)", Key::W);
    press("H (hunt)", Key::H);
    press("ESC", Key::BACK);
    press("ESC", Key::BACK);
    press("right (wi-fi)", Key::RIGHT);
    press("right (bluetooth)", Key::RIGHT);
    press("right (beacons)", Key::RIGHT);
    press("OK (open a beacon)", Key::OK);
    press("N (name its owner)", Key::N);
    for (char ch : std::string("SHOPX")) { now += 200; app.key(Key::OTHER, now, ch); }
    now += 200; app.key(Key::BACK, now, '\b');                   // backspace deletes; it does not cancel
    now += 200; app.key(Key::OK, now, ' ');                      // space types a space; it does not save
    now += 200; app.key(Key::S, now, 'S');                       // a command letter is just a letter here
    show("typed SHOPX, backspace, space, S");
    press("Enter (save)", Key::OK);
    {   unsigned named = 0; for (const Contact& k : store.all()) named += k.beaconName == "SHOP S";
        std::printf("%-34s    beacons now named SHOP S: %u, labels kept: %u\n", "", named, (unsigned)store.beaconLabels().size()); }
    press("ESC", Key::BACK);
    press("right (ignored)", Key::RIGHT);
    press("OK (open the ignored device)", Key::OK);
    press("I (stop ignoring)", Key::I);                          // the card stays; it is flagged again
    press("ESC", Key::BACK);
    press("right (flagged)", Key::RIGHT);
    press("ESC", Key::BACK);
    press("B (beacons)", Key::B);
    press("ESC", Key::BACK);
    press("D (scan view)", Key::D);                              // straight to what the radios hear
    press("ESC", Key::BACK);
    press("S (settings)", Key::S);
    press("down", Key::DOWN); press("down", Key::DOWN); press("down", Key::DOWN); press("OK (quiet for 30 min)", Key::OK);
    std::printf("%-34s    quiet minutes left: %d\n", "", app.ui.quietLeftMin);
    press("down", Key::DOWN); press("OK (alert filter)", Key::OK);
    press("down", Key::DOWN); press("OK (types)", Key::OK);
    press("OK (plate cameras off)", Key::OK);                    // they leave the flagged list at once
    press("OK (plate cameras on)", Key::OK);
    press("ESC", Key::BACK);
    press("down", Key::DOWN); press("OK (my alerts)", Key::OK);
    press("ESC", Key::BACK);
    press("down", Key::DOWN); press("OK (change alert time)", Key::OK);
    hearAll(); show("a device heard while in settings");         // must not be interrupted
    press("ESC", Key::BACK);
    press("ESC (home)", Key::BACK);                              // asks first
    press("some other key", Key::OTHER);                         // stays
    press("ESC (home)", Key::BACK);
    press("OK", Key::OK);                                        // leaves
    {   // A deauth flood reported by raw capture: the danger sound and a red card, even for a network already listed.
        ContactStore st; Settings c9; int danger = 0; App::Hooks h9; h9.sound = [&](Sfx s) { danger += s == Sfx::DANGER; };
        App a9(st, c9, h9);
        a9.key(Key::OTHER, 1); a9.tick(1);
        Observation o; o.radio = Radio::WIFI; o.tMs = 100; o.rssi = -50; o.mac[5] = 4; o.ssid = "CafeNet"; o.security = 4;
        a9.heard(o, 100); a9.tick(100);
        o.tMs = 5000; o.hint = DetectionType::DEAUTH; o.hintLabel = "DEAUTH FLOOD";
        a9.heard(o, 5000); a9.tick(5000);
        const Contact* k = st.find(Radio::WIFI, o.mac);
        std::printf("deauth flood: -> %s, danger sounds=%d, contact %s '%s' name '%s'\n", App::name(a9.screen()), danger,
                    k ? detectionTypeName(k->type) : "?", k ? k->label.c_str() : "", k ? k->name.c_str() : "");
    }
    {   // The exit question can shut the device down.
        ContactStore st; Settings c8; int asked = 0; bool works = false; App::Hooks h8; h8.powerOff = [&] { asked++; return works; };
        App a8(st, c8, h8);
        a8.key(Key::OTHER, 1); a8.key(Key::BACK, 2); a8.key(Key::P, 3);
        std::printf("power off: refused by the system -> %s\n", App::name(a8.screen()));
        works = true; a8.key(Key::P, 4);
        std::printf("power off: accepted -> %s, asked %d times, still running=%d\n", App::name(a8.screen()), asked, (int)a8.key(Key::OK, 5));
    }
    {   // A list holds still once the highlight leaves the top row, and goes live again at the top.
        ContactStore st; Settings c7; App a7(st, c7, App::Hooks{});
        uint32_t t = 1;
        auto dev = [&](int n, int rssi) { Observation o; o.radio = Radio::WIFI; o.tMs = t; o.rssi = (int8_t)rssi; o.mac[5] = (uint8_t)n; o.ssid = std::string("NET") + (char)('0' + n); a7.heard(o, t); a7.tick(t); };
        auto key = [&](Key k) { t += 200; a7.key(k, t); a7.tick(t); };
        key(Key::OTHER); dev(1, -40); dev(2, -60); dev(3, -80);
        key(Key::D);                                              // the Wi-Fi list: NET1, NET2, NET3 by strength
        key(Key::DOWN);                                           // on NET2: held
        dev(3, -30); dev(4, -20);                                 // NET3 jumps to the strongest, and a new NET4 is stronger still
        key(Key::OK);
        std::printf("held list: row 2 after two stronger devices appear -> %s, held=%d\n", App::name(a7.screen()), (int)a7.ui.listHeld);
        key(Key::H); std::printf("held list: the card opened is for a device at %d dBm (NET2 is -60)\n", a7.ui.huntDbm);
        key(Key::BACK); key(Key::BACK); key(Key::UP);
        std::printf("held list: back on the top row -> held=%d\n", (int)a7.ui.listHeld);
        key(Key::OK); key(Key::H);
        std::printf("held list: live again, the top row is the device at %d dBm\n", a7.ui.huntDbm);
    }
    {   // RING from a tracker's card: asked for once, the card says so, and the result lands on it.
        ContactStore st; Settings c6; int asked = 0; App::Hooks h6; h6.ring = [&](const Contact&) { asked++; return true; };
        App a6(st, c6, h6);
        a6.key(Key::OTHER, 1); a6.tick(1);
        Observation o; o.radio = Radio::BLE; o.tMs = 2; o.rssi = -50; o.mac[5] = 9; o.randomAddr = true;
        o.payload = {0x1E,0xFF,0x4C,0x00,0x12,0x19,0x10,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
        a6.heard(o, 2); a6.tick(2);
        a6.key(Key::R, 300); a6.tick(300); a6.key(Key::R, 500); a6.tick(500);          // a second press while calling does nothing
        std::printf("ring: R on a tracker card -> %s, asked %d time(s), card says '%s'\n", App::name(a6.screen()), asked, a6.ui.notice.c_str());
        a6.ringEnded(Ring::title(Ring::Result::REFUSED), 4000); a6.tick(4000);
        std::printf("ring: when it ends -> card says '%s'\n", a6.ui.notice.c_str());
    }
    {   // Hunting a phone whose address changes: it is offered, asked, and can be turned down.
        ContactStore st; Settings c5; App a5(st, c5, App::Hooks{});
        uint32_t t = 1;
        auto phone = [&](int n, int rssi, bool android = false) { Observation o; o.radio = Radio::BLE; o.tMs = t; o.rssi = (int8_t)rssi; o.mac[4] = 0xCD; o.mac[5] = (uint8_t)n;
            if (android) o.payload = {0x03,0x03,0xF3,0xFE}; else o.payload = {0x02,0x01,0x1A, 0x0A,0xFF,0x4C,0x00,0x10,0x05,0x01,0x18,0xAA,0xBB,0xCC};
            a5.heard(o, t); a5.tick(t); };
        auto key = [&](Key k) { t += 200; a5.key(k, t); a5.tick(t); };
        key(Key::OTHER); phone(1, -60); phone(7, -90);            // the one to hunt, and a far one already around
        key(Key::OK); key(Key::OK); key(Key::H);                  // all devices, its card, hunt
        std::printf("follow: hunting -> %s, offer='%s'\n", App::name(a5.screen()), a5.ui.huntOffer.c_str());
        t += 15000; phone(2, -62); phone(3, -61, true);           // a new iPhone-like device, and an Android (wrong kind)
        t += 10000; a5.tick(t);
        std::printf("follow: 25 s of silence -> offer='%s'\n", a5.ui.huntOffer.c_str());
        key(Key::BACK);                                           // no
        std::printf("follow: declined -> %s, offer='%s'\n", App::name(a5.screen()), a5.ui.huntOffer.c_str());
        phone(4, -64); t += 1000; a5.tick(t);
        std::printf("follow: another appears -> offer='%s'\n", a5.ui.huntOffer.c_str());
        key(Key::OK); phone(4, -63);
        std::printf("follow: accepted -> %s, now reading %d dBm, offer='%s'\n", App::name(a5.screen()), a5.ui.huntDbm, a5.ui.huntOffer.c_str());
    }
    {   // Unnamed Bluetooth devices are labelled with a guess, and a later advert can only raise it.
        ContactStore st;
        auto adv = [&](int n, std::initializer_list<uint8_t> bytes) { Observation o; o.radio = Radio::BLE; o.tMs = 1; o.rssi = -60; o.mac[4] = 0xAB; o.mac[5] = (uint8_t)n; o.payload = bytes; st.ingest(o); };
        adv(1, {0x02,0x01,0x1A, 0x0A,0xFF,0x4C,0x00,0x10,0x05,0x01,0x18,0xAA,0xBB,0xCC});      // Apple Nearby Info
        adv(2, {0x03,0x03,0xF3,0xFE});                                                       // Google Nearby service
        adv(3, {0x07,0xFF,0x4C,0x00,0x07,0x02,0x01,0x02});                                   // Apple proximity pairing
        adv(4, {0x05,0xFF,0x75,0x00,0x42,0x09});                                             // Samsung
        adv(5, {0x05,0xFF,0x4C,0x00,0x09,0x00});                                             // Apple, nothing more specific
        adv(5, {0x07,0xFF,0x4C,0x00,0x0C,0x02,0x00,0x00});                                   // ...then a Handoff message
        adv(6, {0x02,0x01,0x06});                                                            // says nothing
        std::printf("phone labels:");
        for (const Contact& k : st.all()) std::printf(" [%s]", titleOf(k).c_str());
        std::printf(" flagged=%u\n", st.countFlagged());
    }
    {   // MY ALERTS and the open twin, on a quiet store of their own.
        ContactStore st; Settings c4; int danger = 0, alert = 0; App::Hooks h4;
        h4.sound = [&](Sfx s) { danger += s == Sfx::DANGER; alert += s == Sfx::ALERT; };
        App a4(st, c4, h4);
        uint32_t t = 1; auto step = [&](Key k, char ch = 0) { t += 200; a4.key(k, t, ch); a4.tick(t); };
        auto ap = [&](int n, const char* ssid, int sec) { Observation o; o.radio = Radio::WIFI; o.tMs = t; o.rssi = -55; o.mac[0] = 2; o.mac[5] = (uint8_t)n; o.ssid = ssid; o.security = (uint8_t)sec; a4.heard(o, t); a4.tick(t); };
        step(Key::OTHER);                                         // past the boot screen
        ap(1, "CorpNet", 2); ap(2, "veh912", 2);
        std::printf("my alerts: before any pattern -> %s, flagged=%u\n", App::name(a4.screen()), st.countFlagged());
        step(Key::S); for (int i = 0; i < 6; i++) step(Key::DOWN);
        std::printf("my alerts: settings row -> %s\n", App::name(a4.screen()));
        step(Key::OK); std::printf("my alerts: OK -> %s\n", App::name(a4.screen()));
        step(Key::OK); step(Key::OTHER, 'V'); step(Key::OK);       // one letter: refused
        std::printf("my alerts: one letter then Enter -> %s\n", App::name(a4.screen()));
        step(Key::OTHER, 'E'); step(Key::H, 'H'); step(Key::OTHER, '*'); step(Key::OK);
        std::printf("my alerts: VEH* saved -> %s, patterns=%u, flagged=%u\n", App::name(a4.screen()), (unsigned)st.patterns().size(), st.countFlagged());
        step(Key::BACK); step(Key::BACK);
        ap(3, "VEH-777", 2);
        std::printf("my alerts: VEH-777 heard -> %s, flagged=%u, alert sounds=%d\n", App::name(a4.screen()), st.countFlagged(), alert);
        step(Key::BACK);
        ap(4, "CorpNet", 1);                                      // an open network with the encrypted one's name
        std::printf("evil twin: open CorpNet heard -> %s, flagged=%u, danger sounds=%d\n", App::name(a4.screen()), st.countFlagged(), danger);
        step(Key::BACK);
        ap(5, "CoffeeShop", 1); ap(6, "CoffeeShop", 1);          // two open ones with one name: an ordinary shop
        std::printf("evil twin: two open CoffeeShop -> %s, flagged=%u\n", App::name(a4.screen()), st.countFlagged());
    }
    {   // A storm of fake tracker tags: one warning, none of them listed, and a real tag afterwards still flagged.
        ContactStore st; Settings c3; int danger = 0; App::Hooks h3; h3.sound = [&](Sfx s) { danger += s == Sfx::DANGER; };
        App a3(st, c3, h3);
        a3.key(Key::OTHER, 1); a3.tick(1);
        static const uint8_t findMy[] = {0x1E,0xFF,0x4C,0x00,0x12,0x19,0x10,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
        auto tag = [&](int n, uint32_t t) { Observation o; o.radio = Radio::BLE; o.tMs = t; o.rssi = -60; o.mac[0] = 0xD0; o.mac[4] = (uint8_t)(n >> 8); o.mac[5] = (uint8_t)n;
                                            o.payload.assign(findMy, findMy + sizeof findMy); a3.heard(o, t); };
        for (int i = 0; i < 40; i++) tag(i, 1000 + (uint32_t)i * 200);
        a3.tick(9000);
        std::printf("spam flood: 40 fake tags -> %s, flagged=%u, counted=%u, warnings=%d\n", App::name(a3.screen()), st.countFlagged(), st.floodCount(), danger);
        a3.key(Key::OTHER, 9100); a3.tick(9100);
        st.prune(120000, 120000); a3.tick(120000);
        std::printf("spam flood: two minutes on -> %s, contacts=%u, flooding=%d\n", App::name(a3.screen()), (unsigned)st.all().size(), (int)st.flooding());
        tag(999, 130000); a3.tick(130000);
        std::printf("spam flood: a single tag afterwards -> %s, flagged=%u\n", App::name(a3.screen()), st.countFlagged());
    }
    {   // Nothing flagged at all: OK on the home screen must still lead to a card.
        ContactStore quiet; Settings c2; App a2(quiet, c2, App::Hooks{});
        Observation o; o.radio = Radio::WIFI; o.tMs = 1; o.rssi = -50; o.ssid = "HomeNet"; o.mac[5] = 7;
        a2.heard(o, 1); a2.tick(1); a2.key(Key::OTHER, 2); a2.tick(2);
        a2.key(Key::OK, 3); a2.tick(3);
        std::printf("nothing flagged: OK on home -> %s %s\n", App::name(a2.screen()), App::name(a2.list()));
        a2.key(Key::OK, 4); a2.tick(4);
        std::printf("nothing flagged: OK on the row -> %s\n", App::name(a2.screen()));
    }
    std::printf("sounds:");
    for (int i = 0; i < (int)Sfx::COUNT; i++) std::printf(" %s=%d", sfxName((Sfx)i), sounds[i]);
    std::printf("\n");
    std::printf("alert_filter=%d types_off=%u\n", cfg.alertFilter, (unsigned)cfg.typesOff);
    std::printf("saves=%d alert_seconds=%d ignored=%u watched=%u\n", saves, cfg.alertSeconds, (unsigned)store.ignoredMarks().size(), (unsigned)store.watchedMarks().size());
    return running ? 1 : 0;
}

// A stand-in tag on the other end of a socket pair: it lists `chars` when asked for its
// characteristics and answers writes with yes or no. Returns what the app's side concluded.
struct FakeChar { uint16_t handle; uint8_t props; const char* uuid; };
static Ring::Result ringAgainst(const std::vector<FakeChar>& chars, bool acceptWrites, std::vector<std::string>* wrote) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv) != 0) return Ring::Result::NONE;
    std::thread tag([&] {
        uint8_t b[64];
        for (;;) {
            const ssize_t n = recv(sv[1], b, sizeof b, 0);
            if (n <= 0) break;
            if (b[0] == 0x08) {                                    // list characteristics from a handle up
                const uint16_t from = (uint16_t)(b[1] | b[2] << 8);
                const FakeChar* next = nullptr;
                for (const FakeChar& c : chars) if (c.handle >= from) { next = &c; break; }
                if (!next) { const uint8_t e[5] = {0x01, 0x08, b[1], b[2], 0x0A}; send(sv[1], e, 5, 0); continue; }
                uint8_t r[2 + 21] = {0x09, 21, (uint8_t)next->handle, (uint8_t)(next->handle >> 8), next->props,
                                     (uint8_t)(next->handle + 1), (uint8_t)((next->handle + 1) >> 8)};
                Ring::parseUuid(next->uuid, r + 7);
                send(sv[1], r, sizeof r, 0);
            } else if (b[0] == 0x12 || b[0] == 0x52) {             // a write
                char line[64]; int at = std::snprintf(line, sizeof line, "handle %u:", (unsigned)(b[1] | b[2] << 8));
                for (ssize_t i = 3; i < n; i++) at += std::snprintf(line + at, sizeof line - (size_t)at, " %02X", b[i]);
                if (wrote) wrote->push_back(line);
                if (b[0] == 0x12) {
                    if (acceptWrites) { const uint8_t ok = 0x13; send(sv[1], &ok, 1, 0); }
                    else { const uint8_t e[5] = {0x01, 0x12, b[1], b[2], 0x03}; send(sv[1], e, 5, 0); }
                }
            }
        }
    });
    const Ring::Result r = Ring::ringOver(sv[0]);
    close(sv[0]); tag.join(); close(sv[1]);
    return r;
}

static int selfTest() {
    // One LE advertising report event holding two reports: a Tile (service 0xFEED) and a plain named device.
    const uint8_t pkt[] = {0x04, 0x3E, 0x1F, 0x02, 0x02,
        0x00, 0x01, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x04, 0x03, 0x03, 0xED, 0xFE, 0xC4,
        0x03, 0x00, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11, 0x05, 0x04, 0x09, 'P', 'A', 'D', 0xB0};
    std::vector<Observation> out;
    const bool ok = parseHciAdvertising(pkt, sizeof pkt, 0, out);
    {   // Raw Wi-Fi: captured packets built by hand, through the same code the adapter feeds.
        auto packet = [](uint8_t subtype, const uint8_t* to, const uint8_t* from, const std::vector<uint8_t>& body, int8_t rssi, uint16_t freq) {
            // radiotap: flags, channel, signal present; then the 24-byte 802.11 header
            std::vector<uint8_t> p = {0, 0, 14, 0, 0x2A, 0, 0, 0, 0x00, 0, (uint8_t)freq, (uint8_t)(freq >> 8), 0xA0, 0x00};
            p.push_back((uint8_t)rssi); p[2] = (uint8_t)p.size();
            p.push_back((uint8_t)(subtype << 4)); p.push_back(0); p.push_back(0); p.push_back(0);
            p.insert(p.end(), to, to + 6); p.insert(p.end(), from, from + 6); p.insert(p.end(), from, from + 6);
            p.push_back(0); p.push_back(0);
            p.insert(p.end(), body.begin(), body.end());
            return p;
        };
        auto beacon = [](const char* ssid, bool privacy, std::initializer_list<uint8_t> extra) {
            std::vector<uint8_t> b(12, 0); b[10] = privacy ? 0x11 : 0x01;
            b.push_back(0); b.push_back((uint8_t)std::strlen(ssid)); b.insert(b.end(), ssid, ssid + std::strlen(ssid));
            b.push_back(3); b.push_back(1); b.push_back(6);
            b.insert(b.end(), extra);
            return b;
        };
        const uint8_t ALL[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}, AP1[6] = {0x02,0x11,0x22,0x00,0x00,0x01}, AP2[6] = {0x02,0x99,0x88,0x00,0x00,0x02}, AP3[6] = {0x02,0x55,0x44,0x00,0x00,0x03};
        const std::initializer_list<uint8_t> WPA2 = {48,20, 1,0, 0x00,0x0F,0xAC,4, 1,0, 0x00,0x0F,0xAC,4, 1,0, 0x00,0x0F,0xAC,2, 0,0};
        const std::initializer_list<uint8_t> WPA3 = {48,20, 1,0, 0x00,0x0F,0xAC,4, 1,0, 0x00,0x0F,0xAC,4, 1,0, 0x00,0x0F,0xAC,8, 0,0};
        RawWifi::DeauthWatch watch; std::map<uint64_t, uint32_t> sent; std::vector<Observation> got; ContactStore st;
        auto feed = [&](const std::vector<uint8_t>& p, uint32_t t) { got.clear(); RawWifi::observe(p.data(), p.size(), t, watch, sent, got); for (const Observation& o : got) st.ingest(o); return got.size(); };
        RawWifi::Frame f; { const auto p = packet(8, ALL, AP1, beacon("CorpNet", true, WPA3), -47, 2437); RawWifi::parseCaptured(p.data(), p.size(), f); }
        RawWifi::Network n; RawWifi::parseBeacon(f, n);
        std::printf("raw beacon: ok=%d signal=%d channel=%u name=%s security=%s\n", (int)f.ok, (int)f.rssi, (unsigned)n.channel, n.ssid.c_str(), RawWifi::securityName(n.security));
        feed(packet(8, ALL, AP1, beacon("CorpNet", true, WPA3), -47, 2437), 1000);
        const size_t again = feed(packet(8, ALL, AP1, beacon("CorpNet", true, WPA3), -47, 2437), 1200);
        std::printf("raw beacon heard again 0.2 s later: passed on %u time(s)\n", (unsigned)again);
        feed(packet(8, ALL, AP2, beacon("CorpNet", true, WPA2), -40, 2437), 3000);        // same name, another maker, weaker encryption
        feed(packet(8, ALL, AP3, beacon("CorpNet", false, {}), -38, 2437), 3500);         // same name, open
        for (const Contact& k : st.all()) std::printf("raw twin check: %s %s %s\n", macStr(k.mac).c_str(), detectionTypeName(k.type), k.label.c_str());
        size_t flagged = 0; uint32_t t = 10000;
        for (int i = 0; i < 12; i++, t += 100) flagged += feed(packet(12, AP3, AP1, {7, 0}, -50, 2437), t);     // 12 deauths in 1.2 s
        std::printf("raw deauth: 12 frames from one sender -> %u report(s)", (unsigned)flagged);
        if (const Contact* k = st.find(Radio::WIFI, AP1)) std::printf(", %s now %s: %s", macStr(k->mac).c_str(), detectionTypeName(k->type), k->label.c_str());
        std::printf("\n");
        flagged = 0; for (int i = 0; i < 30; i++, t += 100) flagged += feed(packet(12, AP3, AP1, {7, 0}, -50, 2437), t);
        std::printf("raw deauth: 30 more in the next 3 s -> %u more report(s)\n", (unsigned)flagged);
        std::vector<uint8_t> junk = {0, 0, 200, 0, 1, 2, 3};
        RawWifi::parseCaptured(junk.data(), junk.size(), f);
        std::printf("raw junk packet: ok=%d\n", (int)f.ok);
    }
    {   // RING, against stand-in tags.
        std::vector<std::string> w;
        const Ring::Result a = ringAgainst({{0x10, 0x08, "7DFC9001-7D1C-4951-86AA-8D9728F8D66C"}}, true, &w);
        std::printf("ring an AirTag: %s;", Ring::title(a)); for (const auto& s : w) std::printf(" %s", s.c_str()); std::printf("\n");
        w.clear();
        const Ring::Result d = ringAgainst({{0x20, 0x28, "8E0C0001-1D68-FB92-BF61-48377421680E"}}, true, &w);
        std::printf("ring a DULT tag: %s;", Ring::title(d)); for (const auto& s : w) std::printf(" [%s]", s.c_str()); std::printf("\n");
        std::printf("ring a tag near its owner: %s\n", Ring::title(ringAgainst({{0x10, 0x08, "7DFC9001-7D1C-4951-86AA-8D9728F8D66C"}}, false, nullptr)));
        std::printf("ring something with no sound service: %s\n", Ring::title(ringAgainst({{0x10, 0x08, "0000FFF1-0000-1000-8000-00805F9B34FB"}}, true, nullptr)));
        std::printf("address type and connectable read from the advert: %d %d, %d %d\n", (int)out.size() > 0 && out[0].randomAddr, (int)out.size() > 0 && out[0].connectable,
                    (int)out.size() > 1 && out[1].randomAddr, (int)out.size() > 1 && out[1].connectable);
    }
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
    if (cmd == "sound") i = argc;                       // its arguments are not options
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
    if (cmd == "awake") {                               // try the keep-awake request and say how it went
        KeepAwake k; const std::string no = k.start();
        if (no.empty()) std::printf("keep awake: granted (%s blocked)%s\n", k.got.c_str(), k.got == "idle-sleep only" ? ". For the full lock, run: sudo make install" : ".");
        else std::printf("keep awake: NOT granted: %s\n", no.c_str());
        return no.empty() ? 0 : 1;
    }
    if (cmd == "battery") { std::string why; const int b = batteryPercent(&why); std::printf("battery: %s\n", why.c_str()); return b >= 0 ? 0 : 1; }
    if (cmd == "sound") {                               // sound NAME: play it;  sound NAME FILE.wav: write it
        if (argc < 3) return usage();
        for (int i = 0; i < (int)Sfx::COUNT; i++) if (argv[2] == std::string(sfxName((Sfx)i))) {
            if (argc >= 4) { const auto pcm = synth((Sfx)i); if (!writeWav(argv[3], pcm)) return 1;
                             int loud = 0; for (int16_t x : pcm) if (x > 8000 || x < -8000) loud++;
                             std::printf("%s %u samples %s\n", argv[2], (unsigned)pcm.size(), loud > 20 ? "audible" : "SILENT"); return 0; }
            Sound snd; std::string e;
            if (!snd.open(dataDir(), e)) { std::fprintf(stderr, "atomwatch: no sound (%s)\n", e.c_str()); return 1; }
            snd.verbose = true;
            std::printf("playing %s on %s\n", argv[2], snd.device().empty() ? "the system default output" : snd.device().c_str());
            std::fflush(stdout);
            usleep(700000);                             // let the sound chip wake
            snd.play((Sfx)i); usleep(2000000); return 0;
        }
        return usage();
    }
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
        if (cmd == "flowtest") return flowTest(obs);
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
        {   // a screen reached by using the app: drawn by the app
            Canvas via;
            if (renderViaApp(screen, replay, via)) {
                if (!via.writePng(out)) { std::fprintf(stderr, "atomwatch: cannot write %s\n", out.c_str()); return 1; }
                std::printf("%s %dx%d %08x\n", screen.c_str(), Canvas::W, Canvas::H, via.hash());
                return 0;
            }
        }
        {   // the hue the app itself would give this screen
            const bool card = screen == "alert" || screen == "beacon" || screen == "info" || screen == "beaconinfo";
            const App::Screen as = screen == "boot" ? App::Screen::BOOT : screen == "home" ? App::Screen::HOME : screen == "log" ? App::Screen::LOG
                                 : screen == "hunt" ? App::Screen::HUNT : screen == "device" ? App::Screen::ALERT : card ? App::Screen::ALERT : App::Screen::SETTINGS;
            Pal::setHue(App::hueFor(as, card, 0));
        }
        Canvas c;
        if (screen == "boot") drawBoot(c, ui);
        else if (screen == "home") drawHome(c, ui, store);
        else if (screen == "log") drawLog(c, ui, store.flagged());
        else if (screen == "alert") drawAlert(c, ui, store);
        else if (screen == "hunt") { const Contact* k = store.latestFlagged(); if (k) { ui.huntDbm = k->rssi; ui.huntTrend = 1; } drawHunt(c, ui, k); }
        else if (screen == "info") drawInfo(c, ui, store.latestFlagged());
        else if (screen == "beacon" || screen == "beaconinfo") {   // a retail beacon's card and its info page
            const Contact* b = nullptr;
            for (const Contact& k : store.all()) if (k.beacon.have) { b = &k; break; }
            if (!b) return usage();
            if (screen == "beacon") drawAlert(c, ui, store, b); else drawInfo(c, ui, b);
        }
        else if (screen == "name") drawTextEntry(c, "NAME THIS OWNER", "ALL BEACONS WITH UUID A70B11C2-D3E4...", "WALMART", "ENTER:SAVE   BACKSPACE:DELETE   ESC:CANCEL");
        else if (screen == "device") {                  // the card of an ordinary, unflagged device
            const Contact* plain = nullptr;
            for (const Contact& k : store.all()) if (k.type == DetectionType::UNKNOWN) { plain = &k; break; }
            if (!plain) return usage();
            drawAlert(c, ui, store, plain);
        }
        else if (screen == "settings") drawSettings(c, {{"ALERTS", "ON"}, {"SOUND", "ON"}, {"SCREEN", "GREEN+AMBER"}, {"QUIET FOR", "30 MIN"}, {"ALERT FILTER", "LIKELY+"}, {"TYPES", "1 OFF  >"}, {"MY ALERTS", "2 SET  >"},
                                                         {"ALERT TIME", "6 S"}, {"TRACKERS", "LOG ONLY"}, {"WI-FI SCAN", "15 S"},
                                                         {"UNIGNORE ALL", "2"}, {"UNWATCH ALL", "0"}}, select);
        else if (screen == "confirm") drawConfirm(c, "EXIT ATOMWATCH?", "OK  EXIT THE APP\nP  POWER OFF\nOTHER KEY  STAY");
        else return usage();
        if (!c.writePng(out)) { std::fprintf(stderr, "atomwatch: cannot write %s\n", out.c_str()); return 1; }
        std::printf("%s %dx%d %08x\n", screen.c_str(), Canvas::W, Canvas::H, c.hash());
        return 0;
    }
    return usage();
}
