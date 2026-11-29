#include "ui.h"
#include "signatures.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>

using namespace Pal;

static std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
static std::string fmt(const char* f, ...) {
    char b[96]; va_list ap; va_start(ap, f); std::vsnprintf(b, sizeof b, f, ap); va_end(ap); return b;
}
static std::string clockAt(const UiCtx& u, uint32_t tMs) {
    const int m = (u.clockMin + (int)(tMs / 60000)) % (24 * 60);
    return fmt("%02d:%02d", m / 60, m % 60);
}
static std::string clip(std::string s, size_t n) { if (s.size() > n) s.resize(n); return s; }
static std::string upper(std::string s) { for (char& ch : s) if (ch >= 'a' && ch <= 'z') ch -= 32; return s; }

static void header(Canvas& c, const std::string& left, const std::string& right, Rgb fg = GREEN, Rgb rule = DIM) {
    c.text(6, 3, left, fg, 2);
    c.textRight(Canvas::W - 6, 3, right, fg, 2);
    c.hline(0, 21, Canvas::W, rule);
}
static void footer(Canvas& c, const std::string& hints, Rgb fg = SOFT, Rgb rule = DIM) {
    c.hline(0, Canvas::H - 14, Canvas::W, rule);
    c.text(6, Canvas::H - 10, hints, fg, 1);
}

// An ellipse outline turned by `deg` about its centre.
static void orbit(Canvas& c, int cx, int cy, int rx, int ry, double deg, Rgb col) {
    const double r = deg * M_PI / 180.0, cs = std::cos(r), sn = std::sin(r);
    const int steps = 10 * rx;
    for (int i = 0; i < steps; i++) {
        const double a = 2.0 * M_PI * i / steps, x = rx * std::cos(a), y = ry * std::sin(a);
        c.px(cx + (int)std::lround(x * cs - y * sn), cy + (int)std::lround(x * sn + y * cs), col);
    }
}

// The small storybook bee: round head, tapered striped body angled down-left,
// two leaf wings, curled antennae. About 40 px across.
static void bee(Canvas& c, int x, int y) {
    orbit(c, x + 9, y + 9, 11, 5, 35, GREEN);                 // rear wing
    orbit(c, x + 19, y + 6, 10, 5, 80, GREEN);                // front wing
    for (int i = 0; i < 16; i++) {                            // tapered body, tail to shoulder
        const int r = 3 + i * 5 / 15;
        c.fillEllipse(x + 4 + i, y + 33 - i, r, r, PANEL);
    }
    for (int i = 0; i < 16; i++) {
        const int r = 3 + i * 5 / 15;
        c.ellipse(x + 4 + i, y + 33 - i, r, r, (i / 3) % 2 ? GREEN : PANEL);
    }
    c.line(x + 1, y + 37, x - 3, y + 41, GREEN);              // stinger
    c.fillEllipse(x + 28, y + 16, 10, 10, PANEL);             // head
    c.ellipse(x + 28, y + 16, 10, 10, GREEN);
    c.fillEllipse(x + 25, y + 16, 1, 2, GREEN);               // eyes
    c.fillEllipse(x + 32, y + 15, 1, 2, GREEN);
    c.line(x + 26, y + 21, x + 28, y + 22, GREEN); c.line(x + 28, y + 22, x + 31, y + 21, GREEN);  // smile
    c.line(x + 25, y + 7, x + 24, y + 1, GREEN);  c.line(x + 24, y + 1, x + 27, y, GREEN);         // antennae
    c.line(x + 31, y + 7, x + 34, y + 2, GREEN);  c.line(x + 34, y + 2, x + 37, y + 3, GREEN);
}

