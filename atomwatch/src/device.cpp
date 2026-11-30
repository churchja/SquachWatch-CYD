#include "device.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

bool Framebuffer::open(const std::string& path, const std::string& geometry, std::string& err) {
    fd_ = ::open(path.c_str(), O_RDWR);
    if (fd_ < 0) { err = path + ": " + std::strerror(errno); return false; }
    if (!geometry.empty()) {
        if (std::sscanf(geometry.c_str(), "%ux%ux%u", &w_, &h_, &bpp_) != 3 || (bpp_ != 16 && bpp_ != 32)) {
            err = "geometry must be WxHx16 or WxHx32"; return false;
        }
        stride_ = w_ * bpp_ / 8;
        if (bpp_ == 32) { rOff_ = 16; gOff_ = 8; bOff_ = 0; rLen_ = gLen_ = bLen_ = 8; }
    } else {
        fb_var_screeninfo v; fb_fix_screeninfo f;
        if (ioctl(fd_, FBIOGET_VSCREENINFO, &v) < 0 || ioctl(fd_, FBIOGET_FSCREENINFO, &f) < 0) {
            err = path + " is not a framebuffer: " + std::strerror(errno); return false;
        }
        w_ = v.xres; h_ = v.yres; bpp_ = v.bits_per_pixel; stride_ = f.line_length;
        rOff_ = v.red.offset; gOff_ = v.green.offset; bOff_ = v.blue.offset;
        rLen_ = v.red.length; gLen_ = v.green.length; bLen_ = v.blue.length;
        if (bpp_ != 16 && bpp_ != 32) { err = "unsupported depth " + std::to_string(bpp_); return false; }
        size_ = (size_t)stride_ * h_;
        void* m = mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
        if (m != MAP_FAILED) { mem_ = (unsigned char*)m; mapped_ = true; }
    }
    size_ = (size_t)stride_ * h_;
    return true;
}

std::string Framebuffer::describe() const {
    char b[128];
    std::snprintf(b, sizeof b, "%ux%u, %u bpp, stride %u, r%u/%u g%u/%u b%u/%u, %s", w_, h_, bpp_, stride_,
                  rOff_, rLen_, gOff_, gLen_, bOff_, bLen_, mapped_ ? "mapped" : "written");
    return b;
}

void Framebuffer::show(const Canvas& c) {
    if (fd_ < 0) return;
    std::vector<unsigned char> local;
    unsigned char* out = mem_;
    if (!mapped_) { local.assign(size_, 0); out = local.data(); }
    const bool portrait = h_ > w_;                       // panel is native 170x320: turn the picture
    const unsigned cw = portrait ? Canvas::H : Canvas::W, ch = portrait ? Canvas::W : Canvas::H;
    const int ox = ((int)w_ - (int)cw) / 2, oy = ((int)h_ - (int)ch) / 2;
    const std::vector<uint8_t>& px = c.pixels();
    for (unsigned y = 0; y < ch; y++) {
        const int fy = oy + (int)y;
        if (fy < 0 || fy >= (int)h_) continue;
        for (unsigned x = 0; x < cw; x++) {
            const int fx = ox + (int)x;
            if (fx < 0 || fx >= (int)w_) continue;
            // portrait: screen (x, y) shows canvas (y, H-1-x)
            const unsigned sx = portrait ? y : x, sy = portrait ? (Canvas::H - 1 - x) : y;
            const uint8_t* p = &px[(sy * Canvas::W + sx) * 3];
            const uint32_t v = ((uint32_t)(p[0] >> (8 - rLen_)) << rOff_) | ((uint32_t)(p[1] >> (8 - gLen_)) << gOff_) |
                               ((uint32_t)(p[2] >> (8 - bLen_)) << bOff_);
            unsigned char* d = out + (size_t)fy * stride_ + (size_t)fx * (bpp_ / 8);
            if (bpp_ == 16) { d[0] = v & 0xFF; d[1] = (v >> 8) & 0xFF; }
            else { d[0] = v & 0xFF; d[1] = (v >> 8) & 0xFF; d[2] = (v >> 16) & 0xFF; d[3] = 0xFF; }
        }
    }
    if (!mapped_) { if (pwrite(fd_, local.data(), local.size(), 0) < 0) { /* shown next frame */ } }
}

void Framebuffer::close() {
    if (mapped_ && mem_) munmap(mem_, size_);
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1; mem_ = nullptr; mapped_ = false;
}

static bool readInt(const std::string& path, long& v) {
    FILE* f = std::fopen(path.c_str(), "r"); if (!f) return false;
    const int n = std::fscanf(f, "%ld", &v); std::fclose(f); return n == 1;
}
static bool writeInt(const std::string& path, long v) {
    FILE* f = std::fopen(path.c_str(), "w"); if (!f) return false;
    const bool ok = std::fprintf(f, "%ld\n", v) > 0; return std::fclose(f) == 0 && ok;
}

std::string backlightOn() {
    DIR* d = opendir("/sys/class/backlight");
    if (!d) return "no backlight control exposed";
    std::string report;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        const std::string base = std::string("/sys/class/backlight/") + e->d_name;
        long cur = -1, max = -1, power = -1;
        readInt(base + "/brightness", cur); readInt(base + "/max_brightness", max); readInt(base + "/bl_power", power);
        report += std::string(e->d_name) + " brightness " + std::to_string(cur) + "/" + std::to_string(max) + " power " + std::to_string(power);
        if (power > 0 && writeInt(base + "/bl_power", 0)) report += ", powered on";
        if (cur == 0 && max > 0 && writeInt(base + "/brightness", max * 7 / 10)) report += ", raised from zero";
        report += "; ";
    }
    closedir(d);
    return report.empty() ? "no backlight control exposed" : report;
}

