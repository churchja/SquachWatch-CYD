// ATOMWATCH command line. New code for this fork (GPL-3.0-or-later).
//   atomwatch classify --replay FILE
//   atomwatch render boot|home|log|alert --replay FILE --out FILE.png [--select N]
#include <cstdio>
#include <cstring>
#include <string>
#include "canvas.h"
#include "model.h"
#include "replay.h"
#include "ui.h"
#include "signatures.h"

static int usage() {
    std::fprintf(stderr,
        "usage: atomwatch classify --replay FILE\n"
        "       atomwatch render boot|home|log|alert --replay FILE --out FILE.png [--select N]\n");
    return 2;
}

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string cmd = argv[1];
    std::string screen, replay, out;
    int select = 0;
    int i = 2;
    if (cmd == "render") { if (argc < 3) return usage(); screen = argv[2]; i = 3; }
    for (; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--replay" && i + 1 < argc) replay = argv[++i];
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--select" && i + 1 < argc) select = std::atoi(argv[++i]);
        else return usage();
    }

    std::vector<Observation> obs;
    ContactStore store;
    UiCtx ui;
    ui.selected = select;
    if (!replay.empty()) {
        std::string err;
        if (!loadReplay(replay, obs, err)) { std::fprintf(stderr, "atomwatch: %s\n", err.c_str()); return 1; }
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
