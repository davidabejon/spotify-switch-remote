# spotify-switch: devkitA64 + libnx. `make` builds spotify-switch.nro.

ifeq ($(strip $(DEVKITPRO)),)
$(error "Set DEVKITPRO, e.g. export DEVKITPRO=/opt/devkitpro")
endif

include $(DEVKITPRO)/libnx/switch_rules

ifneq ($(MAKECMDGOALS),clean)
ifeq ($(wildcard source/deps/mbedtls/library/ssl_tls.c),)
$(error "Dependencies missing: run python tools/fetch_deps.py")
endif
endif

TARGET      := spotify-switch
BUILD       := build
ROMFS       := romfs
APP_TITLE   := Spotify Switch
APP_AUTHOR  := David Abejon
APP_VERSION := 1.0.0
ICON        := icon.jpg

SRC_DIRS := source source/compat source/platform source/ui source/lang source/deps source/deps/mbedtls/library
CFILES   := $(foreach dir,$(SRC_DIRS),$(wildcard $(dir)/*.c))
OFILES   := $(CFILES:%.c=$(BUILD)/%.o)

PORTLIBS := $(PORTLIBS_PATH)/switch
INCLUDES := -Isource -Isource/compat -Isource/platform -Isource/ui -Isource/lang \
            -Isource/deps -isystem source/deps/mbedtls/include \
            -isystem $(LIBNX)/include -isystem $(PORTLIBS)/include \
            -isystem $(PORTLIBS)/include/SDL2

ARCH   := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS := -std=gnu11 -O2 -g -ffunction-sections -fdata-sections $(ARCH) \
          -D__SWITCH__ -DAPP_VERSION_STR='"$(APP_VERSION)"' \
          -DMBEDTLS_CONFIG_FILE='"mbedtls_config_switch.h"' $(INCLUDES)
WARN   := -Wall -Wextra

# Only the SDL2 and freetype pieces the renderer needs: not the portlibs'
# mbedTLS 2, which would clash with the one built here.
LIBS := -L$(PORTLIBS)/lib -L$(LIBNX)/lib -lSDL2_ttf -lSDL2 -lfreetype \
        -lharfbuzz -lfreetype -lpng16 -lbz2 -lz -lEGL -lGLESv2 -lglapi \
        -ldrm_nouveau -lnx -lstdc++ -lm

NROFLAGS := --icon=$(CURDIR)/$(ICON) --nacp=$(TARGET).nacp --romfsdir=$(CURDIR)/$(ROMFS)

.PHONY: all clean

all: $(TARGET).nro

$(TARGET).nro: $(TARGET).elf $(TARGET).nacp $(shell find $(ROMFS) -type f)

$(TARGET).elf: $(OFILES)
	$(CC) -specs=$(LIBNX)/switch.specs $(ARCH) -Wl,--gc-sections \
		-Wl,-Map,$(BUILD)/$(TARGET).map $(OFILES) $(LIBS) -o $@

$(BUILD)/source/deps/%.o: source/deps/%.c
	@mkdir -p $(@D)
	@echo $<
	@$(CC) -MMD -MP $(CFLAGS) -w -c $< -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	@echo $<
	@$(CC) -MMD -MP $(CFLAGS) $(WARN) -c $< -o $@

clean:
	rm -rf $(BUILD) $(TARGET).nro $(TARGET).elf $(TARGET).nacp

# mbedTLS's headers are -isystem, so -MMD never lists its configuration, and
# a change to it moves the layout of its structs.
$(OFILES): source/platform/mbedtls_config_switch.h source/platform/threading_alt.h

-include $(OFILES:.o=.d)
