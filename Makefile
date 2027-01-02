# SPDX-License-Identifier: GPL-2.0-only
# KaiHEN Manager: a homebrew app that updates kaiHEN and reloads it without a
# restart of the console.
#   make REPOSITORY=NAME/kaihen   makes a fork the first choice
DEVKITPRO ?= /opt/devkitpro
LIBOUNCE ?= $(DEVKITPRO)/libounce
PORTLIBS ?= $(DEVKITPRO)/portlibs/switch
REPOSITORY ?= ouncebrew/kaihen
# Where this app's own updates come from, and its version: the tag of its release.
MANAGER ?= kusan-reveur/kaihen-manager
VERSION ?= 3.8.0
# The list of forks and plugins.
CATALOG ?= kusan-reveur/kaihen-catalog
include $(LIBOUNCE)/switch2_cpu.mk
PREFIX := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-
OUT := build
OBJECTS := $(patsubst source/%.c,$(OUT)/%.o,$(wildcard source/*.c))
ARCH := $(SWITCH2_CPU) -mtp=soft -fPIE
CFLAGS := $(ARCH) -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections \
    -fdata-sections -MMD -MP -D__SWITCH__ -D__SWITCH2__ \
    -DREPOSITORY='"$(REPOSITORY)"' -DMANAGER_REPOSITORY='"$(MANAGER)"' \
    -DMANAGER_VERSION='"$(VERSION)"' -DCATALOG_REPOSITORY='"$(CATALOG)"' \
    -Ithird_party/libkaihen -I$(LIBOUNCE)/include -isystem $(PORTLIBS)/include
LDFLAGS := $(ARCH) -specs=$(OUT)/switch.specs -Wl,--gc-sections
LIBS := -L$(LIBOUNCE)/lib -L$(PORTLIBS)/lib -ljson-c -lminizip -lz -lounce_core -lm

all: $(OUT)/kaihen-manager.nro

$(OUT):
	mkdir -p $@

$(OUT)/switch.specs: $(LIBOUNCE)/switch.specs | $(OUT)
	sed 's|%:getenv(DEVKITPRO /libnx/switch.ld)|$(abspath $(LIBOUNCE))/switch.ld|' $< > $@

# Changes only when one of these does.
SETTINGS := $(REPOSITORY) $(MANAGER) $(VERSION) $(CATALOG)
$(OUT)/settings: FORCE | $(OUT)
	echo '$(SETTINGS)' | cmp -s - $@ || echo '$(SETTINGS)' > $@

$(OUT)/sources.o $(OUT)/manager.o $(OUT)/catalog.o $(OUT)/kaihen-manager.nacp: $(OUT)/settings

$(OUT)/%.o: source/%.c | $(OUT)
	$(PREFIX)gcc $(CFLAGS) -c $< -o $@

$(OUT)/kaihen-manager.elf: $(OBJECTS) $(OUT)/switch.specs
	$(PREFIX)gcc $(LDFLAGS) $(OBJECTS) $(LIBS) -o $@

$(OUT)/kaihen-manager.nacp: Makefile | $(OUT)
	$(DEVKITPRO)/tools/bin/nacptool --create "KaiHEN Manager" "kusan-reveur" "$(VERSION)" $@

$(OUT)/kaihen-manager.nro: $(OUT)/kaihen-manager.elf $(OUT)/kaihen-manager.nacp icon.jpg
	$(DEVKITPRO)/tools/bin/elf2nro $< $@ --nacp=$(OUT)/kaihen-manager.nacp --icon=icon.jpg

clean:
	rm -rf $(OUT)

FORCE:

-include $(OBJECTS:.o=.d)
.PHONY: all clean FORCE
