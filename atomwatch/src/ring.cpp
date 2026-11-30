#include "ring.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace Ring {

const char* title(Result r) {
    switch (r) {
        case Result::RANG: return "RINGING - LISTEN"; case Result::NO_ANSWER: return "NO ANSWER";
        case Result::NO_SOUND: return "IT HAS NO SOUND"; case Result::REFUSED: return "IT SAID NO"; default: return "";
    }
}
const char* detail(Result r) {
    switch (r) {
        case Result::RANG: return "The tag took the command and should be beeping.";
        case Result::NO_ANSWER: return "No connection: it has gone, is out of range, or has changed its address.";
        case Result::NO_SOUND: return "Connected, but it offers none of the known sound services.";
        case Result::REFUSED: return "It refused. Tags only beep for strangers while away from their owner.";
        default: return "";
    }
}

bool parseUuid(const char* text, uint8_t out[16]) {
    uint8_t big[16]; int n = 0, hi = -1;
    for (const char* p = text; *p; p++) {
        if (*p == '-') continue;
        int v = *p >= '0' && *p <= '9' ? *p - '0' : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10 : *p >= 'A' && *p <= 'F' ? *p - 'A' + 10 : -1;
        if (v < 0 || n >= 16) return false;
        if (hi < 0) hi = v; else { big[n++] = (uint8_t)(hi << 4 | v); hi = -1; }
    }
    if (n != 16 || hi >= 0) return false;
    for (int i = 0; i < 16; i++) out[i] = big[15 - i];
    return true;
}

// Attribute protocol opcodes.
enum : uint8_t { ERROR_RSP = 0x01, MTU_REQ = 0x02, MTU_RSP = 0x03, READ_TYPE_REQ = 0x08, READ_TYPE_RSP = 0x09,
                 WRITE_REQ = 0x12, WRITE_RSP = 0x13, NOTIFY = 0x1B, INDICATE = 0x1D, CONFIRM = 0x1E, WRITE_CMD = 0x52 };
enum : uint8_t { PROP_WRITE_NR = 0x04, PROP_WRITE = 0x08, PROP_NOTIFY = 0x10, PROP_INDICATE = 0x20 };

uint16_t parseCharacteristics(const uint8_t* p, size_t len, std::vector<Characteristic>& out) {
    if (len < 2 || p[0] != READ_TYPE_RSP) return 0;
    const size_t each = p[1];                              // 7: 16-bit UUID, 21: 128-bit UUID
    if (each != 7 && each != 21) return 0;
    uint16_t last = 0;
    for (size_t i = 2; i + each <= len; i += each) {
        Characteristic c;
        last = (uint16_t)(p[i] | p[i + 1] << 8);            // the declaration's own handle
        c.props = p[i + 2];
        c.valueHandle = (uint16_t)(p[i + 3] | p[i + 4] << 8);
        c.wide = each == 21;
        std::memcpy(c.uuid, p + i + 5, each - 5);
        out.push_back(c);
    }
    return last;
}

