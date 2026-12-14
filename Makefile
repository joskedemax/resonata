# Resonata — custom firmware for the Noise Engineering Versio
#
#   make            build build/resonata.bin
#   make program-dfu  flash over USB (module in DFU mode, see docs/FLASHING.md)
#   make HWTEST=1   build the hardware test firmware instead (identify knobs/LEDs)

TARGET = resonata

MI_DIR = third_party/mi
CPP_SOURCES = src/main.cpp \
  $(MI_DIR)/rings/dsp/resonator.cpp \
  $(MI_DIR)/rings/dsp/string.cpp \
  $(MI_DIR)/rings/resources.cpp \
  $(MI_DIR)/beads/dsp/delay_clock.cpp \
  $(MI_DIR)/beads/beads_resources.cpp \
  $(MI_DIR)/stmlib/dsp/units.cpp \
  $(MI_DIR)/stmlib/utils/random.cpp

LIBDAISY_DIR = libDaisy
DAISYSP_DIR  = DaisySP
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core

C_INCLUDES += -Isrc -I$(MI_DIR)

ifeq ($(HWTEST),1)
C_DEFS += -DHWTEST
endif

# -O3 for the DSP hot loop; libDaisy itself is built separately with its own flags.
OPT = -O3

include $(SYSTEM_FILES_DIR)/Makefile


# Host-side behavioural tests of the DSP core (no hardware needed).
test:
	$(MAKE) -C tests/host
.PHONY: test
