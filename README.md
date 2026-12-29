# HudsonOS

Prosty system operacyjny dla architektury **x86_64** napisany w **C++20** i **asemblerze (NASM)**, wyposażony we **własny bootloader** (bez GRUB-a, Limine ani innych gotowych bootloaderów).

System buduje się do jednego bootowalnego obrazu płyty **ISO 9660 + El Torito (`build/hudson.iso`)**, który można podpiąć jako zwykły **CD-ROM / ISO** w virt-managerze, QEMU, VirtualBoxie itp. Działa zarówno w trybie **Legacy BIOS**, jak i **UEFI**, przechodzi do **64-bitowego trybu Long Mode** i wyświetla napis **`Hello World!`**:

- **BIOS**: tryb tekstowy VGA (`0xB8000`) oraz port szeregowy `COM1` (`0x3F8`).
- **UEFI**: liniowy framebuffer **GOP** z wbudowaną czcionką bitmapową `8x8` oraz port szeregowy `COM1` (`0x3F8`).

## Struktura projektu

```text
HudsonOS/
├── boot/
│   ├── bios/
│   │   └── cdboot.asm      # Własny bootloader BIOS El Torito (16->32->64 bit)
│   └── uefi/
│       └── bootx64.asm     # Własny bootloader UEFI (PE32+ BOOTX64.EFI w NASM)
├── kernel/
│   ├── boot_info.hpp       # Kontrakt ABI między bootloaderem a jądrem
│   ├── entry.asm           # Punkt wejścia _start (0x100000), zerowanie .bss, stos
│   ├── font8x16.hpp        # Wbudowana czcionka bitmapowa ASCII dla trybu UEFI GOP
│   ├── framebuffer.cpp/hpp # Sterownik liniowego framebuffera (UEFI GOP)
│   ├── io.hpp              # Funkcje portów I/O (inb / outb)
│   ├── kernel.cpp          # kernel_main — wypisuje Hello World!
│   ├── linker.ld           # Skrypt linkera (ładowanie pod 0x100000)
│   ├── serial.cpp/hpp      # Sterownik portu szeregowego COM1 (0x3F8)
│   └── vga.cpp/hpp         # Sterownik trybu tekstowego VGA (BIOS)
├── tools/
│   └── mkiso.py            # Generator dual-boot ISO 9660 + El Torito (czysty Python)
├── Makefile                # Budowanie i uruchamianie w QEMU
├── README.md               # Ten plik
└── AGENTS.md               # Dokumentacja techniczna dla przyszłych agentów AI
```

## Wymagania

- `nasm`
- `g++` (z obsługą C++20 i `-ffreestanding`)
- `ld` i `objcopy` (GNU Binutils)
- `python3` (tylko biblioteka standardowa — nie są potrzebne `xorriso`, `genisoimage`, `mkisofs` ani `mtools`)
- `make`
- `qemu-system-x86_64`
- Do uruchamiania w UEFI: firmware **OVMF** (`OVMF_CODE.fd` i `OVMF_VARS.fd`)

## Budowanie

```bash
cd HudsonOS
make
```

W wyniku powstaje dual-bootowy obraz płyty **`build/hudson.iso`** (~1,5 MiB) zawierający:
- katalog rozruchowy **El Torito** z dwoma wpisami (BIOS + UEFI),
- własny bootloader BIOS (`cdboot.bin`) z osadzonym jądrem `kernel.bin`,
- partycję systemową EFI (FAT12, 1,44 MiB) z plikami `/EFI/BOOT/BOOTX64.EFI` oraz `/KERNEL.BIN`.

Aby wyczyścić pliki tymczasowe:

```bash
make clean
```

## Uruchamianie

### W virt-managerze (`vm2`)
Wybierz plik **`/home/piotr/vscode/HudsonOS/build/hudson.iso`** jako zwykły obraz **ISO / CD-ROM** i uruchom maszynę.

### W QEMU — Legacy BIOS

```bash
make run-bios
```

Lub ręcznie:

```bash
qemu-system-x86_64 -cdrom build/hudson.iso -serial stdio -no-reboot
```

### W QEMU — UEFI

```bash
make run-uefi
```

Lub ręcznie (podmień ścieżkę do OVMF, jeśli w Twoim systemie jest inna):

```bash
cp /usr/share/OVMF/OVMF_VARS.fd build/OVMF_VARS.fd
qemu-system-x86_64 \
  -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE.fd \
  -drive if=pflash,format=raw,file=build/OVMF_VARS.fd \
  -cdrom build/hudson.iso \
  -serial stdio -no-reboot
```

## Dokumentacja techniczna

Szczegółowy opis architektury, mapy pamięci, układu ISO/El Torito, kontraktu `BootInfo` oraz wskazówki dla automatycznych testów i dalszego rozwoju znajdują się w pliku [AGENTS.md](AGENTS.md).