namespace {
struct Channel {
    int fd; std::string* log;
    void say(const std::string& s) { if (log) { *log += s; *log += '\n'; } }
    bool send(const uint8_t* p, size_t n) { return ::send(fd, p, n, MSG_NOSIGNAL) == (ssize_t)n; }
    // Wait for the answer to a request. Anything the tag sends of its own accord in the meantime is
    // dealt with here: a size negotiation is answered, an indication is confirmed. -1 on silence or hang-up.
    int answer(uint8_t* buf, size_t cap, int timeoutMs, bool* heardIndication = nullptr) {
        for (;;) {
            pollfd p{fd, POLLIN, 0};
            if (::poll(&p, 1, timeoutMs) <= 0) return -1;
            const ssize_t n = recv(fd, buf, cap, 0);
            if (n <= 0) return -1;
            if (buf[0] == MTU_REQ) { const uint8_t r[3] = {MTU_RSP, 23, 0}; send(r, 3); continue; }
            if (buf[0] == INDICATE) { const uint8_t c = CONFIRM; send(&c, 1); if (heardIndication) *heardIndication = true; continue; }
            if (buf[0] == NOTIFY) { if (heardIndication) *heardIndication = true; continue; }
            return (int)n;
        }
    }
    // 1 written, 0 refused by the tag, -1 the link dropped.
    int write(uint16_t handle, const uint8_t* v, size_t n, bool wantReply) {
        uint8_t pdu[3 + 20] = {(uint8_t)(wantReply ? WRITE_REQ : WRITE_CMD), (uint8_t)handle, (uint8_t)(handle >> 8)};
        std::memcpy(pdu + 3, v, n);
        if (!send(pdu, 3 + n)) return -1;
        if (!wantReply) return 1;
        uint8_t r[64];
        const int got = answer(r, sizeof r, 4000);
        if (got < 0) return -1;
        return r[0] == WRITE_RSP ? 1 : 0;
    }
};
bool isUuid(const Characteristic& c, const char* text) {
    uint8_t u[16];
    return c.wide && parseUuid(text, u) && std::memcmp(c.uuid, u, 16) == 0;
}
}

Result ringOver(int fd, std::string* log) {
    Channel ch{fd, log};
    // Every characteristic on the tag: ask for declarations from the first handle up until it says there are no more.
    std::vector<Characteristic> all;
    for (uint16_t from = 1; from != 0 && all.size() < 200; ) {
        const uint8_t req[7] = {READ_TYPE_REQ, (uint8_t)from, (uint8_t)(from >> 8), 0xFF, 0xFF, 0x03, 0x28};
        uint8_t r[512];
        if (!ch.send(req, sizeof req)) { ch.say("link dropped while listing its services"); return Result::NO_ANSWER; }
        const int n = ch.answer(r, sizeof r, 4000);
        if (n < 0) { ch.say("no reply while listing its services"); return all.empty() ? Result::NO_ANSWER : Result::NO_SOUND; }
        if (r[0] == ERROR_RSP) break;                      // "attribute not found": the list is complete
        const uint16_t last = parseCharacteristics(r, (size_t)n, all);
        if (!last || last == 0xFFFF) break;
        from = (uint16_t)(last + 1);
    }
    ch.say("characteristics found: " + std::to_string(all.size()));

    static const struct { const char* name; const char* uuid; uint8_t cmd[3]; uint8_t len; bool subscribe; } SOUNDS[] = {
        {"AirTag",  "7DFC9001-7D1C-4951-86AA-8D9728F8D66C", {0xAF, 0, 0}, 1, false},
        {"DULT",    "8E0C0001-1D68-FB92-BF61-48377421680E", {0x00, 0x03, 0}, 2, true},
        {"Find My", "4F860003-943B-49EF-BED4-2F730304427A", {0x01, 0x00, 0x03}, 3, true},
    };
    bool found = false;
    for (const auto& s : SOUNDS) {
        const Characteristic* c = nullptr;
        for (const Characteristic& k : all) if (isUuid(k, s.uuid)) { c = &k; break; }
        if (!c) { ch.say(std::string(s.name) + ": not offered"); continue; }
        found = true;
        if (s.subscribe && (c->props & (PROP_INDICATE | PROP_NOTIFY))) {
            // The switch for indications is the descriptor straight after the value.
            const uint8_t on[2] = {(uint8_t)(c->props & PROP_INDICATE ? 0x02 : 0x01), 0x00};
            if (ch.write((uint16_t)(c->valueHandle + 1), on, 2, true) < 0) { ch.say(std::string(s.name) + ": link dropped"); return Result::REFUSED; }
        }
        const bool reply = (c->props & PROP_WRITE) || !(c->props & PROP_WRITE_NR);
        const int w = ch.write(c->valueHandle, s.cmd, s.len, reply);
        if (w == 1) { ch.say(std::string(s.name) + ": command taken"); return Result::RANG; }
        ch.say(std::string(s.name) + (w == 0 ? ": refused" : ": link dropped"));
        if (w < 0) return Result::REFUSED;
    }
    return found ? Result::REFUSED : Result::NO_SOUND;
}

