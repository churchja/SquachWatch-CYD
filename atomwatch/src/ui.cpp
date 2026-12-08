#include "ui.h"
#include <cstring>
#include "bee_bitmap.h"
#include "signatures.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <vector>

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

// The bee, from this fork's own drawing (see bee_bitmap.h).
static void bee(Canvas& c, int x, int y) {
    const Rgb pal[3] = {BG, PANEL, GREEN};
    c.blit2(x, y, BEE_W, BEE_H, BEE_BITS, pal);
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
    bee(c, 74, 14);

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
    if (u.spamCount > 0) c.text(x, 134, fmt("SPAM FLOOD: %d FAKE TRACKER TAGS, NOT LISTED", u.spamCount), RED, 1);
    else if (u.quietLeftMin > 0) c.text(x, 134, fmt("ALERTS QUIET FOR %d MORE MIN  (S: SETTINGS)", u.quietLeftMin), AMBER, 1);
    else c.text(x, 134, u.status, SOFT, 1);

    footer(c, s.latestFlagged() ? "OK:LAST  D:SCAN  B:BEACONS  L:LISTS  S:SET  ESC:EXIT" : "OK:ALL  D:SCAN  B:BEACONS  L:LISTS  S:SET  ESC:EXIT");
    c.scanlines();
}

void drawLog(Canvas& c, const UiCtx& u, const std::vector<const Contact*>& f, const std::string& title) {
    c.clear(BG);
    // The six lists as a strip of tabs, the showing one inverted; left and right step along it.
    static const char* const TABS[6][2] = {{"FLAGGED", "FLAGGED"}, {"ALL DEVICES", "ALL"}, {"WI-FI", "WI-FI"}, {"BLUETOOTH", "BT"}, {"BEACONS", "BEACONS"}, {"IGNORED", "IGNORED"}};
    int tx = 4;
    for (const auto& t : TABS) {
        const int w = (int)std::strlen(t[1]) * 6 + 8;
        if (title == t[0]) { c.fillRect(tx, 3, w, 15, GREEN); c.text(tx + 4, 7, t[1], BG, 1); }
        else c.text(tx + 4, 7, t[1], SOFT, 1);
        tx += w + 2;
    }
    if (!f.empty()) c.textRight(Canvas::W - 4, 7, fmt(u.listHeld ? "HELD %d/%u" : "%d/%u", u.selected + 1, (unsigned)f.size()), GREEN, 1);
    c.hline(0, 21, Canvas::W, DIM);
    c.text(6, 25, "TIME", SOFT, 1); c.text(78, 25, "KIND", SOFT, 1);
    c.text(193, 25, "WHAT", SOFT, 1); c.textRight(Canvas::W - 16, 25, "SIG", SOFT, 1);
    const int rows = 6, rowH = 19, y0 = 36;
    for (int i = 0; i < rows && u.logTop + i < (int)f.size(); i++) {
        const Contact& k = *f[u.logTop + i];
        const int y = y0 + i * rowH;
        const bool sel = u.logTop + i == u.selected;
        const Severity sv = severityOf(k.type);
        Rgb fg = GREEN, kindCol = sv == Severity::ATTACK ? RED : sv == Severity::FLAGGED ? AMBER : SOFT;
        if (sel) { c.fillRect(0, y - 1, Canvas::W, rowH - 1, GREEN); fg = BG; kindCol = BG; }
        c.text(6, y, clockAt(u, k.lastMs), fg, 2);
        c.text(78, y, k.type != DetectionType::UNKNOWN ? clip(kindOf(k), 9) : k.radio == Radio::BLE ? "BT" : "WI-FI", kindCol, 2);
        if (k.watched) c.text(186, y + 4, "W", fg, 1);
        c.text(193, y + 4, clip(upper(titleOf(k)), 13), fg, 1);
        c.textRight(Canvas::W - 6, y, fmt("%d", (int)k.rssi), fg, 2);
    }
    if (f.empty()) c.textCenter(Canvas::W / 2, 80, title == "FLAGGED" ? "NOTHING FLAGGED YET" : title == "IGNORED" ? "NOTHING IGNORED" : title == "WI-FI" ? "NO WI-FI HEARD YET" : title == "BLUETOOTH" ? "NO BLUETOOTH HEARD YET" : title == "BEACONS" ? "NO BEACONS HEARD YET" : "NO DEVICES NEARBY", SOFT, 2);
    if (u.logTop > 0) c.text(Canvas::W - 12, 25, "^", SOFT, 1);                                   // more above
    if (u.logTop + rows < (int)f.size()) c.text(Canvas::W - 12, Canvas::H - 24, "v", SOFT, 1);     // more below
    footer(c, u.listHeld ? "ORDER HELD. TOP ROW:LIVE AGAIN  OK:OPEN  ESC:BACK" : "LEFT/RIGHT:OTHER LISTS  OK:OPEN CARD  ESC:BACK");
    c.scanlines();
}

