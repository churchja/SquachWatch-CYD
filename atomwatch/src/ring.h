// ATOMWATCH - RING: ask a tracker tag to play its sound, so a hidden one can be found.
//
// The app connects to the tag over Bluetooth for a few seconds and writes one short command.
// Three sound services exist and are tried in this order, as upstream's tag_ring does:
//   AirTag's own     characteristic 7DFC9001-..., the single byte AF
//   DULT             (the shared Apple/Google unwanted-tracker standard) 8E0C0001-..., indications on, then 00 03
//   Find My network  accessories, 4F860003-..., indications on, then 01 00 03
// The UUIDs and command bytes are the ones AirGuard (seemoo-lab, Apache-2.0) documents.
// A tag only answers while it is away from its owner: that is its anti-stalking design.
//
// New code for this fork (GPL-3.0-or-later). It speaks the attribute protocol directly over an
// L2CAP socket, so it needs no Bluetooth library and no pairing.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace Ring {

enum class Result : uint8_t {
    NONE,        // nothing to report
    RANG,        // the tag took the command
    NO_ANSWER,   // no connection: gone, out of range, or it has a new address
    NO_SOUND,    // connected, but it has none of the three sound services
    REFUSED,     // the sound service said no: most likely its owner is near
};
const char* title(Result r);       // a few words for the card
const char* detail(Result r);      // one line saying what that usually means

// One characteristic found on the tag.
struct Characteristic { uint16_t valueHandle = 0; uint8_t props = 0; uint8_t uuid[16] = {0}; bool wide = false; };

// "7DFC9001-7D1C-4951-86AA-8D9728F8D66C" -> the 16 bytes as they travel (low byte first). False if malformed.
bool parseUuid(const char* text, uint8_t out[16]);
// Read the characteristic declarations out of one Read By Type response. Returns the last handle
// it covered, or 0 if the packet is not such a response.
uint16_t parseCharacteristics(const uint8_t* pdu, size_t len, std::vector<Characteristic>& out);

// Run the whole exchange over an attribute-protocol channel that is already connected.
// `log`, if given, collects a line per step. Split out so it can be tested against a stand-in tag.
Result ringOver(int fd, std::string* log = nullptr);

// Connects and rings in a thread of its own, so the screen keeps drawing.
class Ringer {
public:
    // False if a ring is already under way. `randomAddr`: the address type the tag advertised with.
    bool start(const uint8_t mac[6], bool randomAddr);
    bool busy() const { return busy_; }
    // The result, once, when the attempt has finished; NONE otherwise.
    Result poll();
    const std::string& log() const { return log_; }
    ~Ringer();
private:
    std::thread thread_; std::atomic<bool> busy_{false}, done_{false};
    Result result_ = Result::NONE; std::string log_;
};

}  // namespace Ring
