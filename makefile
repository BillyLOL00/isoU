ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>devkitPro")
endif

export WUT_ROOT := $(DEVKITPRO)/wut
include $(WUT_ROOT)/share/wut_rules

TARGET        := IsoU
BUILD         := build
SOURCES       := source
INCLUDES      := include

APP_NAME      := IsoU
APP_AUTHOR    := Custom Homebrew
APP_SHORTNAME := IsoU

LIBS          := -lwut -lm
LIBDIRS       := $(WUT_ROOT)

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

export LD     := $(CXX)

CFLAGS        := -g -O2 -Wall -mcpu=750 -meabi -mhard-float $(INCLUDE)
CXXFLAGS      := $(CFLAGS) -std=c++17
LDFLAGS       := -g -mcpu=750 -meabi -mhard-float -Wl,-Map,$(notdir $@).map

.PHONY: all clean

all: $(OUTPUT).wuhb

$(OUTPUT).rpx: $(OFILES)

clean:
	@rm -fr $(BUILD) $(OUTPUT).rpx $(OUTPUT).elf $(OUTPUT).wuhb
