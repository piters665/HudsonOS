#include "pci.hpp"

namespace hudson::pci {

namespace {

constexpr uint16_t CONFIG_ADDR = 0xCF8;
constexpr uint16_t CONFIG_DATA = 0xCFC;

inline void outl(uint16_t port, uint32_t val) {
    asm volatile("outl %0, %1" : : "a"(val), "Nd"(port));
}

inline uint32_t inl(uint16_t port) {
    uint32_t val;
    asm volatile("inl %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

inline uint32_t make_addr(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    return 0x80000000u |
           (static_cast<uint32_t>(bus) << 16) |
           (static_cast<uint32_t>(dev & 0x1Fu) << 11) |
           (static_cast<uint32_t>(func & 0x07u) << 8) |
           (static_cast<uint32_t>(offset) & 0xFCu);
}

} // namespace

uint32_t read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    outl(CONFIG_ADDR, make_addr(bus, dev, func, offset));
    return inl(CONFIG_DATA);
}

void write32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset, uint32_t value) {
    outl(CONFIG_ADDR, make_addr(bus, dev, func, offset));
    outl(CONFIG_DATA, value);
}

uint16_t read16(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    const uint32_t v = read32(bus, dev, func, offset);
    return static_cast<uint16_t>((v >> ((offset & 2u) * 8u)) & 0xFFFFu);
}

uint8_t read8(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    const uint32_t v = read32(bus, dev, func, offset);
    return static_cast<uint8_t>((v >> ((offset & 3u) * 8u)) & 0xFFu);
}

void enable_bus_master(uint8_t bus, uint8_t dev, uint8_t func) {
    uint32_t cmd = read32(bus, dev, func, 0x04);
    cmd |= (1u << 1) | (1u << 2); // Memory Space | Bus Master
    write32(bus, dev, func, 0x04, cmd);
}

bool find_ehci(DeviceLocation& out_loc, uint64_t& out_bar0) {
    for (uint8_t bus = 0; bus < 8; ++bus) {
        for (uint8_t dev = 0; dev < 32; ++dev) {
            for (uint8_t func = 0; func < 8; ++func) {
                const uint16_t vendor = read16(bus, dev, func, 0x00);
                if (vendor == 0xFFFFu) {
                    if (func == 0) break;
                    continue;
                }
                const uint8_t cls    = read8(bus, dev, func, 0x0B);
                const uint8_t sub    = read8(bus, dev, func, 0x0A);
                const uint8_t progif = read8(bus, dev, func, 0x09);
                if (cls == 0x0Cu && sub == 0x03u && progif == 0x20u) {
                    const uint32_t bar0 = read32(bus, dev, func, 0x10);
                    out_loc  = DeviceLocation{bus, dev, func};
                    out_bar0 = static_cast<uint64_t>(bar0 & ~0x0Fu);
                    return out_bar0 != 0;
                }
                if (func == 0 && (read8(bus, dev, 0, 0x0E) & 0x80u) == 0) {
                    break;
                }
            }
        }
    }
    return false;
}

} // namespace hudson::pci