static std::string findKeypad() {
    DIR* d = opendir("/dev/input");
    if (!d) return "";
    std::string found;
    while (dirent* e = readdir(d)) {
        if (std::strncmp(e->d_name, "event", 5) != 0) continue;
        const std::string p = std::string("/dev/input/") + e->d_name;
        const int fd = ::open(p.c_str(), O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        char name[128] = {0};
        if (ioctl(fd, EVIOCGNAME(sizeof name - 1), name) >= 0 && std::strstr(name, "tca8418")) found = p;
        ::close(fd);
        if (!found.empty()) break;
    }
    closedir(d);
    return found;
}

bool Keyboard::open(const std::string& path, std::string& err) {
    path_ = path.empty() ? findKeypad() : path;
    if (path_.empty()) { err = "no tca8418 keypad found under /dev/input"; return false; }
    fd_ = ::open(path_.c_str(), O_RDONLY | O_NONBLOCK);
    if (fd_ < 0) { err = path_ + ": " + std::strerror(errno); return false; }
    ioctl(fd_, EVIOCGRAB, 1);      // keep our keystrokes out of the desktop while we run; best effort
    return true;
}

Key Keyboard::poll(int timeoutMs) {
    if (fd_ < 0) return Key::NONE;
    pollfd p{fd_, POLLIN, 0};
    if (::poll(&p, 1, timeoutMs) <= 0) return Key::NONE;
    input_event ev;
    while (read(fd_, &ev, sizeof ev) == (ssize_t)sizeof ev) {
        if (ev.type != EV_KEY || ev.value == 0) continue;      // presses and held-key repeats, not releases
        const bool repeat = ev.value == 2;
        const bool arrow = ev.code == KEY_UP || ev.code == KEY_DOWN || ev.code == KEY_LEFT || ev.code == KEY_RIGHT ||
                           ev.code == KEY_F || ev.code == KEY_X || ev.code == KEY_Z || ev.code == KEY_C ||
                           ev.code == KEY_SEMICOLON || ev.code == KEY_DOT || ev.code == KEY_COMMA || ev.code == KEY_SLASH;
        if (repeat && !arrow) continue;                        // only the arrows repeat when held
        {
            static const struct { int code; char ch; } KEYS[] = {
                {KEY_A,'A'},{KEY_B,'B'},{KEY_C,'C'},{KEY_D,'D'},{KEY_E,'E'},{KEY_F,'F'},{KEY_G,'G'},{KEY_H,'H'},{KEY_I,'I'},{KEY_J,'J'},
                {KEY_K,'K'},{KEY_L,'L'},{KEY_M,'M'},{KEY_N,'N'},{KEY_O,'O'},{KEY_P,'P'},{KEY_Q,'Q'},{KEY_R,'R'},{KEY_S,'S'},{KEY_T,'T'},
                {KEY_U,'U'},{KEY_V,'V'},{KEY_W,'W'},{KEY_X,'X'},{KEY_Y,'Y'},{KEY_Z,'Z'},{KEY_1,'1'},{KEY_2,'2'},{KEY_3,'3'},{KEY_4,'4'},
                {KEY_5,'5'},{KEY_6,'6'},{KEY_7,'7'},{KEY_8,'8'},{KEY_9,'9'},{KEY_0,'0'},{KEY_SPACE,' '},{KEY_MINUS,'-'},
                {KEY_BACKSPACE,'\b'},{KEY_DELETE,'\b'},
                {KEY_SLASH,'?'},{KEY_DOT,'.'},{KEY_EQUAL,'*'},{KEY_KPASTERISK,'*'},{KEY_APOSTROPHE,'*'},
            };
            lastChar_ = 0;
            for (const auto& e : KEYS) if (e.code == ev.code) { lastChar_ = e.ch; break; }
        }
        switch (ev.code) {
            case KEY_UP: return Key::UP;        case KEY_DOWN: return Key::DOWN;
            case KEY_LEFT: return Key::LEFT;    case KEY_RIGHT: return Key::RIGHT;
            case KEY_ENTER: case KEY_KPENTER: case KEY_SPACE: return Key::OK;
            case KEY_ESC: case KEY_BACKSPACE: case KEY_DELETE: return Key::BACK;
            case KEY_Q: return Key::QUIT;
            // The arrows are printed on F, Z, X and C (reached with Fn). The bare letters work as arrows too.
            case KEY_F: return Key::UP;   case KEY_X: return Key::DOWN;
            case KEY_Z: return Key::LEFT; case KEY_C: return Key::RIGHT;
            case KEY_S: return Key::S; case KEY_L: return Key::L; case KEY_D: return Key::D; case KEY_B: return Key::B;
            case KEY_N: return Key::N; case KEY_R: return Key::R; case KEY_P: return Key::P; case KEY_H: return Key::H; case KEY_W: return Key::W; case KEY_I: return Key::I; case KEY_M: return Key::M;
            // the arrows are printed on these keys and reached with Fn; accept the bare keys too
            case KEY_SEMICOLON: return Key::UP; case KEY_DOT: return Key::DOWN;
            case KEY_COMMA: return Key::LEFT;   case KEY_SLASH: return Key::RIGHT;
            default: return Key::OTHER;
        }
    }
    return Key::NONE;
}

void Keyboard::close() {
    if (fd_ >= 0) { ioctl(fd_, EVIOCGRAB, 0); ::close(fd_); }
    fd_ = -1;
}
