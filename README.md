# HudsonOS

System operacyjny dla architektury **x86_64** w architekturze **mikrojądra (microkernel)** z **szybkim IPC**, napisany w **C++20** i **asemblerze (NASM)**, z **własnym bootloaderem** (bez GRUB-a, Limine ani innych gotowych bootloaderów).

System buduje się do jednego bootowalnego obrazu płyty **ISO 9660 + El Torito (`build/hudson.iso`)**, który automatycznie wykrywa **Legacy BIOS** oraz **UEFI** (w tym `Q35` + OVMF).

## Funkcje

- **Własny dual-boot bootloader** (`cdboot.asm` dla BIOS, PE32+ `bootx64.asm` dla UEFI).
- **Mikrojądro + szybkie IPC** (64-bajtowe komunikaty w jednej linii cache, synchroniczne `ipc::call` i bezblokadowy ring buffer SPSC).
- **System inicjalizacji `hrc`** (wzorowany na FreeBSD `rc`, prostszy): czyta `/core/hrc.conf` (`usługa = pid`) i przy starcie wypisuje `(pid N) usługa [OK]` lub `[FAIL]`. Błąd składniowy lub brak `/core/hrc.conf` zatrzymuje start systemu.
- **System plików i katalogów** podzielony na:
  - `/core/` — przestrzeń systemowa (`hrc.conf`, `sys.inf`)
  - `/usr/` — przestrzeń użytkownika (`readme.txt`, katalog roboczy po starcie)
- **Obsługa klawiatury**:
  - **USB 2.0 (EHCI)** — enumeracja kontrolera PCI EHCI, hubów USB 2.0 i klawiatury USB HID (Boot Protocol).
  - **PS/2 (i8042)** oraz port szeregowy **COM1 (`0x3F8`)**.
- **Edytor tekstu `nano`** ([editor.cpp](services/editor.cpp) — skróty `^S` zapis, `^X` wyjście, strzałki, działa na VGA w BIOS i GOP w UEFI).
- **Komendy powłoki** (znane z Linuksa + diagnostyka HudsonOS):
  - `help`, `clear`, `ls`, `cd`, `pwd`, `mkdir`, `touch`, `rm`, `cat`, `nano`, `ps`, `uname`, `reboot`, `halt`
  - `fwinfo` — informacje o firmware (BIOS vs UEFI) i serwerze wyświetlania
  - `kbinfo` — informacje o klawiaturze (USB 2.0 EHCI vs PS/2 vs Serial)
  - `ipcinfo` — benchmark i statystyki szybkiego IPC
  - `hrc` — ponowna weryfikacja `/core/hrc.conf`

## Budowanie i uruchamianie

```bash
cd HudsonOS
make          # Buduje build/hudson.iso
make run      # Automatycznie wybiera UEFI (gdy jest OVMF) lub BIOS
make run-bios # Legacy BIOS
make run-uefi # UEFI (OVMF)
make clean    # Czyści build/
```

Aby przetestować klawiaturę USB 2.0 w QEMU:
```bash
qemu-system-x86_64 -cdrom build/hudson.iso -device usb-ehci,id=ehci -device usb-kbd -serial stdio
```

Więcej szczegółów technicznych dla przyszłych agentów AI znajduje się w [AGENTS.md](AGENTS.md).
