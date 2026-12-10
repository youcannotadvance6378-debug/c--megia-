# Frame Tap U - requiere devkitPro con: wiiu-dev ppc-freetype wiiu-sdl2
.SUFFIXES:

ifeq ($(strip $(DEVKITPRO)),)
$(error "Define DEVKITPRO, por ejemplo: export DEVKITPRO=/opt/devkitpro")
endif

TOPDIR ?= $(CURDIR)

# Al cambiar de version: tambien VERSION en src/main.c y `python3 tools/make_icon.py <version>`
APP_VERSION   := 0.5.6
APP_NAME      := Frame Tap U $(APP_VERSION)
APP_SHORTNAME := Frame Tap U $(APP_VERSION)
APP_ICON      := $(TOPDIR)/icon.png
APP_AUTHOR    := frametap

include $(DEVKITPRO)/wut/share/wut_rules

TARGET   := frametap
BUILD    := build
SOURCES  := src
INCLUDES := src

CFLAGS   := -std=gnu11 -O2 -Wall -ffunction-sections -fdata-sections $(MACHDEP) \
            $(INCLUDE) -D__WIIU__ -D__WUT__ -D_GNU_SOURCE
ASFLAGS  := $(ARCH)
LDFLAGS   = $(ARCH) $(RPXSPECS) -Wl,-Map,$(notdir $*.map)
LIBS     := $(shell $(DEVKITPRO)/portlibs/wiiu/bin/powerpc-eabi-pkg-config --libs freetype2 sdl2) -lwut -lm
LIBDIRS  := $(PORTLIBS) $(WUT_ROOT)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT  := $(CURDIR)/$(TARGET)
export TOPDIR  := $(CURDIR)
export VPATH   := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR := $(CURDIR)/$(BUILD)
CFILES         := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
export LD      := $(CC)
export OFILES  := $(CFILES:.c=.o)
export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
                  $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                  -I$(DEVKITPRO)/portlibs/ppc/include/freetype2 -I$(DEVKITPRO)/portlibs/wiiu/include/SDL2 -I$(DEVKITPRO)/portlibs/ppc/include/SDL2 -I$(CURDIR)/$(BUILD)
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

.PHONY: all $(BUILD) clean test

all: $(BUILD)

$(BUILD):
	@mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@rm -rf $(BUILD) $(TARGET).elf $(TARGET).rpx $(TARGET).wuhb

else

DEPENDS := $(OFILES:.o=.d)

.PHONY: all
all: $(OUTPUT).wuhb

$(OUTPUT).wuhb: $(OUTPUT).rpx
$(OUTPUT).rpx:  $(OUTPUT).elf
$(OUTPUT).elf:  $(OFILES)

-include $(DEPENDS)

endif
