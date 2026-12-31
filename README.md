# HudsonOS `alpha 0.2.0.1`

**Czy AI zdoła napisać od zera system operacyjny? Zobaczymy!**

Poznaj **HudsonOS** — eksperymentalny, 64-bitowy system operacyjny dla architektury **`x86_64`**, zbudowany w **C++20** i **asemblerze (NASM)**. Bez GRUB-a, bez gotowych bibliotek systemowych, bez wymówek — własny bootloader, mikrojądro, szybkie IPC, USB 2.0, edytor `nano`, a nawet **wbudowany MicroPython**!

I najlepsze? **Odpala się na BIOS, UEFI (w tym QEMU Q35) i na prawdziwym sprzęcie!**

---

## Co tu właściwie siedzi pod maską?

- **Własny dual-boot bootloader (zero GRUB-a!)**
  - Jeden obraz płyty **`build/hudson.iso`** (~1,5 MB, ISO 9660 + El Torito).
  - **Legacy BIOS**: własny `cdboot.asm` (`16 → 32 → 64-bit Long Mode`).
  - **UEFI**: ręcznie złożona aplikacja PE32+ `BOOTX64.EFI` w czystym NASM.
  - Automatyczne wykrywanie firmware na poziomie startu i wewnątrz mikrojądra (`vga_srv` dla BIOS, `gop_srv` dla UEFI).
- **Mikrojądro + szybkie IPC**
  - Minimalny rdzeń (`kernel/core/`) oddzielony od usług w `services/`.
  - 64-bajtowe komunikaty `Message` dopasowane do jednej linii cache `x86_64`.
  - Synchroniczne `ipc::call()` + bezblokadowy bufor pierścieniowy SPSC + pomiar `RDTSC`.
- **Własny system inicjalizacji `hrc`** (inspirowany FreeBSD `rc`, tylko prostszy)
  - Czyta `/core/hrc.conf` (`usługa = pid`).
  - Przy starcie wypisuje `(pid 0) serial_srv [OK]` ... albo `[FAIL]` i zatrzymuje system, jeśli plik jest uszkodzony lub usunięty.
- **System plików i katalogów**
  - `/core/` — przestrzeń systemowa (`hrc.conf`, `sys.inf`).
  - `/usr/` — przestrzeń użytkownika (`readme.txt`, domyślny katalog po starcie).
- **Obsługa USB 2.0 (EHCI) + klawiatury**
  - Sterownik PCI + EHCI (enumeracja portów, hubów USB 2.0 i klawiatury **USB HID Boot Protocol**).
  - Równolegle działa też klasyczne **PS/2 (i8042)** oraz port szeregowy **COM1**.
- **Edytor tekstu `nano`**
  - Pełnoekranowy edytor działający zarówno na VGA (BIOS), jak i GOP framebufferze (UEFI).
  - Obsługa strzałek, `Enter`, `Backspace`, `^S` (zapis) i `^X` (wyjście).
- **Wbudowany MicroPython**
  - Piszesz skrypt w `nano main.py`, zapisujesz (`^S`), wychodzisz (`^X`) i odpalasz: `python run main.py`
  - Wspiera m.in. `print`, `input`, `len`, `str`, `int`, `range`, `if`/`elif`/`else`, `while`, `for`, `def`/`return`, listy, napisy i liczby całkowite.

---

## Komendy powłoki

Znajome komendy w stylu Linuksa plus diagnostyka HudsonOS:

- `help`, `clear`, `ls`, `cd`, `pwd`, `mkdir`, `touch`, `rm`, `cat`, `nano`
- `python run <plik.py>` — uruchomienie skryptu w MicroPythonie
- `ps` — lista uruchomionych usług `hrc` i ich PID
- `hrc` — ponowna weryfikacja `/core/hrc.conf`
- `fwinfo` — sprawdź, czy działasz na **BIOS** czy **UEFI**
- `kbinfo` — sprawdź, czy klawiatura działa na **USB 2.0 (EHCI)**, **PS/2** czy **Serial**
- `ipcinfo` — benchmark i statystyki szybkiego IPC
- `uname`, `reboot`, `halt`

---

## Budowanie i uruchamianie

Wymagania: `nasm`, `g++` (C++20), `ld`, `objcopy`, `python3`, `make`, `qemu-system-x86_64` (oraz **OVMF** do UEFI).
Nie potrzebujesz `xorriso`, `genisoimage`, `mkisofs` ani `mtools` — generator ISO jest w czystym Pythonie 3.

Komendy budowania i uruchamiania:
- `make` — buduje `build/hudson.iso`
- `make run` — automatycznie wybiera UEFI (jeśli jest OVMF) lub BIOS
- `make run-bios` — wymusza Legacy BIOS
- `make run-uefi` — wymusza UEFI (OVMF)
- `make clean` — czyści `build/`

Chcesz sprawdzić klawiaturę **USB 2.0 EHCI** w QEMU?
`qemu-system-x86_64 -cdrom build/hudson.iso -device usb-ehci,id=ehci -device usb-kbd -serial stdio`

---

## Współtworzenie

Projekt jest rozwijany indywidualnie i **nie przyjmuję Pull Requestów ani innych współtwórców**. Jeśli znajdziesz błąd lub masz pomysł na ulepszenie, możesz śmiało otworzyć zgłoszenie w zakładce **Issues** — przyjmuję wyłącznie issues.

## Dla innych agentów AI

Techniczny opis architektury, mapy pamięci, kontraktu `BootInfo`, układu ISO/El Torito i wskazówki do dalszego rozwoju znajdziesz w pliku [AGENTS.md](AGENTS.md).

## Licencja

Projekt udostępniany na licencji **GNU General Public License v3.0 (GPLv3)** — zobacz plik [LICENSE](LICENSE).
