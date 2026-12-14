#---------------------------------------------------------------------------------
# Dragons Crown Nx (libnx homebrew). Build: make  (needs devkitPro: switch-dev switch-freetype switch-mbedtls switch-zlib)
#---------------------------------------------------------------------------------
.SUFFIXES:
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif
TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

TARGET      := ps4nx_installer
BUILD       := build
SOURCES     := source
INCLUDES    := source
ROMFS       := romfs
APP_TITLE   := Dragons Crown Nx
APP_AUTHOR  := 루카
APP_VERSION := 1.0
ICON        := icon.jpg

ARCH     := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS   := -DPX_VERSION='"$(APP_VERSION)"' -g -O2 -Wall -Wno-unused-function -ffunction-sections $(ARCH) $(DEFINES) $(INCLUDE) -D__SWITCH__ \
            $(shell $(PORTLIBS)/bin/aarch64-none-elf-pkg-config --cflags freetype2 2>/dev/null || echo -I$(PORTLIBS)/include/freetype2)
CXXFLAGS := $(CFLAGS) -std=gnu++20 -fno-rtti -fexceptions -I$(TOPDIR)/third_party/xxhash
ASFLAGS  := -g $(ARCH)
LDFLAGS  = -specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)
PKGCONF  := $(PORTLIBS)/bin/aarch64-none-elf-pkg-config
LIBS     := $(shell $(PKGCONF) --libs freetype2 2>/dev/null || echo -lfreetype -lharfbuzz -lfreetype -lpng -lbz2 -lz) -lmbedcrypto -lnx -lstdc++ -lm
LIBDIRS  := $(PORTLIBS) $(LIBNX)

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT  := $(CURDIR)/$(TARGET)
export TOPDIR  := $(CURDIR)
export VPATH   := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR := $(CURDIR)/$(BUILD)
CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
export LD      := $(CXX)
export OFILES  := $(CFILES:.c=.o) $(CPPFILES:.cpp=.o)
export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) $(foreach dir,$(LIBDIRS),-I$(dir)/include) -I$(CURDIR)/$(BUILD)
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)
export APP_ICON := $(TOPDIR)/$(ICON)
export NROFLAGS += --icon=$(APP_ICON) --nacp=$(CURDIR)/$(TARGET).nacp --romfsdir=$(CURDIR)/$(ROMFS)
.PHONY: $(BUILD) clean all
all: $(BUILD)
	@cp "$(TARGET).nro" "Dragons Crown Nx _installer.nro"
$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile
clean:
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).nacp $(TARGET).elf "Dragons Crown Nx _installer.nro"
else
.PHONY: all
DEPENDS := $(OFILES:.o=.d)
all: $(OUTPUT).nro
$(OUTPUT).nro: $(OUTPUT).elf $(OUTPUT).nacp
$(OUTPUT).elf: $(OFILES)
-include $(DEPENDS)
endif
