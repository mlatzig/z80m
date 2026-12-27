# #######################################################################
# ###                                                                 ###
# ###                    Z80M firmware - Makefile                     ###
# ###                                                                 ###
# #######################################################################
# Reference build (local and GitHub Actions). Z80M.cppproj must list the
# same SRCS/HDRS and flags; tools\check-cppproj.ps1 checks that.
#
#   make          build/z80m.elf .hex .eep .map, prints the size
#   make clean

MCU     = atmega328p
F_CPU   = 20000000UL
TARGET  = z80m
BUILD   = build

SRCS    = src/main.cpp src/core.cpp src/config.cpp src/uart.cpp src/setup.cpp src/port.cpp src/ramtest.cpp src/mem.cpp src/ioreq.cpp src/bus.cpp src/sd.cpp src/fat.cpp src/disk.cpp src/cpmfile.cpp src/nor.cpp src/ser.cpp src/cpmpatch.cpp src/props.cpp
HDRS    = include/core.h include/config.h include/uart.h include/setup.h include/pins.h include/port.h include/ramtest.h include/mem.h include/ioreq.h include/bus.h include/monitor_bin.h include/sd.h include/fat.h include/disk.h include/cpm_bin.h include/cpmfile.h include/xr_bin.h include/xs_bin.h include/nor.h include/ser.h include/cpmpatch.h include/cpm_sym.h include/props.h

CXX     = avr-g++
OBJCOPY = avr-objcopy
SIZE    = avr-size

CXXFLAGS = -mmcu=$(MCU) -DF_CPU=$(F_CPU) -DNDEBUG -Os -std=gnu++14 -Wall -Wextra -funsigned-char -funsigned-bitfields -fpack-struct -fshort-enums -ffunction-sections -fdata-sections -Iinclude
LDFLAGS  = -mmcu=$(MCU) -Wl,--gc-sections -Wl,-Map=$(BUILD)/$(TARGET).map

OBJS = $(SRCS:src/%.cpp=$(BUILD)/%.o)

.PHONY: all size clean

all: $(BUILD)/$(TARGET).hex $(BUILD)/$(TARGET).eep size

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: src/%.cpp $(HDRS) Makefile | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJS)

$(BUILD)/$(TARGET).hex: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O ihex -R .eeprom -R .fuse -R .lock -R .signature $< $@

$(BUILD)/$(TARGET).eep: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O ihex -j .eeprom --set-section-flags=.eeprom=alloc,load --change-section-lma .eeprom=0 --no-change-warnings $< $@

size: $(BUILD)/$(TARGET).elf
	$(SIZE) $<

clean:
	rm -rf $(BUILD)