void drawBoot(Canvas& c, const UiCtx&) {
    c.clear(BG);
    const int cx = 62, cy = 92;
    c.ellipse(cx, cy, 54, 54, DIM);
    for (double d : {0.0, 60.0, 120.0}) orbit(c, cx, cy, 46, 16, d, GREEN);
    c.fillEllipse(cx, cy, 6, 6, GREEN);
    c.fillEllipse(cx + 46, cy, 3, 3, AMBER);
    c.fillEllipse(cx - 23, cy - 40, 3, 3, AMBER);
    c.fillEllipse(cx - 23, cy + 40, 3, 3, AMBER);
    bee(c, 78, 22);

    const int x = 132;
    c.text(x, 26, "ATOMWATCH", GREEN, 3);
    c.text(x, 54, "SURVEILLANCE DETECTOR", SOFT, 1);
    c.text(x, 64, "REV 0.1", SOFT, 1);
    c.hline(x, 78, Canvas::W - x - 8, DIM);
    c.text(x, 86,  "RADIO ............. OK", GREEN, 1);
    c.text(x, 98,  "SIGNATURES ........ LOADED", GREEN, 1);
    c.text(x, 110, "CLOCK ............. OK", GREEN, 1);
    c.text(x, 128, "PRESS ANY KEY", AMBER, 2);
    c.scanlines();
}

void drawHome(Canvas& c, const UiCtx& u, const ContactStore& s) {
    c.clear(BG);
    header(c, "ATOMWATCH", (u.battery >= 0 ? fmt("%d%% ", u.battery) : std::string()) + clockAt(u, u.nowMs));

    const int cx = 62, cy = 88, R = 50;
    for (int r : {R, 33, 17}) c.ellipse(cx, cy, r, r, DIM);
    c.hline(cx - R, cy, 2 * R + 1, DIM); c.vline(cx, cy - R, 2 * R + 1, DIM);
    const double sweep = (u.nowMs % 4000) / 4000.0 * 2.0 * M_PI - M_PI / 2;
    c.line(cx, cy, cx + (int)std::lround(R * std::cos(sweep)), cy + (int)std::lround(R * std::sin(sweep)), GREEN);
    for (const Contact& k : s.all()) {
        // Bearing is NOT known: the angle is only a stable spread from the address.
        // Distance from the centre is signal strength (stronger = closer in).
        uint32_t hsh = 2166136261u;
        for (int b = 0; b < 6; b++) { hsh ^= k.mac[b]; hsh *= 16777619u; }
        const double ang = ((hsh >> 8) % 360) * M_PI / 180.0;
        int rr = (-(int)k.rssi - 35) * R / 60; if (rr < 6) rr = 6; if (rr > R - 4) rr = R - 4;
        const int bx = cx + (int)std::lround(rr * std::cos(ang)), by = cy + (int)std::lround(rr * std::sin(ang));
        const Severity sv = severityOf(k.type);
        if (sv == Severity::ORDINARY) c.fillEllipse(bx, by, 1, 1, GREEN);
        else c.fillRect(bx - 2, by - 2, 5, 5, sv == Severity::ATTACK ? RED : AMBER);
    }

    const int x = 128, xr = Canvas::W - 8;
    auto row = [&](int y, const char* label, unsigned n, Rgb col) {
        c.text(x, y, label, col, 2); c.textRight(xr, y, fmt("%03u", n), col, 2);
    };
    row(30, "WI-FI", s.countRadio(Radio::WIFI), GREEN);
    row(50, "BLUETOOTH", s.countRadio(Radio::BLE), GREEN);
    row(70, "DRONES", s.countType(DetectionType::DRONE), GREEN);
    row(90, "FLAGGED", s.countFlagged(), AMBER);
    c.hline(x, 112, xr - x, DIM);
    if (const Contact* k = s.latestFlagged())
        c.text(x, 120, fmt("LAST: %s %d dBm", shortKind(k->type), (int)k->rssi), SOFT, 1);
    else
        c.text(x, 120, "LAST: NOTHING FLAGGED", SOFT, 1);
    c.text(x, 134, u.status, SOFT, 1);

    footer(c, "L:LOG   ESC:EXIT");
    c.scanlines();
}

