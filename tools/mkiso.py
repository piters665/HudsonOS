#!/usr/bin/env python3
"""Build a dual-boot (Legacy BIOS + UEFI) El Torito ISO 9660 image for HudsonOS.

Uses only the Python standard library (no xorriso, genisoimage, mkisofs, or mtools).

ISO Layout (2048-byte logical sectors):
  Sector 0..15    : System Area (zeroes)
  Sector 16       : Primary Volume Descriptor (PVD)
  Sector 17       : El Torito Boot Record Volume Descriptor
  Sector 18       : Volume Descriptor Set Terminator
  Sector 19       : El Torito Boot Catalog (BIOS No-Emulation + UEFI 0xEF entries)
  Sector 20       : Root Directory (minimal valid ISO 9660)
  Sector 21       : Little-endian Path Table
  Sector 22       : Big-endian Path Table
  Sector 23..     : BIOS El Torito boot image (cdboot.bin, embeds kernel.bin)
  Next..          : FAT12 EFI System Partition image (1.44 MiB) containing:
                      - /EFI/BOOT/BOOTX64.EFI
                      - /KERNEL.BIN
"""

import argparse
import math
import struct
from pathlib import Path

ISO_SECTOR = 2048
FAT_SECTOR = 512


def both_u16(val: int) -> bytes:
    return struct.pack("<H", val) + struct.pack(">H", val)


def both_u32(val: int) -> bytes:
    return struct.pack("<I", val) + struct.pack(">I", val)


def iso_str(text: str, length: int) -> bytes:
    return text.encode("ascii").ljust(length, b" ")[:length]


def make_dir_record_iso(name: bytes, lba: int, size: int, is_dir: bool) -> bytes:
    rec = bytearray(33 + len(name))
    rec[0] = len(rec) if (len(rec) % 2 == 0) else len(rec) + 1
    rec[1] = 0                          # extended attribute record length
    rec[2:10] = both_u32(lba)
    rec[10:18] = both_u32(size)
    rec[18:25] = bytes([126, 12, 28, 12, 0, 0, 0])  # 2026-12-28 12:00:00 UTC
    rec[25] = 0x02 if is_dir else 0x00  # file flags
    rec[26] = 0                         # file unit size
    rec[27] = 0                         # interleave gap
    rec[28:32] = both_u16(1)            # volume sequence number
    rec[32] = len(name)
    rec[33:33 + len(name)] = name
    if len(rec) < rec[0]:
        rec.append(0)
    return bytes(rec)


def make_fat12_dir_entry(name83: bytes, attr: int, first_cluster: int, size: int = 0) -> bytes:
    assert len(name83) == 11
    entry = bytearray(32)
    entry[0:11] = name83
    entry[11] = attr
    struct.pack_into("<H", entry, 26, first_cluster & 0xFFFF)
    struct.pack_into("<I", entry, 28, size)
    return bytes(entry)


