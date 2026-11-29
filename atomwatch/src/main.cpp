// ATOMWATCH command line. New code for this fork (GPL-3.0-or-later).
//   atomwatch classify --replay FILE
//   atomwatch render boot|home|log|alert --replay FILE --out FILE.png [--select N]
//   atomwatch run --replay FILE [--fb /dev/fb_lcd] [--geometry WxHxBPP] [--keys /dev/input/eventN] [--frames N]
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <string>
#include "canvas.h"
#include "device.h"
#include "model.h"
#include "replay.h"
#include "ui.h"
#include "signatures.h"

static int usage() {
    std::fprintf(stderr,
        "usage: atomwatch classify --replay FILE\n"
        "       atomwatch render boot|home|log|alert --replay FILE --out FILE.png [--select N]\n"
        "       atomwatch run --replay FILE [--fb /dev/fb_lcd] [--geometry WxHxBPP] [--keys DEV] [--frames N]\n");
    return 2;
}

static volatile sig_atomic_t stopping = 0;
static void onSignal(int) { stopping = 1; }

// The on-device loop. Replay observations arrive in real time, so the counts climb as you watch.
static int runDevice(const std::vector<Observation>& obs, const std::string& fbPath, const std::string& geometry,
                     const std::string& keyPath, int maxFrames) {
    Framebuffer fb; Keyboard kb; std::string err;
    if (!fb.open(fbPath, geometry, err)) { std::fprintf(stderr, "atomwatch: %s\n", err.c_str()); return 1; }
    std::fprintf(stderr, "atomwatch: screen %s: %s\n", fbPath.c_str(), fb.describe().c_str());
    const bool keys = kb.open(keyPath, err);
    if (keys) std::fprintf(stderr, "atomwatch: keys %s\n", kb.path().c_str());
    else std::fprintf(stderr, "atomwatch: no keyboard (%s); showing screens only\n", err.c_str());
    std::signal(SIGINT, onSignal); std::signal(SIGTERM, onSignal);

    enum class Screen { BOOT, HOME, LOG, ALERT } screen = Screen::BOOT;
    ContactStore store; UiCtx ui; Canvas c;
    size_t next = 0; const Contact* opened = nullptr;
    const int frameMs = 200;
    for (int frame = 0; !stopping && (maxFrames <= 0 || frame < maxFrames); frame++) {
        ui.nowMs = (uint32_t)frame * frameMs;
        while (next < obs.size() && obs[next].tMs <= ui.nowMs) store.ingest(obs[next++]);
        const int rows = (int)store.flagged().size();
        if (ui.selected >= rows) ui.selected = rows > 0 ? rows - 1 : 0;
        switch (screen) {
            case Screen::BOOT:  drawBoot(c, ui); break;
            case Screen::HOME:  drawHome(c, ui, store); break;
            case Screen::LOG:   drawLog(c, ui, store); break;
            case Screen::ALERT: drawAlert(c, ui, store, opened); break;
        }
        fb.show(c);
        const Key k = keys ? kb.poll(frameMs) : (usleep(frameMs * 1000), Key::NONE);
        if (k == Key::NONE) { if (!keys && frame == 15) screen = Screen::HOME; continue; }
        if (k == Key::QUIT) break;
        if (screen == Screen::BOOT) { screen = Screen::HOME; continue; }
        if (screen == Screen::HOME) {
            if (k == Key::L) screen = Screen::LOG;
        } else if (screen == Screen::LOG) {
            if (k == Key::UP && ui.selected > 0) ui.selected--;
            else if (k == Key::DOWN && ui.selected + 1 < rows && ui.selected < 5) ui.selected++;
            else if (k == Key::OK && rows > 0) { opened = store.flagged()[ui.selected]; screen = Screen::ALERT; }
            else if (k == Key::BACK || k == Key::L || k == Key::S) screen = Screen::HOME;
        } else if (screen == Screen::ALERT) {
            screen = Screen::LOG;
        }
    }
    if (maxFrames <= 0) { Canvas blank; blank.clear(Rgb{0, 0, 0}); fb.show(blank); }   // leave the screen dark on exit
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string cmd = argv[1];
    std::string screen, replay, out, fbPath = "/dev/fb_lcd", geometry, keyPath;
    int select = 0, frames = 0;
    int i = 2;
    if (cmd == "render") { if (argc < 3) return usage(); screen = argv[2]; i = 3; }
    for (; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--replay" && i + 1 < argc) replay = argv[++i];
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--select" && i + 1 < argc) select = std::atoi(argv[++i]);
        else if (a == "--fb" && i + 1 < argc) fbPath = argv[++i];
        else if (a == "--geometry" && i + 1 < argc) geometry = argv[++i];
        else if (a == "--keys" && i + 1 < argc) keyPath = argv[++i];
        else if (a == "--frames" && i + 1 < argc) frames = std::atoi(argv[++i]);
        else return usage();
    }

    std::vector<Observation> obs;
    ContactStore store;
    UiCtx ui;
    ui.selected = select;
    if (!replay.empty()) {
        std::string err;
        if (!loadReplay(replay, obs, err)) { std::fprintf(stderr, "atomwatch: %s\n", err.c_str()); return 1; }
        if (cmd == "run") return runDevice(obs, fbPath, geometry, keyPath, frames);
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
        else return usage();
        if (!c.writePng(out)) { std::fprintf(stderr, "atomwatch: cannot write %s\n", out.c_str()); return 1; }
        std::printf("%s %dx%d %08x\n", screen.c_str(), Canvas::W, Canvas::H, c.hash());
        return 0;
    }
    return usage();
}
