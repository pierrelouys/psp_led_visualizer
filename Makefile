# psp_led_visualizer
#
#   make                 build the kubridge stubs, the helper PRX and the app
#   make dist            stage dist/psp_led_visualizer, to copy to the PSP's game folder
#   make psplink-stage   stage dist/psplink for PSPLINK / usbhostfs_pc
#   make clean
#
# Needs the PSPDEV toolchain. This one file is the orchestrator and, when it
# calls itself with KIND=app or KIND=helper, the PSPSDK build for that part.
# Everything is built under build/, sources stay untouched in src/.

PSPSDK := $(shell psp-config --pspsdk-path)

ifeq ($(KIND),app)
# ---- user app: psp_led_visualizer.prx + EBOOT.PBP --------------------------
TARGET = psp_led_visualizer
OBJS = main.o audio.o wav.o analyzer.o led.o gfx.o ui.o
VPATH = $(ROOT)/src

BUILD_PRX = 1
PSP_FW_VERSION = 371

INCDIR = $(ROOT)/src $(ROOT)/src/kubridge/include
CFLAGS = -O2 -G0 -Wall -Wextra
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR = $(ROOT)/build/lib
LIBS = -lpspkubridge -lpspaudio -lpspwlan -lm

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = PSP LED Visualizer

include $(PSPSDK)/lib/build.mak

else ifeq ($(KIND),helper)
# ---- kernel helper: ledhelper.prx ------------------------------------------
TARGET = ledhelper
OBJS = ledhelper.o sceled_import.o
VPATH = $(ROOT)/src

BUILD_PRX = 1
PRX_EXPORTS = exports.exp
USE_KERNEL_LIBS = 1

INCDIR = $(ROOT)/src
CFLAGS = -Os -G0 -Wall -Wextra -fno-builtin
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
LIBS =

include $(PSPSDK)/lib/build.mak

else
# ---- orchestration ----------------------------------------------------------
PROJECT := psp_led_visualizer

ROOT  := $(CURDIR)
BUILD := $(ROOT)/build
DIST  := $(ROOT)/dist

KU_DIR  := $(ROOT)/src/kubridge
KU_LIB  := $(BUILD)/lib/libpspkubridge.a
KU_IDS  := 0000 0001 0002 0003 0004 0005 0006 0007 0008 0009 \
           0010 0011 0012 0013 0014 0015 0016 0017
KU_OBJS := $(addprefix $(BUILD)/kubridge/kubridge_,$(addsuffix .o,$(KU_IDS)))

PSPLINK_HOST_DIR ?= $(DIST)/psplink

SUB = $(MAKE) -C $(BUILD)/$(1) -f $(ROOT)/Makefile KIND=$(1) ROOT=$(ROOT)

.PHONY: all kubridge helper app dist psplink-stage clean

all: app helper

# kubridge is vendored in src/kubridge; build its import stubs without cmake.
kubridge: $(KU_LIB)

$(BUILD)/kubridge/kubridge_%.o: $(KU_DIR)/kubridge.S
	@mkdir -p $(dir $@)
	psp-gcc -c -x assembler-with-cpp -DF_kubridge_$* -I$(PSPSDK)/include -o $@ $<

$(KU_LIB): $(KU_OBJS)
	@mkdir -p $(dir $@)
	rm -f $@
	psp-ar cru $@ $^
	psp-ranlib $@

helper:
	@mkdir -p $(BUILD)/helper
	$(call SUB,helper)

app: $(KU_LIB)
	@mkdir -p $(BUILD)/app
	$(call SUB,app)

dist: all
	rm -rf $(DIST)/$(PROJECT)
	mkdir -p $(DIST)/$(PROJECT)
	cp $(BUILD)/app/EBOOT.PBP $(BUILD)/helper/ledhelper.prx $(DIST)/$(PROJECT)/
	-cp assets/*.wav $(DIST)/$(PROJECT)/
	@echo "Staged $(DIST)/$(PROJECT)  ->  copy the whole folder to the PSP"

psplink-stage: all
	mkdir -p $(PSPLINK_HOST_DIR)
	cp $(BUILD)/app/$(PROJECT).prx $(BUILD)/app/$(PROJECT).elf $(BUILD)/helper/ledhelper.prx $(PSPLINK_HOST_DIR)/
	-cp assets/*.wav $(PSPLINK_HOST_DIR)/
	@echo "Staged $(PSPLINK_HOST_DIR) (served by usbhostfs_pc)"

clean:
	rm -rf $(BUILD) $(DIST)

endif