def make_fat12_esp(bootx64_efi: bytes, kernel_bin: bytes) -> bytes:
    """Build a spec-compliant 1.44 MiB FAT12 EFI System Partition image."""
    total_sectors = 2880            # 1.44 MiB (standard floppy geometry)
    reserved_sectors = 1
    num_fats = 2
    root_entries = 224              # 14 sectors
    root_dir_sectors = (root_entries * 32) // FAT_SECTOR
    fat_sectors = 9
    sectors_per_cluster = 1
    data_start_sector = reserved_sectors + num_fats * fat_sectors + root_dir_sectors  # 33

    esp = bytearray(total_sectors * FAT_SECTOR)

    # Boot Sector (BPB)
    bpb = bytearray(FAT_SECTOR)
    bpb[0:3] = b"\xEB\x3C\x90"
    bpb[3:11] = b"HUDSONOS"
    struct.pack_into("<H", bpb, 11, FAT_SECTOR)
    bpb[13] = sectors_per_cluster
    struct.pack_into("<H", bpb, 14, reserved_sectors)
    bpb[16] = num_fats
    struct.pack_into("<H", bpb, 17, root_entries)
    struct.pack_into("<H", bpb, 19, total_sectors)
    bpb[21] = 0xF0                  # removable / floppy media descriptor
    struct.pack_into("<H", bpb, 22, fat_sectors)
    struct.pack_into("<H", bpb, 24, 18)     # sectors per track
    struct.pack_into("<H", bpb, 26, 2)      # heads
    struct.pack_into("<I", bpb, 28, 0)      # hidden sectors
    struct.pack_into("<I", bpb, 32, 0)      # total sectors 32
    bpb[36] = 0x00                  # drive number
    bpb[38] = 0x29                  # extended boot signature
    struct.pack_into("<I", bpb, 39, 0x48554453)  # volume serial
    bpb[43:54] = b"HUDSON_ESP "
    bpb[54:62] = b"FAT12   "
    bpb[510] = 0x55
    bpb[511] = 0xAA
    esp[0:FAT_SECTOR] = bpb

    # FAT12 table (clusters start at 2)
    #   2: /EFI directory
    #   3: /EFI/BOOT directory
    #   4.. : BOOTX64.EFI
    #   next.. : KERNEL.BIN
    max_clusters = total_sectors - data_start_sector + 2
    fat_entries = [0] * max_clusters
    fat_entries[0] = 0xFF0
    fat_entries[1] = 0xFFF
    fat_entries[2] = 0xFFF          # /EFI
    fat_entries[3] = 0xFFF          # /EFI/BOOT

    def alloc_chain(data: bytes, start_cluster: int) -> int:
        count = max(1, math.ceil(len(data) / (FAT_SECTOR * sectors_per_cluster)))
        for i in range(count):
            c = start_cluster + i
            fat_entries[c] = 0xFFF if i == count - 1 else c + 1
        return start_cluster + count

    efi_start = 4
    kernel_start = alloc_chain(bootx64_efi, efi_start)
    next_free = alloc_chain(kernel_bin, kernel_start)
    if next_free > max_clusters:
        raise ValueError("BOOTX64.EFI + kernel.bin exceed 1.44 MiB FAT12 ESP image")

    # Pack 12-bit FAT entries into bytes
    fat_bytes = bytearray(fat_sectors * FAT_SECTOR)
    for i in range(0, len(fat_entries) - 1, 2):
        a = fat_entries[i] & 0xFFF
        b = fat_entries[i + 1] & 0xFFF
        off = (i // 2) * 3
        if off + 2 < len(fat_bytes):
            fat_bytes[off] = a & 0xFF
            fat_bytes[off + 1] = ((a >> 8) & 0x0F) | ((b & 0x0F) << 4)
            fat_bytes[off + 2] = (b >> 4) & 0xFF

    for i in range(num_fats):
        off = (reserved_sectors + i * fat_sectors) * FAT_SECTOR
        esp[off:off + len(fat_bytes)] = fat_bytes

    # Root directory (fixed region right after FATs)
    root_off = (reserved_sectors + num_fats * fat_sectors) * FAT_SECTOR
    root_dir = (
        make_fat12_dir_entry(b"HUDSON_ESP ", 0x08, 0, 0)
        + make_fat12_dir_entry(b"EFI        ", 0x10, 2, 0)
        + make_fat12_dir_entry(b"KERNEL  BIN", 0x20, kernel_start, len(kernel_bin))
    )
    esp[root_off:root_off + len(root_dir)] = root_dir

    def write_cluster(cluster: int, data: bytes) -> None:
        off = (data_start_sector + (cluster - 2) * sectors_per_cluster) * FAT_SECTOR
        esp[off:off + len(data)] = data

    # /EFI (cluster 2)
    efi_dir = (
        make_fat12_dir_entry(b".          ", 0x10, 2, 0)
        + make_fat12_dir_entry(b"..         ", 0x10, 0, 0)
        + make_fat12_dir_entry(b"BOOT       ", 0x10, 3, 0)
    )
    write_cluster(2, efi_dir)

    # /EFI/BOOT (cluster 3)
    boot_dir = (
        make_fat12_dir_entry(b".          ", 0x10, 3, 0)
        + make_fat12_dir_entry(b"..         ", 0x10, 2, 0)
        + make_fat12_dir_entry(b"BOOTX64 EFI", 0x20, efi_start, len(bootx64_efi))
    )
    write_cluster(3, boot_dir)

    # File payloads
    write_cluster(efi_start, bootx64_efi)
    write_cluster(kernel_start, kernel_bin)

    return bytes(esp)


def make_el_torito_catalog(
    bios_rba: int, bios_sectors_512: int, uefi_rba: int, uefi_sectors_512: int
) -> bytes:
    cat = bytearray(ISO_SECTOR)

    # 1. Validation Entry (offset 0, 32 bytes)
    val = bytearray(32)
    val[0] = 0x01                   # header ID
    val[1] = 0x00                   # platform ID: 80x86
    val[4:12] = b"HudsonOS"         # ID string
    val[30] = 0x55
    val[31] = 0xAA
    # Checksum so sum of all 16 uint16 words == 0 mod 65536
    words = list(struct.unpack("<16H", val))
    checksum = (-sum(words)) & 0xFFFF
    struct.pack_into("<H", val, 28, checksum)
    cat[0:32] = val

    # 2. Initial/Default Entry — BIOS No Emulation (offset 32, 32 bytes)
    struct.pack_into(
        "<BBHBBHI",
        cat,
        32,
        0x88,                       # bootable
        0x00,                       # No Emulation
        0x0000,                     # load segment (0 => 0x07C0)
        0x00,                       # system type
        0x00,                       # unused
        bios_sectors_512,           # sector count in 512-byte virtual sectors
        bios_rba,                   # starting 2048-byte ISO sector
    )

    # 3. Section Header Entry — UEFI (offset 64, 32 bytes)
    struct.pack_into(
        "<BBH",
        cat,
        64,
        0x91,                       # final section header
        0xEF,                       # Platform ID: EFI
        1,                          # 1 entry in this section
    )
    cat[68:80] = b"HUDSON_UEFI "

    # 4. Section Entry — UEFI No Emulation (offset 96, 32 bytes)
    struct.pack_into(
        "<BBHBBHI",
        cat,
        96,
        0x88,                       # bootable
        0x00,                       # No Emulation
        0x0000,                     # load segment
        0x00,                       # system type
        0x00,                       # unused
        uefi_sectors_512,           # sector count in 512-byte virtual sectors
        uefi_rba,                   # starting 2048-byte ISO sector
    )

    return bytes(cat)


def pad_to_iso_sector(data: bytes) -> bytes:
    rem = len(data) % ISO_SECTOR
    return data if rem == 0 else data + b"\x00" * (ISO_SECTOR - rem)


def main() -> None:
    parser = argparse.ArgumentParser(description="Build dual-boot BIOS+UEFI HudsonOS ISO")
    parser.add_argument("--cdboot", required=True, type=Path, help="BIOS El Torito boot image (cdboot.bin)")
    parser.add_argument("--efi", required=True, type=Path, help="UEFI bootloader (BOOTX64.EFI)")
    parser.add_argument("--kernel", required=True, type=Path, help="Flat x86_64 kernel (kernel.bin)")
    parser.add_argument("--output", required=True, type=Path, help="Output ISO path")
    args = parser.parse_args()

    cdboot = pad_to_iso_sector(args.cdboot.read_bytes())
    bootx64_efi = args.efi.read_bytes()
    kernel_bin = args.kernel.read_bytes()
    esp = pad_to_iso_sector(make_fat12_esp(bootx64_efi, kernel_bin))

    bios_iso_sectors = len(cdboot) // ISO_SECTOR
    bios_sectors_512 = len(cdboot) // FAT_SECTOR
    uefi_iso_sectors = len(esp) // ISO_SECTOR
    uefi_sectors_512 = len(esp) // FAT_SECTOR

    # Fixed sector map
    boot_catalog_lba = 19
    root_dir_lba = 20
    pt_le_lba = 21
    pt_be_lba = 22
    bios_lba = 23
    uefi_lba = bios_lba + bios_iso_sectors
    total_iso_sectors = uefi_lba + uefi_iso_sectors

    # Root directory sector (minimal valid '.' and '..')
    root_dir = bytearray(ISO_SECTOR)
    dot = make_dir_record_iso(b"\x00", root_dir_lba, ISO_SECTOR, True)
    dotdot = make_dir_record_iso(b"\x01", root_dir_lba, ISO_SECTOR, True)
    root_dir[0:len(dot)] = dot
    root_dir[len(dot):len(dot) + len(dotdot)] = dotdot

    # Path tables (L-table and M-table)
    pt_le = bytearray(ISO_SECTOR)
    struct.pack_into("<BBIBH", pt_le, 0, 1, 0, root_dir_lba, 1, 0)
    pt_be = bytearray(ISO_SECTOR)
    struct.pack_into(">BBIBH", pt_be, 0, 1, 0, root_dir_lba, 1, 0)
    pt_size = 10

    # Primary Volume Descriptor (sector 16)
    pvd = bytearray(ISO_SECTOR)
    pvd[0] = 1                                  # type: PVD
    pvd[1:6] = b"CD001"
    pvd[6] = 1                                  # version
    pvd[8:40] = iso_str("HUDSONOS", 32)         # system ID
    pvd[40:72] = iso_str("HUDSONOS", 32)        # volume ID
    pvd[80:88] = both_u32(total_iso_sectors)    # volume space size
    pvd[120:124] = both_u16(1)                  # volume set size
    pvd[124:128] = both_u16(1)                  # volume sequence number
    pvd[128:132] = both_u16(ISO_SECTOR)         # logical block size
    pvd[132:140] = both_u32(pt_size)            # path table size
    struct.pack_into("<I", pvd, 140, pt_le_lba)
    struct.pack_into(">I", pvd, 148, pt_be_lba)
    pvd[156:190] = make_dir_record_iso(b"\x00", root_dir_lba, ISO_SECTOR, True)
    pvd[190:318] = iso_str("HUDSONOS", 128)
    pvd[318:446] = iso_str("HUDSONOS", 128)
    pvd[446:574] = iso_str("HUDSONOS", 128)
    pvd[574:702] = iso_str("HUDSONOS MKISO", 128)
    pvd[881] = 1                                # file structure version

    # El Torito Boot Record Volume Descriptor (sector 17)
    brvd = bytearray(ISO_SECTOR)
    brvd[0] = 0                                 # type: Boot Record
    brvd[1:6] = b"CD001"
    brvd[6] = 1                                 # version
    brvd[7:39] = b"EL TORITO SPECIFICATION".ljust(32, b"\x00")
    struct.pack_into("<I", brvd, 71, boot_catalog_lba)

    # Volume Descriptor Set Terminator (sector 18)
    term = bytearray(ISO_SECTOR)
    term[0] = 255
    term[1:6] = b"CD001"
    term[6] = 1

    # Assemble ISO
    iso = bytearray()
    iso += b"\x00" * (16 * ISO_SECTOR)          # sectors 0..15
    iso += pvd                                  # sector 16
    iso += brvd                                 # sector 17
    iso += term                                 # sector 18
    iso += make_el_torito_catalog(              # sector 19
        bios_lba, bios_sectors_512, uefi_lba, uefi_sectors_512
    )
    iso += root_dir                             # sector 20
    iso += pt_le                                # sector 21
    iso += pt_be                                # sector 22
    iso += cdboot                               # sectors 23..
    iso += esp                                  # sectors uefi_lba..

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.unlink(missing_ok=True)
    args.output.write_bytes(iso)
    print(
        f"Built {args.output} ({len(iso) // 1024} KiB, {total_iso_sectors} ISO sectors): "
        f"cdboot={len(cdboot)}B (LBA {bios_lba}), "
        f"UEFI ESP={len(esp)}B (LBA {uefi_lba}), "
        f"BOOTX64.EFI={len(bootx64_efi)}B, kernel.bin={len(kernel_bin)}B"
    )


if __name__ == "__main__":
    main()
