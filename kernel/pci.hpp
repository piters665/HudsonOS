#pragma once

#include <cstdint>

namespace hudson::pci {

struct DeviceLocation {
    uint8_t bus;
    uint8_t dev;
    uint8_t func;
};

uint32_t read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset);
void     write32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset, uint32_t value);
uint16_t read16(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset);
uint8_t  read8(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset);

void enable_bus_master(uint8_t bus, uint8_t dev, uint8_t func);

// Scans PCI buses for a USB 2.0 EHCI controller (Class=0x0C, Sub=0x03, ProgIF=0x20).
bool find_ehci(DeviceLocation& out_loc, uint64_t& out_bar0);

} // namespace hudson::pci
