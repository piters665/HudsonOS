#pragma once

#include <cstdint>

namespace hudson::usb {

struct EhciStatus {
    bool     controller_found;
    bool     controller_ready;
    bool     keyboard_connected;
    uint64_t mmio_base;
    uint8_t  num_ports;
    uint8_t  kbd_addr;
    uint8_t  kbd_ep;
};

// Probes PCI for a USB 2.0 EHCI controller, initializes it, and enumerates
// connected ports (including 1-level USB 2.0 hubs) for a HID Boot Keyboard.
void init();

// Non-blocking poll for a translated key event from the USB HID keyboard.
// Returns key code (>0): ASCII (' '..'~', '\n', '\b', '\t', Ctrl+S=0x13, Ctrl+X=0x18)
// or extended navigation key (>= 0x100).
bool poll_key(int& out_key);

EhciStatus get_status();

} // namespace hudson::usb
