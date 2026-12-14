TARGET        := IsoU
BUILD         := build
SOURCES       := source
INCLUDES      := include

APP_NAME      := IsoU
APP_AUTHOR    := Custom Homebrew
APP_SHORTNAME := IsoU

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>devkitPro")
endif

export WUT_ROOT := $(DEVKITPRO)/wut
export PORTLIBS := $(DEVKITPRO)/portlibs/wiiu

include $(WUT_ROOT)/share/wut_rules

LIBS          := -lwut -lm
LIBDIRS       := $(WUT_ROOT) $(PORTLIBS)

export OUTPUT := $(CURDIR)/$(TARGET)
export VPATH  := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR := $(CURDIR)/$(BUILD)

$(shell mkdir -p $(BUILD))

CFILES        := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES      := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
OFILES        := $(CPPFILES:.cpp=.o) $(CFILES:.c=.o)

export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
                  $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                  -I$(CURDIR)/$(BUILD)

export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

ARCH          := -mcpu=750 -meabi -mhard-float
CFLAGS        := -g -O2 -Wall $(ARCH) $(DEFINES) $(INCLUDE)
CXXFLAGS      := $(CFLAGS) -std=c++17
LDFLAGS       := $(ARCH) -Wl,-Map,$(notdir $@).map

.PHONY: all clean

all: $(OUTPUT).wuhb

$(OUTPUT).wuhb: $(OUTPUT).rpx
	wuhbtool $< $@ --name="$(APP_NAME)" --short-name="$(APP_SHORTNAME)" --author="$(APP_AUTHOR)"

$(OUTPUT).rpx: $(OFILES)

clean:
	@rm -fr $(BUILD) $(OUTPUT).rpx $(OUTPUT).wuhb

