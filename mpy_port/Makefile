include ../third_party/micropython/py/mkenv.mk

# Point TOP to real upstream MicroPython source tree
TOP = ../third_party/micropython

# Build directory for generated qstrs and objects
BUILD = ../build/mpy

QSTR_DEFS = qstrdefsport.h
MICROPY_ROM_TEXT_COMPRESSION = 0

include $(TOP)/py/py.mk

INC += -I.
INC += -I$(TOP)
INC += -I$(BUILD)

CC = gcc
AR = ar

CFLAGS := $(INC) -std=c99 -Os -DNDEBUG \
          -ffreestanding -fno-stack-protector -fno-pic -fno-pie \
          -mno-red-zone -mcmodel=small -fdata-sections -ffunction-sections \
          -Wall -Wno-unused-parameter -Wno-unused-function -Wno-sign-compare

SRC_C = \
	hudson_mp.c \
	mphalport.c \
	modhudson.c \
	libc_stubs.c \
	shared/runtime/stdout_helpers.c

OBJ += $(PY_O)
OBJ += $(addprefix $(BUILD)/, $(SRC_C:.c=.o))

# Ensure modhudson.c is scanned by makemoduledefs.py & makeqstrdefs.py
SRC_QSTR += modhudson.c

# Required by py/mkrules.mk
LIBMPY = $(BUILD)/libmpy.a

.PHONY: all clean
all: $(LIBMPY)

$(LIBMPY): $(OBJ)
	$(AR) rcs $@ $^

include $(TOP)/py/mkrules.mk
