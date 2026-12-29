# HudsonOS

**HudsonOS** to autorski projekt systemu operacyjnego tworzony od podstaw z myślą o architekturze x86_64. Projekt zakłada stworzenie własnego środowiska systemowego, począwszy od procesu uruchamiania komputera, przez bootloader, aż po jądro systemu.

System został napisany w **C++20 oraz asemblerze NASM** i wykorzystuje własne rozwiązania odpowiedzialne za uruchamianie, komunikację ze sprzętem oraz wyświetlanie informacji na ekranie.

## O projekcie

HudsonOS powstaje jako niezależny projekt systemu operacyjnego, bez korzystania z gotowych bootloaderów takich jak GRUB czy Limine.

Jednym z głównych założeń jest stworzenie własnego mechanizmu rozruchowego obsługującego zarówno klasyczny BIOS, jak i nowoczesne UEFI.

Aktualna wersja projektu potrafi uruchomić własne jądro w 64-bitowym trybie Long Mode i wyświetlić komunikat `Hello World!`.

## Najważniejsze cechy

- Architektura procesora: **x86_64**.
- Języki programowania: **C++20 i NASM**.
- Własny bootloader BIOS.
- Własny bootloader UEFI.
- Obsługa Legacy BIOS oraz UEFI.
- Przejście do 64-bitowego trybu Long Mode.
- Własne jądro systemu (Kernel).
- Obsługa tekstowego trybu VGA.
- Obsługa UEFI GOP Framebuffer.
- Wbudowana czcionka bitmapowa.
- Obsługa portu szeregowego COM1.
- Własny generator obrazu ISO napisany w Pythonie.
- Brak zależności od GRUB-a i innych gotowych bootloaderów.

## Technologie

| Technologia | Zastosowanie |
|---|---|
| C++20 | Jądro systemu i sterowniki |
| NASM | Bootloadery i kod niskopoziomowy |
| Python 3 | Generator obrazu ISO |
| GNU Binutils | Linkowanie i narzędzia binarne |
| Make | Automatyzacja budowania |
| QEMU | Testowanie systemu |
| OVMF | Testowanie uruchamiania UEFI |

## Uruchamianie systemu

HudsonOS jest budowany do jednego obrazu ISO obsługującego dwa sposoby uruchamiania:

- Legacy BIOS – za pomocą własnego bootloadera BIOS.
- UEFI – za pomocą własnego bootloadera EFI.

Wynikowy obraz znajduje się w:

`build/hudson.iso`

Obraz można uruchomić między innymi w QEMU, virt-managerze oraz VirtualBoxie.

### Budowanie

```bash
make
```

### Uruchamianie przez BIOS

```bash
make run-bios
```

### Uruchamianie przez UEFI

```bash
make run-uefi
```

### Czyszczenie plików tymczasowych

```bash
make clean
```

## Aktualny stan projektu

HudsonOS znajduje się na wczesnym etapie rozwoju.

Obecnie zaimplementowane zostały podstawowe elementy niezbędne do uruchomienia systemu:

- własny mechanizm rozruchowy BIOS;
- własny mechanizm rozruchowy UEFI;
- przejście do trybu 64-bitowego;
- załadowanie jądra systemu;
- podstawowa obsługa wyświetlania obrazu;
- komunikacja przez port szeregowy COM1;
- generowanie obrazu ISO obsługującego BIOS i UEFI.

Aktualnym celem jest dalszy rozwój jądra i stopniowe rozbudowywanie funkcjonalności systemu operacyjnego.

## Autorstwo i wykorzystanie AI

HudsonOS jest projektem autorskim, którego koncepcja, kierunek rozwoju oraz proces tworzenia są prowadzone przez człowieka.

**Cały dotychczasowy kod źródłowy systemu został wygenerowany przez sztuczną inteligencję (AI) na podstawie promptów, poleceń i założeń przygotowanych przeze mnie.**

Moja rola obejmuje:
- stworzenie koncepcji systemu;
- określenie jego architektury i założeń;
- przygotowywanie promptów i poleceń dla AI;
- kierowanie procesem tworzenia;
- rozwijanie projektu i określanie kolejnych celów.

Projekt jest przykładem wykorzystania AI do tworzenia oprogramowania niskopoziomowego, w tym własnego systemu operacyjnego.

## Dokumentacja

Szczegółowe informacje techniczne dotyczące architektury, bootloaderów, mapy pamięci, jądra oraz procesu uruchamiania znajdują się w pliku [AGENTS.md](AGENTS.md).

---

**HudsonOS – własny system operacyjny tworzony od podstaw przy wykorzystaniu sztucznej inteligencji.**