void drawAlert(Canvas& c, const UiCtx& u, const ContactStore& s, const Contact* k) {
    if (!k) k = s.latestFlagged();
    if (!k) { c.clear(BG); c.textCenter(Canvas::W / 2, 76, "ALL CLEAR", GREEN, 2); c.scanlines(); return; }
    const Severity sv = severityOf(k->type);
    const bool attack = sv == Severity::ATTACK, plain = sv == Severity::ORDINARY;   // plain: an ordinary device, opened from a list
    const Rgb fg = attack ? RED : plain ? GREEN : AMBER, bg = attack ? REDBG : plain ? PANEL : AMBERBG;
    c.clear(bg);
    c.fillRect(0, 0, Canvas::W, 24, fg);
    c.textCenter(Canvas::W / 2, 4, plain ? fmt("%s DEVICE", kindOf(*k)) : fmt("!! %s NEARBY !!", shortKind(k->type)), bg, 2);
    c.rect(0, 0, Canvas::W, Canvas::H, fg); c.rect(1, 1, Canvas::W - 2, Canvas::H - 2, fg);
    if (u.cardCount > 1) {                              // others to step to with the arrows
        c.text(5, 4, "^", bg, 1); c.text(5, 13, "v", bg, 1);
        c.textRight(Canvas::W - 5, 9, fmt("%d/%d", u.cardPos, u.cardCount), bg, 1);
    }

    const int x = 10, xr = Canvas::W - 10;
    auto row = [&](int y, const char* label, const std::string& v) {
        const std::string val = clip(v, 18);
        c.text(x, y, label, fg, 2); c.textRight(xr, y, val, fg, 2);
        // a dotted leader from the label out to its value, as on an instrument panel
        const int from = x + (int)std::strlen(label) * 12 + 4, to = xr - (int)val.size() * 12 - 4;
        for (int dx = from; dx < to; dx += 4) c.px(dx, y + 12, fg);
    };
    const bool bcn = k->type == DetectionType::IBEACON && k->beacon.have;
    if (bcn && !k->beaconName.empty()) row(32, "OWNER", k->beaconName);
    else row(32, "TYPE", plain ? "NOT FLAGGED" : detectionTypeName(k->type));
    if (bcn) {                                          // a beacon's card is about which one it is and how near
        row(51, "SITE / UNIT", fmt("%u / %u", k->beacon.major, k->beacon.minor));
        const unsigned same = s.countBeaconUuid(k->beacon.uuid);
        row(70, "SAME OWNER", same > 1 ? fmt("%u IN RANGE", same) : std::string("ONLY THIS ONE"));
        const double m = beaconMetres(k->beacon, k->rssi);
        row(89, "DISTANCE", m < 0 ? std::string("UNKNOWN") : m < 1 ? std::string("UNDER 1 M") : fmt("ABOUT %d M", (int)std::lround(m)));
    } else {
    if (k->type == DetectionType::DRONE && k->rid.haveBasic) row(51, "SERIAL", clip(k->rid.serial, 16));
    else if (plain && k->name.empty() && k->looksLike) row(51, "LOOKS LIKE", looksLikeName(k->looksLike));
    else if (plain) row(51, k->name.empty() ? "ADDR" : "NAME", upper(titleOf(*k)));
    else row(51, "MATCH", upper(k->label));
    if (k->type == DetectionType::DRONE && k->rid.haveLoc) row(70, "ALTITUDE", fmt("%d M", (int)std::lround(k->rid.altM)));
    else row(70, "SEEN", fmt("%u TIME%s", k->seen, k->seen == 1 ? "" : "S"));
    const char* conf = k->conf == Confidence::HIGH_CONF ? "SURE" : k->conf == Confidence::MED_CONF ? "LIKELY" : "MAYBE";
    if (plain) row(89, "LAST HEARD", clockAt(u, k->lastMs)); else row(89, "CONFIDENCE", conf);
    }

    c.text(x, 112, "SIGNAL", fg, 2);
    int lit = (100 + (int)k->rssi) / 6; if (lit < 0) lit = 0; if (lit > 10) lit = 10;   // -100 dBm = 0, -40 = 10
    const int bx = 90, bw = 14, gap = 3;
    for (int i = 0; i < 10; i++) {
        if (i < lit) c.fillRect(bx + i * (bw + gap), 112, bw, 14, fg);
        else c.rect(bx + i * (bw + gap), 112, bw, 14, fg);
    }
    c.textRight(xr, 112, fmt("%d", (int)k->rssi), fg, 2);
    if (!u.notice.empty()) c.textCenter(Canvas::W / 2, 134, u.notice, fg, 2);
    else if (k->ignored) c.textCenter(Canvas::W / 2, 138, "ON YOUR IGNORE LIST", fg, 1);
    else if (k->snoozeUntilMs > u.nowMs) c.textCenter(Canvas::W / 2, 138, fmt("SNOOZED FOR %u MORE MIN", (unsigned)((k->snoozeUntilMs - u.nowMs + 59999) / 60000)), fg, 1);
    else if (k->watched) c.textCenter(Canvas::W / 2, 138, "WATCHING THIS DEVICE", fg, 1);
    footer(c, k->ignored ? "H:HUNT  I:STOP IGNORING  M:INFO  ESC:CLOSE"
            : bcn ? "H:HUNT W:WATCH S:SNOOZE I:IGNORE N:NAME M:INFO ESC"
            : (k->type == DetectionType::AIRTAG || k->type == DetectionType::SAMSUNG_TAG || k->type == DetectionType::GOOGLE_TAG || k->type == DetectionType::TILE)
                ? "H:HUNT W:WATCH S:SNOOZE I:IGNORE R:RING M:INFO ESC"
            : k->watched ? "H:HUNT W:UNWATCH S:SNOOZE I:IGNORE M:INFO ESC" : "H:HUNT W:WATCH S:SNOOZE I:IGNORE M:INFO ESC:CLOSE", fg, fg);
    c.scanlines();
}

