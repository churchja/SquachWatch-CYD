#include "ble.h"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

// The handful of Bluetooth socket definitions this needs, so the build does not
// depend on libbluetooth's headers.
namespace {
const int      BTPROTO_HCI_ = 1;
const int      SOL_HCI_ = 0, HCI_FILTER_ = 2;
const uint8_t  PKT_COMMAND = 0x01, PKT_EVENT = 0x04;
const uint8_t  EVT_LE_META = 0x3E, SUB_ADV_REPORT = 0x02;
const uint16_t OP_LE_SET_SCAN_PARAMS = 0x200B, OP_LE_SET_SCAN_ENABLE = 0x200C;
struct sockaddr_hci_ { sa_family_t family; unsigned short dev; unsigned short channel; };
struct hci_filter_ { uint32_t type_mask; uint32_t event_mask[2]; uint16_t opcode; };
#define HCIDEVUP_ _IOW('H', 201, int)
}

bool parseHciAdvertising(const uint8_t* b, size_t len, uint32_t nowMs, std::vector<Observation>& out) {
    if (len < 5 || b[0] != PKT_EVENT || b[1] != EVT_LE_META || b[3] != SUB_ADV_REPORT) return false;
    const size_t end = 3 + (size_t)b[2];
    if (end > len) return false;
    size_t i = 5;
    for (uint8_t n = b[4]; n > 0; n--) {
        if (i + 9 > end) return false;                     // type, address type, address, data length
        const uint8_t dlen = b[i + 8];
        if (i + 9 + dlen + 1 > end) return false;          // data, then the signal strength
        Observation o;
        o.radio = Radio::BLE; o.tMs = nowMs;
        o.connectable = b[i] <= 1;                         // ADV_IND and ADV_DIRECT_IND take connections
        o.randomAddr = b[i + 1] == 1;
        for (int k = 0; k < 6; k++) o.mac[k] = b[i + 2 + 5 - k];     // the address arrives low byte first
        o.payload.assign(b + i + 9, b + i + 9 + dlen);
        o.rssi = (int8_t)b[i + 9 + dlen];
        out.push_back(o);
        i += 9 + dlen + 1;
    }
    return true;
}

// Bluetooth can be switched off at the radio level ("rfkill"). Ask the kernel to switch it back on.
static bool unblockBluetooth() {
    struct { uint32_t idx; uint8_t type, op, soft, hard; } ev = {0, 2 /* bluetooth */, 3 /* change all */, 0, 0};
    const int fd = ::open("/dev/rfkill", O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = write(fd, &ev, sizeof ev) == (ssize_t)sizeof ev;
    ::close(fd);
    return ok;
}

bool BleScanner::command(uint16_t opcode, const uint8_t* params, uint8_t plen) {
    uint8_t pkt[4 + 32] = {PKT_COMMAND, (uint8_t)(opcode & 0xFF), (uint8_t)(opcode >> 8), plen};
    std::memcpy(pkt + 4, params, plen);
    return write(fd_, pkt, 4 + plen) == 4 + plen;
}

bool BleScanner::open(int dev, std::string& err) {
    fd_ = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, BTPROTO_HCI_);
    if (fd_ < 0) { err = std::string("Bluetooth socket: ") + std::strerror(errno) + " (run with sudo)"; return false; }
    auto powerUp = [&] { return ioctl(fd_, HCIDEVUP_, dev) == 0 || errno == EALREADY; };
    bool up = powerUp();
    if (!up && errno == ERFKILL && unblockBluetooth()) {
        usleep(400000);                                  // give the adapter a moment to come back
        up = powerUp();
        switchedOn_ = up;
    }
    if (!up) {
        const int e = errno;
        err = std::string("cannot power up hci") + std::to_string(dev) + ": " + std::strerror(e);
        if (e == ERFKILL) err += " (try: sudo rfkill unblock bluetooth)";
        close(); return false;
    }
    sockaddr_hci_ a{};
    a.family = AF_BLUETOOTH; a.dev = (unsigned short)dev; a.channel = 0;
    if (bind(fd_, (sockaddr*)&a, sizeof a) < 0) { err = std::string("bind hci: ") + std::strerror(errno); close(); return false; }
    hci_filter_ f{};
    f.type_mask = 1u << PKT_EVENT;
    f.event_mask[1] = 1u << (EVT_LE_META - 32);
    if (setsockopt(fd_, SOL_HCI_, HCI_FILTER_, &f, sizeof f) < 0) { err = std::string("hci filter: ") + std::strerror(errno); close(); return false; }

    const uint8_t off[2] = {0x00, 0x00};
    command(OP_LE_SET_SCAN_ENABLE, off, 2);              // in case a scan was left running
    // passive scan, 100 ms interval, 100 ms window (listen all the time), public address, accept everything
    const uint8_t params[7] = {0x00, 0xA0, 0x00, 0xA0, 0x00, 0x00, 0x00};
    const uint8_t on[2] = {0x01, 0x00};                  // enabled, report duplicates so signal strength stays live
    if (!command(OP_LE_SET_SCAN_PARAMS, params, 7) || !command(OP_LE_SET_SCAN_ENABLE, on, 2)) {
        err = std::string("starting the scan: ") + std::strerror(errno); close(); return false;
    }
    fcntl(fd_, F_SETFL, fcntl(fd_, F_GETFL, 0) | O_NONBLOCK);
    return true;
}

void BleScanner::drain(uint32_t nowMs, std::vector<Observation>& out) {
    if (fd_ < 0) return;
    uint8_t buf[300];
    for (int guard = 0; guard < 400; guard++) {          // bounded, so a busy room cannot starve the screen
        const ssize_t n = read(fd_, buf, sizeof buf);
        if (n <= 0) break;
        parseHciAdvertising(buf, (size_t)n, nowMs, out);
    }
}

void BleScanner::pause() {
    if (fd_ < 0) return;
    const uint8_t off[2] = {0x00, 0x00};
    command(OP_LE_SET_SCAN_ENABLE, off, 2);
}
void BleScanner::resume() {
    if (fd_ < 0) return;
    const uint8_t on[2] = {0x01, 0x00};
    command(OP_LE_SET_SCAN_ENABLE, on, 2);
}

void BleScanner::close() {
    if (fd_ >= 0) {
        const uint8_t off[2] = {0x00, 0x00};
        command(OP_LE_SET_SCAN_ENABLE, off, 2);
        ::close(fd_);
    }
    fd_ = -1;
}
