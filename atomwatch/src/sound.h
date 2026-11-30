// ATOMWATCH - sounds. Every sound is made here from arithmetic: clicks, a
// Geiger-counter rattle, a two-tone chirp, a buzz. No recordings, and nothing
// taken from any game. New code for this fork (GPL-3.0-or-later).
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <sys/types.h>
#include <atomic>
#include <mutex>
#include <thread>

enum class Sfx { CLICK, CLACK, TICK, ALERT, DANGER, COUNT };
const char* sfxName(Sfx s);

constexpr int SOUND_RATE = 48000;                       // samples a second, 16-bit; one channel here, doubled to two for the speaker
std::vector<int16_t> synth(Sfx s);                      // the same samples every time
bool writeWav(const std::string& path, const std::vector<int16_t>& pcm);

// Plays sounds on the built-in speaker. One audio stream is opened at start and kept
// running, with silence between sounds: the sound chip takes a moment to wake, and
// would swallow a short click if it were started cold each time. Sounds mix together.
class Sound {
public:
    // False, with a reason, if there is nothing to play sound with. `dir` is unused now and kept for callers.
    bool open(const std::string& dir, std::string& err);
    void play(Sfx s);
    bool ready() const { return ready_; }
    const std::string& device() const { return device_; }   // the ALSA device in use, "" for the system default
    bool verbose = false;                               // let the player's own error messages through
    ~Sound();
private:
    void feed();                                        // the thread that keeps the stream fed
    struct Voice { const std::vector<int16_t>* pcm; size_t pos; };
    std::vector<int16_t> bank_[(int)Sfx::COUNT];
    std::vector<Voice> voices_;
    std::mutex lock_; std::thread thread_; std::atomic<bool> stop_{false};
    bool ready_ = false; std::string player_, device_; pid_t child_ = -1; int pipe_ = -1;
};