// Break text into lines of at most `width` characters, on spaces.
static std::vector<std::string> wrap(const std::string& text, size_t width) {
    std::vector<std::string> lines; std::string line, word;
    auto flushWord = [&] {
        if (word.empty()) return;
        if (!line.empty() && line.size() + 1 + word.size() > width) { lines.push_back(line); line.clear(); }
        line += (line.empty() ? "" : " ") + word; word.clear();
    };
    for (char ch : text) { if (ch == ' ') flushWord(); else word += ch; }
    flushWord();
    if (!line.empty()) lines.push_back(line);
    return lines;
}

void drawHunt(Canvas& c, const UiCtx& u, const Contact* k) {
    c.clear(BG);
    if (!k) { header(c, "HUNT", ""); c.textCenter(Canvas::W / 2, 76, "DEVICE LOST", AMBER, 2); footer(c, "ESC:STOP"); c.scanlines(); return; }
    header(c, fmt("HUNT %s", k->type != DetectionType::UNKNOWN ? kindOf(*k) : k->radio == Radio::BLE ? "BT" : "WI-FI"), clip(upper(titleOf(*k)), 13));
    const uint32_t age = u.nowMs - k->lastMs;
    const bool stale = age > 8000;                     // nothing heard for a while: the reading is old
    const Rgb fg = stale ? DIM : GREEN;
    c.textCenter(Canvas::W / 2, 30, fmt("%d", u.huntDbm), fg, 6);
    c.textCenter(Canvas::W / 2, 82, "dBm", stale ? DIM : SOFT, 2);
    int lit = (u.huntDbm + 100) / 3; if (lit < 0) lit = 0; if (lit > 20) lit = 20;     // -100 dBm = 0, -40 = 20
    for (int i = 0; i < 20; i++) {
        const int x = 12 + i * 15;
        if (i < lit) c.fillRect(x, 104, 12, 18, i >= 15 ? AMBER : fg); else c.rect(x, 104, 12, 18, DIM);
    }
    const char* trend = stale ? "NO SIGNAL" : u.huntTrend > 0 ? "GETTING CLOSER" : u.huntTrend < 0 ? "GETTING FARTHER" : "STEADY";
    c.textCenter(Canvas::W / 2, 130, trend, stale ? AMBER : u.huntTrend > 0 ? AMBER : SOFT, 2);
    if (!u.huntOffer.empty()) {                        // the hunted device went quiet and a likely successor turned up
        c.fillRect(8, 98, Canvas::W - 16, 50, BG); c.rect(8, 98, Canvas::W - 16, 50, AMBER);
        c.textCenter(Canvas::W / 2, 104, "IT WENT QUIET. ITS ADDRESS MAY HAVE CHANGED.", AMBER, 1);
        c.textCenter(Canvas::W / 2, 118, u.huntOffer, GREEN, 1);
        c.textCenter(Canvas::W / 2, 132, "A GUESS, NOT A MATCH.  FOLLOW IT?", SOFT, 1);
        footer(c, "OK:FOLLOW THE NEW ONE      ANY OTHER KEY:NO");
    } else
    footer(c, fmt("LAST HEARD %u S AGO     ANY KEY:BACK TO CARD", (unsigned)(age / 1000)));
    c.scanlines();
}

