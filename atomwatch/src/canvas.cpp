// ATOMWATCH canvas. New code for this fork (GPL-3.0-or-later).
#include "canvas.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

// The classic Adafruit GFX 5x7 font (BSD licence), as already vendored by the
// upstream emulator. It is a third-party typeface, not SquachWatch artwork.
#define PROGMEM
#include "../../sim/glcdfont_data.h"
#include "font_data.h"

Canvas::Canvas() : buf_(W * H * 3, 0) {}

void Canvas::clear(Rgb c) { fillRect(0, 0, W, H, c); }

void Canvas::px(int x, int y, Rgb c) {
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    uint8_t* p = &buf_[(y * W + x) * 3];
    p[0] = c.r; p[1] = c.g; p[2] = c.b;
}
void Canvas::fillRect(int x, int y, int w, int h, Rgb c) {
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) px(i, j, c);
}
void Canvas::hline(int x, int y, int w, Rgb c) { fillRect(x, y, w, 1, c); }
void Canvas::vline(int x, int y, int h, Rgb c) { fillRect(x, y, 1, h, c); }
void Canvas::rect(int x, int y, int w, int h, Rgb c) {
    hline(x, y, w, c); hline(x, y + h - 1, w, c); vline(x, y, h, c); vline(x + w - 1, y, h, c);
}
void Canvas::line(int x0, int y0, int x1, int y1, Rgb c, int thick) {
    int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        if (thick <= 1) px(x0, y0, c);
        else fillRect(x0 - thick / 2, y0 - thick / 2, thick, thick, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
void Canvas::fillEllipse(int cx, int cy, int rx, int ry, Rgb c) {
    if (rx <= 0 || ry <= 0) return;
    for (int y = -ry; y <= ry; y++) {
        const double f = 1.0 - (double)(y * y) / (double)(ry * ry);
        const int half = (int)std::lround(rx * std::sqrt(f < 0 ? 0 : f));
        hline(cx - half, cy + y, 2 * half + 1, c);
    }
}
void Canvas::ellipse(int cx, int cy, int rx, int ry, Rgb c) {
    const int steps = 8 * (rx > ry ? rx : ry) + 8;
    for (int i = 0; i < steps; i++) {
        const double a = 2.0 * M_PI * i / steps;
        px(cx + (int)std::lround(rx * std::cos(a)), cy + (int)std::lround(ry * std::sin(a)), c);
    }
}
// Text is Share Tech Mono, drawn ahead of time at each size (font_data.h) as coverage values
// that are blended over whatever is already on the canvas, so the letters have smooth edges.
// A character cell is 6*scale wide; capitals fill the first 8*scale rows and tails hang below.
// A size with no drawn set falls back to the 5x7 bitmap font, enlarged.
int Canvas::text(int x, int y, const std::string& s, Rgb c, int scale) {
    const uint8_t* set = nullptr; int per = 0;
    switch (scale) {
        case 1: set = FontData::SCALE_1; per = FontData::BYTES_1; break;
        case 2: set = FontData::SCALE_2; per = FontData::BYTES_2; break;
        case 3: set = FontData::SCALE_3; per = FontData::BYTES_3; break;
        case 6: set = FontData::SCALE_6; per = FontData::BYTES_6; break;
    }
    const int w = 6 * scale, h = FontData::ROWS_PER_UNIT * scale;
    for (unsigned char ch : s) {
        if (!set) {
            for (int col = 0; col < 5; col++) {
                const uint8_t bits = font[ch * 5 + col];
                for (int row = 0; row < 8; row++)
                    if (bits & (1 << row)) fillRect(x + col * scale, y + row * scale, scale, scale, c);
            }
        } else {
            if (ch < FontData::FIRST || ch > FontData::LAST) ch = '?';
            const uint8_t* g = set + (size_t)(ch - FontData::FIRST) * per;
            for (int j = 0; j < h; j++) {
                if (y + j < 0 || y + j >= H) continue;
                for (int i = 0; i < w; i++) {
                    const int n = j * w + i;
                    const int a = (g[n / 2] >> (n % 2 ? 0 : 4)) & 15;
                    if (!a || x + i < 0 || x + i >= W) continue;
                    uint8_t* p = &buf_[((y + j) * W + x + i) * 3];
                    p[0] = (uint8_t)((p[0] * (15 - a) + c.r * a) / 15);
                    p[1] = (uint8_t)((p[1] * (15 - a) + c.g * a) / 15);
                    p[2] = (uint8_t)((p[2] * (15 - a) + c.b * a) / 15);
                }
            }
        }
        x += w;
    }
    return x;
}
void Canvas::textRight(int xRight, int y, const std::string& s, Rgb c, int scale) {
    text(xRight - textW(s, scale), y, s, c, scale);
}
void Canvas::textCenter(int cx, int y, const std::string& s, Rgb c, int scale) {
    text(cx - textW(s, scale) / 2, y, s, c, scale);
}
void Canvas::blit2(int x, int y, int w, int h, const uint8_t* bits, const Rgb pal[3]) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            const int idx = j * w + i;
            const uint8_t v = (bits[idx / 4] >> (6 - 2 * (idx % 4))) & 3;
            if (v) px(x + i, y + j, pal[v - 1]);
        }
}
// The screens were once finished with a darkened line every fourth row, for an old-monitor look.
// On a panel this small the lines cut through the letters, worst of all on a highlighted row, so
// the effect is off and every colour is drawn solid. The call sites remain in case it returns as an option.
void Canvas::scanlines() {}
uint32_t Canvas::hash() const {
    uint32_t h = 2166136261u;
    for (uint8_t b : buf_) { h ^= b; h *= 16777619u; }
    return h;
}

