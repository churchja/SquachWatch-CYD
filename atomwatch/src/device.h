// ATOMWATCH on the device: Linux framebuffer out, evdev keyboard in.
// New code for this fork (GPL-3.0-or-later).
#pragma once
#include <string>
#include "canvas.h"

class Framebuffer {
public:
    // geometry: "" to ask the kernel, or "WxHxBPP" (for tests against a plain file).
    bool open(const std::string& path, const std::string& geometry, std::string& err);
    void show(const Canvas& c);          // scales nothing; centres, and turns 90 degrees for a portrait panel
    void close();
    std::string describe() const;
    ~Framebuffer() { close(); }
private:
    int fd_ = -1;
    unsigned w_ = 0, h_ = 0, bpp_ = 0, stride_ = 0;
    unsigned rOff_ = 11, gOff_ = 5, bOff_ = 0, rLen_ = 5, gLen_ = 6, bLen_ = 5;
    bool mapped_ = false;
    unsigned char* mem_ = nullptr;
    size_t size_ = 0;
};

// If a backlight is exposed and switched off, switch it on. Returns a line saying what it found.
std::string backlightOn();

enum class Key { NONE, UP, DOWN, LEFT, RIGHT, OK, BACK, QUIT, S, L, D, H, W, I, M, B, N, R, P, OTHER };

class Keyboard {
public:
    // path: "" to find the tca8418 keypad by name.
    bool open(const std::string& path, std::string& err);
    Key poll(int timeoutMs);             // waits up to timeoutMs for one key press
    // The character on the key last returned by poll(), for typing: A-Z, 0-9, space, '-', '.', '?' (the / key), '*' (the = or ' key),
    // '\b' for backspace, 0 for anything else.
    char lastChar() const { return lastChar_; }
    void close();
    std::string path() const { return path_; }
    ~Keyboard() { close(); }
private:
    int fd_ = -1;
    char lastChar_ = 0;
    std::string path_;
};