void drawInfo(Canvas& c, const UiCtx& u, const Contact* k) {
    c.clear(BG);
    if (!k) { header(c, "INFO", ""); c.textCenter(Canvas::W / 2, 76, "DEVICE LOST", AMBER, 2); footer(c, "ESC:BACK"); c.scanlines(); return; }
    const char* conf = k->conf == Confidence::HIGH_CONF ? "SURE" : k->conf == Confidence::MED_CONF ? "LIKELY" : "MAYBE";
    const bool plain = k->type == DetectionType::UNKNOWN;
    header(c, kindOf(*k), plain ? "" : !k->beaconName.empty() ? k->beaconName.c_str() : conf, severityOf(k->type) == Severity::ATTACK ? RED : plain ? GREEN : AMBER);
    int y = 27;
    const char* what = plain ? "An ordinary device. Nothing about it matches a known tracker, camera, drone or attack tool. "
                               "You can still hunt it by signal, watch for it coming back, or ignore it." : explainType(k->type);
    for (const std::string& line : wrap(what, 51)) { if (y > 92) break; c.text(6, y, line, GREEN, 1); y += 10; }
    c.hline(6, 100, Canvas::W - 12, DIM);
    if (k->type == DetectionType::IBEACON && k->beacon.have) {
        c.text(6, 105, "UUID: " + beaconUuid(k->beacon), SOFT, 1);
        c.text(6, 138, fmt("SITE %u  UNIT %u  CLAIMS %d dBm AT 1 M", k->beacon.major, k->beacon.minor, (int)k->beacon.txPower), AMBER, 1);
    } else
    c.text(6, 105, plain ? "NAME: " + clip(upper(!k->name.empty() ? k->name : k->looksLike ? std::string("NONE GIVEN.  A GUESS FROM ITS SIGNAL: ") + looksLikeName(k->looksLike) : "NONE GIVEN"), 46) : "WHY:  MATCHED " + clip(upper(k->label), 36), SOFT, 1);
    c.text(6, 116, fmt("SEEN: %u TIME%s   FIRST %s   LAST %s", k->seen, k->seen == 1 ? "" : "S",
                       clockAt(u, k->firstMs).c_str(), clockAt(u, k->lastMs).c_str()), SOFT, 1);
    c.text(6, 127, std::string("ADDR: ") + macStr(k->mac) + (k->radio == Radio::BLE ? "  BLUETOOTH" : "  WI-FI"), SOFT, 1);
    if (k->type == DetectionType::DRONE && k->rid.haveLoc)
        c.text(6, 138, fmt("AT:   %.4f, %.4f  %d M UP", k->rid.lat, k->rid.lon, (int)std::lround(k->rid.altM)), AMBER, 1);
    else if (k->radio == Radio::BLE && !(k->type == DetectionType::IBEACON && k->beacon.have))
        c.text(6, 138, "NOTE: BLUETOOTH ADDRESSES CHANGE OVER TIME", DIM, 1);
    footer(c, "ANY KEY:BACK TO CARD");
    c.scanlines();
}

