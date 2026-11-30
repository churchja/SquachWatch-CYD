// ATOMWATCH - sounds. Every sound is made here from arithmetic: clicks, a
// Geiger-counter rattle, a two-tone chirp, a buzz. No recordings, and nothing
// taken from any game. New code for this fork (GPL-3.0-or-later).
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <sys/types.h>

enum class Sfx { CLICK, CLACK, TICK, ALERT, DANGER, COUNT };
const char* sfxName(Sfx s);

constexpr int SOUND_RATE = 22050;                       // samples a second, one channel, 16-bit
std::vector<int16_t> synth(Sfx s);                      // the same samples every time
bool writeWav(const std::string& path, const std::vector<int16_t>& pcm);

// Plays sounds through `aplay`, one at a time, never waiting for one to finish.
class Sound {
public:
    // Writes the sound files into `dir`. False, with a reason, if there is nothing to play them with.
    bool open(const std::string& dir, std::string& err);
    // An alert cuts off a click or tick; a click or tick never cuts off anything.
    void play(Sfx s);
    bool ready() const { return ready_; }
    const std::string& device() const { return device_; }   // the ALSA device in use, "" for the system default
    bool verbose = false;                               // let the player's own error messages through
    ~Sound();
private:
    bool busy();
    bool ready_ = false; std::string dir_, player_, device_; pid_t child_ = -1; bool childLoud_ = false;
};
