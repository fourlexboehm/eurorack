# Copyright 2016 Emilie Gillet.
# 
# Author: Emilie Gillet (emilie.o.gillet@gmail.com)
# 
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
# 
# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.
# 
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
# THE SOFTWARE.
# 
# See http://creativecommons.org/licenses/MIT/ for more information.

# Hardware profile. Use `make HARDWARE=brains` or the `brains` shortcut target
# below for the STM32H750 Brains port.
HARDWARE ?= plaits
PLAITS_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
# All paths below are relative to the repository root.
REPO_ROOT := $(abspath $(PLAITS_DIR)..)

APPLICATION_LARGE = TRUE

ifeq ($(HARDWARE),brains)

F_CRYSTAL      = 8000000L
# App inherits clocks from the bootloader (400 MHz SYSCLK); F_CPU documents
# the real core clock for any cycle-counted code.
F_CPU          = 400000000L
SYSCLOCK       = SYSCLK_FREQ_400MHz
FAMILY         = h7xx
OPTIMIZATION   = -Os

H7_MODEL   = STM32H750xx
H7_STARTUP = startup_stm32h743xx
H7_LINKER  = stmlib/linker_scripts/stm32h7xx_sram_application_large.ld

PROJECT_CONFIGURATION = -DPLAITSHW_BRAINS \
	-DCFG_TUSB_MCU=OPT_MCU_STM32H7 \
	-DCFG_TUSB_CONFIG_FILE=\"plaits/drivers/tusb_config.h\" \
	-Iplaits/third_party/tinyusb/src \
	-Iplaits/third_party/tinyusb/hw

TARGET         = plaits_brains
TOOLCHAIN_PATH ?= /opt/homebrew/

else ifeq ($(HARDWARE),plaits)

# System specifications
F_CRYSTAL      = 8000000L
F_CPU          = 72000000L
SYSCLOCK       = SYSCLK_FREQ_72MHz
FAMILY         = f37x
# USB            = enabled

BOOTLOADER        = plaits_bootloader

# Preferred upload command
UPLOAD_COMMAND  = upload_combo_jtag_erase_first

TARGET         = plaits
TOOLCHAIN_PATH ?= /usr/local/arm-4.8.3/

else
$(error Unknown HARDWARE '$(HARDWARE)'; expected 'plaits' or 'brains')
endif

# Packages to build
PACKAGES       = plaits \
		plaits/drivers \
		$(BRAINS_PACKAGES) \
		plaits/dsp \
		plaits/dsp/fm \
		plaits/dsp/fx \
		plaits/dsp/chords \
		plaits/dsp/drum_modelling \
		plaits/dsp/engine \
		plaits/dsp/engine2 \
		plaits/dsp/physical_modelling \
		plaits/dsp/speech \
		stm_audio_bootloader/fsk \
		stmlib/dsp \
		stmlib/utils \
		stmlib/system
RESOURCES      = plaits/resources

ifeq ($(HARDWARE),brains)
BRAINS_PACKAGES = plaits/third_party/tinyusb/src \
		plaits/third_party/tinyusb/src/common \
		plaits/third_party/tinyusb/src/device \
		plaits/third_party/tinyusb/src/class/midi \
		plaits/third_party/tinyusb/src/portable/synopsys/dwc2
endif

include $(REPO_ROOT)/stmlib/makefile.inc

BIN_IMAGE = build/$(TARGET)/$(TARGET).bin
QSPI_IMAGE = build/$(TARGET)/$(TARGET).qspi.bin

# The shortcut targets re-enter make at the repository root, so
# `make -C plaits brains` and `make -f plaits/makefile HARDWARE=brains`
# from the root behave identically.
ROOT_MAKE := $(MAKE) -C $(REPO_ROOT) -f plaits/makefile HARDWARE=brains

brains:
	$(ROOT_MAKE) all

brains-package:
	$(ROOT_MAKE) package

brains-flash:
	$(ROOT_MAKE) flash

brains-swd:
	$(ROOT_MAKE) swd

brains-reset:
	$(ROOT_MAKE) reset

.PHONY: brains brains-package brains-flash brains-swd brains-reset

ifeq ($(HARDWARE),brains)
# External brain_surgery checkout, used only for the `chksum` QSPI image
# header tool. Clone https://github.com/rj1804/brain_surgery alongside this
# repo, or override on the command line:
#   make brains-package BRAIN_SURGERY_DIR=/path/to/brain_surgery
BRAIN_SURGERY_DIR ?= $(PLAITS_DIR)brain_surgery

package: $(BIN_IMAGE)
	$(MAKE) -C $(BRAIN_SURGERY_DIR) chksum
	$(BRAIN_SURGERY_DIR)/chksum $(BIN_IMAGE) $(QSPI_IMAGE)

FLASH_DEVICE ?=

ifeq ($(shell uname -s),Darwin)
FLASH_DD = sudo dd
else
FLASH_DD = dd
endif

flash: package
	@if [ -z "$(FLASH_DEVICE)" ]; then \
		FLASH_DEVICE=$$(python3 $(PLAITS_DIR)tools/select_flash_device.py); \
	fi; \
	$(FLASH_DD) if=$(QSPI_IMAGE) of=$$FLASH_DEVICE bs=4096

# Load directly to SRAM via ST-Link (fast dev cycle, bypasses bootloader).
swd: $(BIN_IMAGE)
	@SP=$$(xxd -s 0 -l 4 -e $(BIN_IMAGE) | awk '{print "0x"$$2}') && \
	PC=$$(xxd -s 4 -l 4 -e $(BIN_IMAGE) | awk '{print "0x"$$2}') && \
	echo "Loading to SRAM, SP=$$SP PC=$$PC" && \
	openocd -f interface/stlink.cfg -f target/stm32h7x.cfg \
		-c "init; reset halt; load_image $(BIN_IMAGE) 0x24000000; reg sp $$SP; reg pc $$PC; resume; exit"

reset:
	openocd -f interface/stlink.cfg -f target/stm32h7x.cfg -c "init; reset; exit"
endif

ifeq ($(HARDWARE),plaits)
# Rule for building the firmware update file
wav:  $(TARGET_BIN)
	python stm_audio_bootloader/qpsk/encoder.py \
		-t stm32f3 -k -s 48000 -b 12000 -c 6000 -p 256 \
		$(TARGET_BIN)

user_data_image:
	$(BASE_JTAG_CMD) \
		-c "dump_image plaits_user_data.bin 0x08007000 0x01000" \
		$(POSTLUDE)
endif