void drawSettings(Canvas& c, const std::vector<std::pair<std::string, std::string>>& rows, int selected, const std::string& title) {
    c.clear(BG);
    const int n = (int)rows.size(), shown = 7;
    header(c, title, n > shown ? fmt("%d OF %d", selected + 1, n) : std::string());
    const int rowH = 18, y0 = 27;
    int top = selected - (shown - 1); if (top < 0) top = 0;             // scroll only once the highlight reaches the bottom row
    for (int i = 0; i < shown && top + i < n; i++) {
        const int y = y0 + i * rowH;
        Rgb fg = GREEN, val = AMBER;
        if (top + i == selected) { c.fillRect(0, y - 1, Canvas::W, rowH - 1, GREEN); fg = BG; val = BG; }
        c.text(6, y, rows[top + i].first, fg, 2);
        c.textRight(Canvas::W - 6, y, rows[top + i].second, val, 2);
    }
    footer(c, top + shown < n ? "ARROWS:MOVE (MORE BELOW)   OK:CHANGE   ESC:BACK" : "ARROWS:MOVE   OK:CHANGE   ESC:BACK");
    c.scanlines();
}

void drawTextEntry(Canvas& c, const std::string& title, const std::string& about, const std::string& text, const std::string& hint,
                   const std::string& help1, const std::string& help2) {
    c.clear(BG);
    header(c, title, "");
    c.text(6, 32, about, SOFT, 1);
    c.rect(6, 62, Canvas::W - 12, 34, GREEN);
    c.text(14, 68, text + "_", AMBER, 3);
    c.text(6, 110, help1, DIM, 1);
    c.text(6, 122, help2, DIM, 1);
    footer(c, hint);
    c.scanlines();
}

// `hint` is one short line under the question, or several choices separated by line breaks,
// which are drawn large, one to a line.
void drawConfirm(Canvas& c, const std::string& question, const std::string& hint, bool danger) {
    const Rgb BG = danger ? REDBG : Pal::BG, GREEN = danger ? RED : Pal::GREEN, SOFT = danger ? RED : Pal::SOFT;
    c.clear(BG);
    std::vector<std::string> lines;
    for (size_t at = 0; at <= hint.size(); ) {
        const size_t nl = hint.find('\n', at);
        lines.push_back(hint.substr(at, nl == std::string::npos ? std::string::npos : nl - at));
        if (nl == std::string::npos) break;
        at = nl + 1;
    }
    const int x0 = 8, w = Canvas::W - 16;               // the frame, well clear of everything inside it
    if (lines.size() > 1) {
        const int rowH = 24, h = 46 + rowH * (int)lines.size(), y0 = (Canvas::H - h) / 2;
        c.rect(x0, y0, w, h, GREEN); c.rect(x0 + 1, y0 + 1, w - 2, h - 2, GREEN);
        c.textCenter(Canvas::W / 2, y0 + 12, question, GREEN, 2);
        c.hline(x0 + 12, y0 + 34, w - 24, DIM);
        for (size_t i = 0; i < lines.size(); i++) {
            // "KEY  what it does": the key in amber, the rest in green, in two columns
            const size_t gap = lines[i].find("  ");
            const int y = y0 + 44 + rowH * (int)i;
            if (gap == std::string::npos) { c.text(x0 + 20, y, lines[i], GREEN, 2); continue; }
            c.text(x0 + 20, y, lines[i].substr(0, gap), AMBER, 2);
            c.text(x0 + 140, y, lines[i].substr(lines[i].find_first_not_of(' ', gap)), GREEN, 2);
        }
    } else {
        c.rect(x0, 40, w, 90, GREEN); c.rect(x0 + 1, 41, w - 2, 88, GREEN);
        c.textCenter(Canvas::W / 2, 62, question, GREEN, 2);
        c.textCenter(Canvas::W / 2, 98, hint, SOFT, 1);
    }
    c.scanlines();
}
