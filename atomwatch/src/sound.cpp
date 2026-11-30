#include "sound.h"
#include <cmath>
#include <csignal>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

const char* sfxName(Sfx s) {
    switch (s) {
        case Sfx::CLICK: return "click"; case Sfx::CLACK: return "clack"; case Sfx::TICK: return "tick";
        case Sfx::ALERT: return "alert"; case Sfx::DANGER: return "danger"; default: return "?";
    }
}

namespace {
const double PI2 = 6.283185307179586;

struct Mix {
    std::vector<double> v;
    uint32_t seed = 0x1234567u;
    explicit Mix(double seconds) : v((size_t)(seconds * SOUND_RATE), 0.0) {}
    double noise() { seed = seed * 1664525u + 1013904223u; return (double)(int32_t)seed / 2147483648.0; }

    // A dry mechanical click: a burst of noise through a ringing filter, dying fast.
    void click(double at, double amp, double ringHz, double decayMs) {
        const size_t i0 = (size_t)(at * SOUND_RATE);
        const size_t n = (size_t)(decayMs * 6 / 1000.0 * SOUND_RATE);
        double lp = 0;
        for (size_t i = 0; i < n && i0 + i < v.size(); i++) {
            const double t = (double)i / SOUND_RATE;
            const double env = std::exp(-t * 1000.0 / decayMs);
            lp += 0.45 * (noise() - lp);
            v[i0 + i] += amp * env * (0.55 * lp + 0.45 * std::sin(PI2 * ringHz * t));
        }
    }
    // A plain tone with a soft start and end. `square` 0..1 mixes in a harder edge, like a small piezo speaker.
    void tone(double at, double seconds, double hz, double amp, double square) {
        const size_t i0 = (size_t)(at * SOUND_RATE), n = (size_t)(seconds * SOUND_RATE);
        for (size_t i = 0; i < n && i0 + i < v.size(); i++) {
            const double t = (double)i / SOUND_RATE;
            const double edge = std::fmin(1.0, std::fmin(t, seconds - t) / 0.004);
            const double s = std::sin(PI2 * hz * t);
            v[i0 + i] += amp * edge * ((1 - square) * s + square * (s >= 0 ? 0.6 : -0.6));
        }
    }
    std::vector<int16_t> pcm() const {
        std::vector<int16_t> out(v.size());
        for (size_t i = 0; i < v.size(); i++) {
            double x = std::tanh(v[i] * 1.2);                 // a little warmth, and it can never clip
            out[i] = (int16_t)std::lround(x * 30000.0);
        }
        return out;
    }
};
}

std::vector<int16_t> synth(Sfx s) {
    switch (s) {
    case Sfx::CLICK: { Mix m(0.04); m.click(0.0, 1.6, 2600, 3.5); return m.pcm(); }                 // moving the highlight
    case Sfx::CLACK: {                                                                            // changing screen: a chunkier switch, then a breath of static
        Mix m(0.12); m.click(0.0, 1.6, 900, 6.0); m.click(0.018, 1.1, 1800, 3.5);
        for (size_t i = (size_t)(0.03 * SOUND_RATE); i < m.v.size(); i++) {
            const double t = (double)i / SOUND_RATE - 0.03;
            m.v[i] += 0.10 * std::exp(-t * 40.0) * m.noise();
        }
        return m.pcm();
    }
    case Sfx::TICK: { Mix m(0.04); m.click(0.0, 2.0, 3400, 2.5); return m.pcm(); }                  // one Geiger tick, for the hunt screen
    case Sfx::ALERT: {                                                                            // ticks gathering into a rattle, then a rising two-tone chirp
        Mix m(1.25);
        double t = 0.0, gap = 0.16;
        while (t < 0.72) { m.click(t, 2.0, 3400, 2.5); t += gap * (0.75 + 0.5 * std::fabs(m.noise())); gap *= 0.80; if (gap < 0.018) gap = 0.018; }
        m.tone(0.80, 0.14, 880, 0.55, 0.5); m.tone(0.98, 0.22, 1320, 0.55, 0.5);
        return m.pcm();
    }
    case Sfx::DANGER: {                                                                           // an attack: a dense rattle under three harsh low buzzes
        Mix m(1.5);
        double t = 0.0;
        while (t < 1.4) { m.click(t, 1.4, 3400, 2.5); t += 0.012 + 0.03 * std::fabs(m.noise()); }
        for (int i = 0; i < 3; i++) { m.tone(0.10 + i * 0.42, 0.28, 185, 0.6, 1.0); m.tone(0.10 + i * 0.42, 0.28, 277, 0.3, 1.0); }
        return m.pcm();
    }
    default: return {};
    }
}

