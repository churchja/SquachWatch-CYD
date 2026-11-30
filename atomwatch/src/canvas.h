// ATOMWATCH - a tiny software canvas for the CardputerZero's 320x170 screen.
// New code for this fork (GPL-3.0-or-later). No SquachWatch artwork is used.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Rgb { uint8_t r, g, b; };

namespace Pal {            // the ATOMWATCH palette
constexpr Rgb BG     {0x06, 0x14, 0x0B};
constexpr Rgb PANEL  {0x0B, 0x2A, 0x17};
constexpr Rgb DIM    {0x1E, 0x7A, 0x47};
constexpr Rgb SOFT   {0x7F, 0xE0, 0xA8};
constexpr Rgb GREEN  {0x3C, 0xFF, 0x8F};
constexpr Rgb AMBER  {0xFF, 0xB0, 0x00};
constexpr Rgb AMBERBG{0x1A, 0x10, 0x00};
constexpr Rgb RED    {0xFF, 0x6A, 0x55};
constexpr Rgb REDBG  {0x1C, 0x08, 0x05};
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