void drawLog(Canvas& c, const UiCtx& u, const ContactStore& s) {
    c.clear(BG);
    const auto f = s.flagged();
    header(c, "CONTACT LOG", fmt("%u/%u", (unsigned)f.size(), (unsigned)s.all().size()));
    c.text(6, 25, "TIME", SOFT, 1); c.text(78, 25, "KIND", SOFT, 1);
    c.text(198, 25, "MATCH", SOFT, 1); c.textRight(Canvas::W - 6, 25, "SIG", SOFT, 1);
    const int rows = 6, rowH = 19, y0 = 36;
    for (int i = 0; i < rows && i < (int)f.size(); i++) {
        const Contact& k = *f[i];
        const int y = y0 + i * rowH;
        const bool sel = i == u.selected;
        const Severity sv = severityOf(k.type);
        Rgb fg = GREEN, kindCol = sv == Severity::ATTACK ? RED : AMBER;
        if (sel) { c.fillRect(0, y - 1, Canvas::W, rowH - 1, GREEN); fg = BG; kindCol = BG; }
        c.text(6, y, clockAt(u, k.lastMs), fg, 2);
        c.text(78, y, clip(shortKind(k.type), 9), kindCol, 2);
        c.text(198, y + 4, clip(upper(k.label), 12), fg, 1);
        c.textRight(Canvas::W - 6, y, fmt("%d", (int)k.rssi), fg, 2);
    }
    if (f.empty()) c.textCenter(Canvas::W / 2, 80, "NOTHING FLAGGED YET", SOFT, 2);
    footer(c, "ARROWS:MOVE  OK:OPEN  ESC:BACK");
    c.scanlines();
}

void drawAlert(Canvas& c, const UiCtx&, const ContactStore& s, const Contact* k) {
    if (!k) k = s.latestFlagged();
    if (!k) { c.clear(BG); c.textCenter(Canvas::W / 2, 76, "ALL CLEAR", GREEN, 2); c.scanlines(); return; }
    const bool attack = severityOf(k->type) == Severity::ATTACK;
    const Rgb fg = attack ? RED : AMBER, bg = attack ? REDBG : AMBERBG;
    c.clear(bg);
    c.fillRect(0, 0, Canvas::W, 24, fg);
    c.textCenter(Canvas::W / 2, 4, fmt("!! %s NEARBY !!", shortKind(k->type)), bg, 2);
    c.rect(0, 0, Canvas::W, Canvas::H, fg); c.rect(1, 1, Canvas::W - 2, Canvas::H - 2, fg);

    const int x = 10, xr = Canvas::W - 10;
    auto row = [&](int y, const char* label, const std::string& v) {
        c.text(x, y, label, fg, 2); c.textRight(xr, y, clip(v, 18), fg, 2);
    };
    row(32, "TYPE", detectionTypeName(k->type));
    if (k->type == DetectionType::DRONE && k->rid.haveBasic) row(51, "SERIAL", clip(k->rid.serial, 16));
    else row(51, "MATCH", upper(k->label));
    if (k->type == DetectionType::DRONE && k->rid.haveLoc) row(70, "ALTITUDE", fmt("%d M", (int)std::lround(k->rid.altM)));
    else row(70, "SEEN", fmt("%u TIME%s", k->seen, k->seen == 1 ? "" : "S"));
    const char* conf = k->conf == Confidence::HIGH_CONF ? "SURE" : k->conf == Confidence::MED_CONF ? "LIKELY" : "MAYBE";
    row(89, "CONFIDENCE", conf);

    c.text(x, 112, "SIGNAL", fg, 2);
    int lit = (100 + (int)k->rssi) / 6; if (lit < 0) lit = 0; if (lit > 10) lit = 10;   // -100 dBm = 0, -40 = 10
    const int bx = 90, bw = 14, gap = 3;
    for (int i = 0; i < 10; i++) {
        if (i < lit) c.fillRect(bx + i * (bw + gap), 112, bw, 14, fg);
        else c.rect(bx + i * (bw + gap), 112, bw, 14, fg);
    }
    c.textRight(xr, 112, fmt("%d", (int)k->rssi), fg, 2);
    footer(c, "H:HUNT  W:WATCH  I:IGNORE  M:MORE INFO", fg, fg);
    c.scanlines();
}
