// ATOMWATCH - live Bluetooth LE scanning through a raw HCI socket.
// Passive only: it listens for advertisements and never transmits a scan request.
// New code for this fork (GPL-3.0-or-later). Needs root (or CAP_NET_RAW + CAP_NET_ADMIN).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "model.h"

// Decode one HCI packet as read from the socket. Appends an Observation for
// every LE advertising report it holds. Returns false if the packet is not a
// well-formed LE advertising report event.
bool parseHciAdvertising(const uint8_t* buf, size_t len, uint32_t nowMs, std::vector<Observation>& out);

class BleScanner {
public:
    bool open(int dev, std::string& err);           // powers the adapter up and starts a passive scan
    void drain(uint32_t nowMs, std::vector<Observation>& out);   // everything heard since the last call
    void pause();                                   // stop listening for a moment, to let a connection be made
    void resume();
    void close();                                   // stops the scan
    int  fd() const { return fd_; }
    bool switchedOn() const { return switchedOn_; } // true if Bluetooth was off and open() switched it on
    ~BleScanner() { close(); }
private:
    bool command(uint16_t opcode, const uint8_t* params, uint8_t plen);
    int fd_ = -1;
    bool switchedOn_ = false;
};