// ---- the Bluetooth link -----------------------------------------------------
namespace {
struct BdAddr { uint8_t b[6]; } __attribute__((packed));
struct SockaddrL2 { sa_family_t family; uint16_t psm; BdAddr addr; uint16_t cid; uint8_t addrType; };   // the kernel's sockaddr_l2
const int BTPROTO_L2CAP_ = 0;
const uint16_t ATT_CID = 4;
const uint8_t ADDR_LE_PUBLIC = 1, ADDR_LE_RANDOM = 2;

// Open the attribute channel to `mac`. -1 with a reason in `why` if it cannot be reached in time.
int connectAtt(const uint8_t mac[6], uint8_t addrType, int timeoutMs, std::string& why) {
    const int fd = socket(AF_BLUETOOTH, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, BTPROTO_L2CAP_);
    if (fd < 0) { why = std::string("socket: ") + std::strerror(errno); return -1; }
    SockaddrL2 me{}; me.family = AF_BLUETOOTH; me.cid = ATT_CID; me.addrType = ADDR_LE_PUBLIC;
    if (bind(fd, (sockaddr*)(void*)&me, sizeof me) != 0) { why = std::string("bind: ") + std::strerror(errno); close(fd); return -1; }
    SockaddrL2 to{}; to.family = AF_BLUETOOTH; to.cid = ATT_CID; to.addrType = addrType;
    for (int i = 0; i < 6; i++) to.addr.b[i] = mac[5 - i];             // the kernel wants it low byte first
    if (connect(fd, (sockaddr*)(void*)&to, sizeof to) != 0 && errno != EINPROGRESS) { why = std::string("connect: ") + std::strerror(errno); close(fd); return -1; }
    pollfd p{fd, POLLOUT, 0};
    if (::poll(&p, 1, timeoutMs) <= 0) { why = "timed out"; close(fd); return -1; }
    int err = 0; socklen_t len = sizeof err;
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
    if (err) { why = std::strerror(err); close(fd); return -1; }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    return fd;
}
}

bool Ringer::start(const uint8_t mac[6], bool randomAddr) {
    if (busy_) return false;
    if (thread_.joinable()) thread_.join();
    busy_ = true; done_ = false; result_ = Result::NONE; log_.clear();
    uint8_t m[6]; std::memcpy(m, mac, 6);
    thread_ = std::thread([this, m, randomAddr] {
        Result r = Result::NO_ANSWER;
        // The address type heard in its advert first, then the other in case that was wrong.
        const uint8_t order[2] = {randomAddr ? ADDR_LE_RANDOM : ADDR_LE_PUBLIC, randomAddr ? ADDR_LE_PUBLIC : ADDR_LE_RANDOM};
        for (int k = 0; k < 2; k++) {
            std::string why;
            const int fd = connectAtt(m, order[k], k == 0 ? 8000 : 4000, why);
            if (fd < 0) { log_ += std::string("try ") + (order[k] == ADDR_LE_RANDOM ? "random" : "public") + " address: " + why + "\n"; continue; }
            log_ += "connected\n";
            r = ringOver(fd, &log_);
            if (r == Result::RANG) {                       // stay on the line briefly: some tags stop if hung up on at once
                pollfd p{fd, POLLIN, 0};
                ::poll(&p, 1, 3000);
            }
            close(fd);
            break;
        }
        result_ = r; done_ = true;
    });
    return true;
}

Result Ringer::poll() {
    if (!busy_ || !done_) return Result::NONE;
    if (thread_.joinable()) thread_.join();
    busy_ = false; done_ = false;
    return result_;
}

Ringer::~Ringer() { if (thread_.joinable()) thread_.join(); }

}  // namespace Ring
