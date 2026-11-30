// ATOMWATCH - a tiny software canvas for the CardputerZero's 320x170 screen.
// New code for this fork (GPL-3.0-or-later). No SquachWatch artwork is used.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Rgb { uint8_t r, g, b; };

// The ATOMWATCH palette. Every screen is ONE phosphor hue on a near-black of the same hue, in
// four strengths; the glow does the shading. Red appears only as a warning. Two hues are offered:
// amber (the default) and green. The names GREEN and AMBER are historical: both are now the
// screen's one hue at full strength, GREEN for ordinary text and AMBER where it marks emphasis.
// Which hue a screen gets is the app's choice (see App::draw): by default the instrument screens
// are green and the menus and alert cards amber.
namespace Pal {
inline Rgb BG     {0x0E, 0x09, 0x02};      // the hue taken almost to black
inline Rgb PANEL  {0x24, 0x19, 0x08};      // a raised panel
inline Rgb DIM    {0x5C, 0x41, 0x17};      // rules, empty bar segments, leaders
inline Rgb SOFT   {0xB0, 0x7D, 0x2D};      // secondary text
inline Rgb GREEN  {0xFF, 0xB6, 0x41};      // the hue itself
inline Rgb AMBER  {0xFF, 0xB6, 0x41};
inline Rgb AMBERBG{0x24, 0x19, 0x08};
constexpr Rgb RED    {0xFF, 0x6A, 0x55};   // warnings only: an attack, a spam flood
constexpr Rgb REDBG  {0x1C, 0x08, 0x05};
enum class Hue { AMBER, GREEN_ };
// Set the screen's hue. Amber #FFB641; green #1AFF80.
inline void setHue(Hue h) {
    const Rgb f = h == Hue::AMBER ? Rgb{0xFF, 0xB6, 0x41} : Rgb{0x1A, 0xFF, 0x80};
    auto at = [&](int pct) { return Rgb{(uint8_t)(f.r * pct / 100), (uint8_t)(f.g * pct / 100), (uint8_t)(f.b * pct / 100)}; };
    GREEN = AMBER = f; SOFT = at(69); DIM = at(36); PANEL = AMBERBG = at(14);
    BG = h == Hue::AMBER ? Rgb{0x0E, 0x09, 0x02} : Rgb{0x01, 0x0C, 0x04};
}
}

class Canvas {
public:
    static constexpr int W = 320, H = 170;
    Canvas();
    void clear(Rgb c);
    void px(int x, int y, Rgb c);
    void fillRect(int x, int y, int w, int h, Rgb c);
    void rect(int x, int y, int w, int h, Rgb c);
    void hline(int x, int y, int w, Rgb c);
    void vline(int x, int y, int h, Rgb c);
    void line(int x0, int y0, int x1, int y1, Rgb c, int thick = 1);
    void ellipse(int cx, int cy, int rx, int ry, Rgb c);          // outline
    void fillEllipse(int cx, int cy, int rx, int ry, Rgb c);
    // 5x7 glyphs in a 6x8 cell, scaled. Returns the x after the last glyph.
    int  text(int x, int y, const std::string& s, Rgb c, int scale = 1);
    static int textW(const std::string& s, int scale = 1) { return (int)s.size() * 6 * scale; }
    void textRight(int xRight, int y, const std::string& s, Rgb c, int scale = 1);
    void textCenter(int cx, int y, const std::string& s, Rgb c, int scale = 1);
    // A 2-bit-per-pixel picture: 0 leaves the pixel alone, 1..3 take colours from `pal`.
    void blit2(int x, int y, int w, int h, const uint8_t* bits, const Rgb pal[3]);
    void scanlines();                 // no effect now: see canvas.cpp
    bool writePng(const std::string& path) const;
    uint32_t hash() const;            // FNV-1a over the pixels, for tests
    const std::vector<uint8_t>& pixels() const { return buf_; }
private:
    std::vector<uint8_t> buf_;        // RGB888, row-major
};