// ---- minimal PNG (stored, uncompressed deflate blocks) ----
static uint32_t crcTable[256];
static void crcInit() {
    static bool done = false; if (done) return; done = true;
    for (uint32_t n = 0; n < 256; n++) {
        uint32_t c = n;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crcTable[n] = c;
    }
}
static uint32_t crc(const std::vector<uint8_t>& d, size_t from) {
    crcInit(); uint32_t c = 0xFFFFFFFFu;
    for (size_t i = from; i < d.size(); i++) c = crcTable[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static void be32(std::vector<uint8_t>& o, uint32_t v) {
    o.push_back(v >> 24); o.push_back(v >> 16); o.push_back(v >> 8); o.push_back(v);
}
static void chunk(std::vector<uint8_t>& out, const char* type, const std::vector<uint8_t>& data) {
    be32(out, (uint32_t)data.size());
    const size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    be32(out, crc(out, start));
}
bool Canvas::writePng(const std::string& path) const {
    std::vector<uint8_t> raw;                       // filter byte 0 + RGB per row
    raw.reserve((W * 3 + 1) * H);
    for (int y = 0; y < H; y++) {
        raw.push_back(0);
        raw.insert(raw.end(), buf_.begin() + y * W * 3, buf_.begin() + (y + 1) * W * 3);
    }
    std::vector<uint8_t> z = {0x78, 0x01};
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
    for (size_t off = 0; off < raw.size();) {
        const size_t n = raw.size() - off > 65535 ? 65535 : raw.size() - off;
        z.push_back(off + n == raw.size() ? 1 : 0);
        z.push_back(n & 0xFF); z.push_back(n >> 8);
        z.push_back(~n & 0xFF); z.push_back((~n >> 8) & 0xFF);
        z.insert(z.end(), raw.begin() + off, raw.begin() + off + n);
        off += n;
    }
    be32(z, (b << 16) | a);
    std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<uint8_t> ihdr;
    be32(ihdr, W); be32(ihdr, H);
    ihdr.push_back(8); ihdr.push_back(2); ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
    chunk(out, "IHDR", ihdr); chunk(out, "IDAT", z); chunk(out, "IEND", {});
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    return std::fclose(f) == 0 && ok;
}
