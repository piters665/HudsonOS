# ============================================================================
# HudsonOS Makefile
# Builds a dual-boot (Legacy BIOS + UEFI) El Torito ISO: build/hudson.iso
# Architecture: x86_64 Microkernel with Fast IPC & Auto Firmware Detection
# ============================================================================

NASM     ?= nasm
CXX      ?= g++
LD       ?= ld
OBJCOPY  ?= objcopy
PYTHON   ?= python3
QEMU     ?= qemu-system-x86_64

OVMF_CODE     ?= /usr/share/OVMF/OVMF_CODE.fd
OVMF_VARS_SRC := $(firstword $(wildcard /usr/share/OVMF/OVMF_VARS.fd /run/host/root/usr/share/OVMF/OVMF_VARS.fd))

BUILD_DIR := build
ISO       := $(BUILD_DIR)/hudson.iso

CXXFLAGS := -std=c++20 -ffreestanding -fno-exceptions -fno-rtti \
            -fno-stack-protector -fno-pic -fno-pie -mno-red-zone \
            -mcmodel=small -O2 -Wall -Wextra -Werror

KERNEL_CPP := kernel/kernel.cpp \
              kernel/core/boot_detect.cpp \
              kernel/core/ipc.cpp \
              kernel/core/mem.cpp \
              kernel/core/microkernel.cpp \
              kernel/keyboard.cpp \
              kernel/pci.cpp \
              kernel/usb_ehci.cpp \
              kernel/vfs.cpp \
              kernel/serial.cpp \
              kernel/vga.cpp \
              kernel/framebuffer.cpp

SERVICE_CPP := services/serial_server.cpp \
               services/vga_server.cpp \
               services/gop_server.cpp \
               services/keyboard_server.cpp \
               services/hrc.cpp \
               services/editor.cpp \
               services/micropython.cpp \
               services/shell.cpp \
               services/init_service.cpp

KERNEL_OBJS := $(BUILD_DIR)/entry.o \
               $(patsubst kernel/%.cpp,$(BUILD_DIR)/k_%.o,$(KERNEL_CPP)) \
               $(patsubst services/%.cpp,$(BUILD_DIR)/s_%.o,$(SERVICE_CPP))

LIBMPY    := $(BUILD_DIR)/mpy/libmpy.a

.PHONY: all clean run run-bios run-uefi mpy

all: $(ISO)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

# --- Real Upstream MicroPython Core ---
$(LIBMPY):
	$(MAKE) -C mpy_port -j4

# --- Kernel Core & Drivers ---
$(BUILD_DIR)/entry.o: kernel/entry.asm | $(BUILD_DIR)
	$(NASM) -f elf64 $< -o $@

$(BUILD_DIR)/k_%.o: kernel/%.cpp | $(BUILD_DIR)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# --- Isolated Microkernel IPC Services ---
$(BUILD_DIR)/s_%.o: services/%.cpp | $(BUILD_DIR)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/kernel.elf: $(KERNEL_OBJS) $(LIBMPY) kernel/linker.ld
	$(LD) -T kernel/linker.ld -nostdlib --gc-sections -z max-page-size=0x1000 -o $@ $(KERNEL_OBJS) $(LIBMPY)

$(BUILD_DIR)/kernel.bin: $(BUILD_DIR)/kernel.elf
	$(OBJCOPY) -O binary $< $@

# --- BIOS El Torito CD Bootloader (embeds kernel.bin) ---
$(BUILD_DIR)/cdboot.bin: boot/bios/cdboot.asm $(BUILD_DIR)/kernel.bin | $(BUILD_DIR)
	$(NASM) -f bin -DKERNEL_BIN=\"$(BUILD_DIR)/kernel.bin\" $< -o $@

# --- UEFI Bootloader (BOOTX64.EFI) ---
$(BUILD_DIR)/BOOTX64.EFI: boot/uefi/bootx64.asm | $(BUILD_DIR)
	$(NASM) -f bin $< -o $@

# --- Dual-Boot ISO 9660 + El Torito Image ---
$(ISO): $(BUILD_DIR)/cdboot.bin $(BUILD_DIR)/BOOTX64.EFI $(BUILD_DIR)/kernel.bin tools/mkiso.py
	$(PYTHON) tools/mkiso.py \
		--cdboot $(BUILD_DIR)/cdboot.bin \
		--efi $(BUILD_DIR)/BOOTX64.EFI \
		--kernel $(BUILD_DIR)/kernel.bin \
		--output $(ISO)

# --- Run in QEMU (CD-ROM) ---
# Automatically selects UEFI if OVMF firmware is present, otherwise Legacy BIOS.
run: $(ISO)
	@if [ -n "$(OVMF_VARS_SRC)" ]; then \
		echo "Auto-detected OVMF -> launching in UEFI mode"; \
		$(MAKE) run-uefi; \
	else \
		echo "OVMF not found -> launching in BIOS mode"; \
		$(MAKE) run-bios; \
	fi

run-bios: $(ISO)
	$(QEMU) -cdrom $(ISO) -serial stdio -no-reboot

run-uefi: $(ISO)
	cp $(OVMF_VARS_SRC) $(BUILD_DIR)/OVMF_VARS.fd
	$(QEMU) \
		-drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
		-drive if=pflash,format=raw,file=$(BUILD_DIR)/OVMF_VARS.fd \
		-cdrom $(ISO) \
		-serial stdio -no-reboot

clean:
	rm -rf $(BUILD_DIR)