bool writeWav(const std::string& path, const std::vector<int16_t>& pcm) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const uint32_t bytes = (uint32_t)pcm.size() * 2, rate = SOUND_RATE;
    auto u32 = [&](uint32_t x) { const unsigned char b[4] = {(unsigned char)x, (unsigned char)(x >> 8), (unsigned char)(x >> 16), (unsigned char)(x >> 24)}; std::fwrite(b, 1, 4, f); };
    auto u16 = [&](unsigned x) { const unsigned char b[2] = {(unsigned char)x, (unsigned char)(x >> 8)}; std::fwrite(b, 1, 2, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (int16_t s : pcm) u16((uint16_t)s);
    return std::fclose(f) == 0;
}

// The system default is often the HDMI output, which on a handheld goes nowhere.
// Pick the first sound card that is not HDMI: that is the built-in speaker's codec.
// ATOMWATCH_AUDIO, if set, names the ALSA device to use instead.
static std::string pickDevice() {
    if (const char* e = getenv("ATOMWATCH_AUDIO")) return e;
    FILE* f = std::fopen("/proc/asound/cards", "r");
    if (!f) return "";
    char line[256]; std::string found;
    while (std::fgets(line, sizeof line, f)) {
        int idx; char id[64];
        if (std::sscanf(line, " %d [%63[^] ]", &idx, id) != 2) continue;      // " 1 [ES8389Audio    ]: ..."
        std::string low = id; for (char& ch : low) ch = (char)tolower((unsigned char)ch);
        if (low.find("hdmi") != std::string::npos) continue;
        found = std::string("plughw:CARD=") + id + ",DEV=0";
        break;
    }
    std::fclose(f);
    return found;
}

bool Sound::open(const std::string&, std::string& err) {
    device_ = pickDevice();
    if (const char* e = getenv("ATOMWATCH_PLAYER")) player_ = e;        // a stand-in for aplay, for testing
    else for (const char* p : {"/usr/bin/aplay", "/bin/aplay", "/usr/local/bin/aplay"}) if (access(p, X_OK) == 0) { player_ = p; break; }
    if (player_.empty()) { err = "aplay is not installed (sudo apt install alsa-utils)"; return false; }
    for (int i = 0; i < (int)Sfx::COUNT; i++) bank_[i] = synth((Sfx)i);
    int fds[2];
    if (pipe(fds) != 0) { err = "cannot make a pipe"; return false; }
    std::signal(SIGPIPE, SIG_IGN);                      // if the player dies, writes fail instead of killing the app
    child_ = fork();
    if (child_ < 0) { close(fds[0]); close(fds[1]); err = "cannot start the player"; return false; }
    if (child_ == 0) {
        dup2(fds[0], 0); close(fds[0]); close(fds[1]);
        const int nul = ::open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 1); if (!verbose) dup2(nul, 2); }
        // Raw 16-bit stereo at 48 kHz, with a short buffer so a key click is heard as the key goes down.
        if (!device_.empty()) execl(player_.c_str(), "aplay", "-q", "-D", device_.c_str(), "-t", "raw", "-f", "S16_LE", "-r", "48000", "-c", "2", "-B", "80000", "-", (char*)nullptr);
        else execl(player_.c_str(), "aplay", "-q", "-t", "raw", "-f", "S16_LE", "-r", "48000", "-c", "2", "-B", "80000", "-", (char*)nullptr);
        _exit(127);
    }
    close(fds[0]); pipe_ = fds[1];
    fcntl(pipe_, F_SETPIPE_SZ, 4096);                   // a small pipe: sound waits in the mixer, not in a queue
    ready_ = true;
    thread_ = std::thread([this] { feed(); });
    return true;
}

void Sound::feed() {
    const int frames = 480;                             // 10 ms at a time
    std::vector<int16_t> block(frames * 2);
    while (!stop_) {
        std::vector<int32_t> mix(frames, 0);
        {
            std::lock_guard<std::mutex> g(lock_);
            for (Voice& v : voices_)
                for (int i = 0; i < frames && v.pos < v.pcm->size(); i++) mix[i] += (*v.pcm)[v.pos++];
            size_t keep = 0;
            for (const Voice& v : voices_) if (v.pos < v.pcm->size()) voices_[keep++] = v;
            voices_.resize(keep);
        }
        for (int i = 0; i < frames; i++) {
            const int32_t x = mix[i] > 32767 ? 32767 : mix[i] < -32768 ? -32768 : mix[i];
            block[2 * i] = block[2 * i + 1] = (int16_t)x;
        }
        // The write blocks until the player has room, which paces this loop to real time.
        const char* p = (const char*)block.data(); size_t left = block.size() * 2;
        while (left > 0 && !stop_) {
            const ssize_t n = write(pipe_, p, left);
            if (n <= 0) { ready_ = false; return; }     // the player has gone; fall silent
            p += n; left -= (size_t)n;
        }
    }
}

void Sound::play(Sfx s) {
    if (!ready_ || (int)s < 0 || (int)s >= (int)Sfx::COUNT) return;
    std::lock_guard<std::mutex> g(lock_);
    if (voices_.size() >= 6) voices_.erase(voices_.begin());           // a held key must not pile sounds up
    voices_.push_back(Voice{&bank_[(int)s], 0});
}

Sound::~Sound() {
    stop_ = true;
    if (pipe_ >= 0) close(pipe_);
    if (thread_.joinable()) thread_.join();
    if (child_ > 0) { kill(child_, SIGTERM); waitpid(child_, nullptr, 0); }
}
