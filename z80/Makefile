# #######################################################################
# ###                                                                 ###
# ###                     Z80M Z80 side - Makefile                    ###
# ###                                                                 ###
# #######################################################################
# Needs z88dk-z80asm and zcc (z88dk) and a host C compiler for tools/bin2h.
#
#   make          monitor.bin, cpm.bin, xr.com and xs.com, then the firmware
#                 headers ../firmware/include/monitor_bin.h, cpm_bin.h,
#                 cpm_sym.h (patch points, tools/cpmsym.sh), xr_bin.h and
#                 xs_bin.h; ls.com (C, ls/ and lib/; not in the firmware,
#                 it goes to a disk by XR or cpmtools); fm.com the same
#                 (fm/ and lib/)
#   make check    builds into build/ and fails if a committed header
#                 differs (stale); builds ls.com and fm.com
#   make clean
#
# cpm.bin = CCP+BDOS ($E300-$F9FF, exactly 5888 bytes, checked) followed by
# the BIOS from $FA00.

Z80ASM  ?= z88dk-z80asm
ZCC     ?= zcc
# zcc finds its target configs from its own path only when started with one;
# from make it is started bare and falls back to c:/z88dk. Without ZCCCFG in
# the environment it is taken from where zcc is.
ZCCCFG  ?= $(abspath $(dir $(shell command -v $(ZCC)))../lib/config)
export ZCCCFG
HOSTCC  ?= gcc
BUILD   = build
INCLUDE = ../firmware/include
BIN2H   = $(BUILD)/bin2h.exe
CCP_BDOS_SIZE = 5888
# the largest .COM the CCP loads ($E300 - $0100 - 128: the CCP refuses a
# record whose end reaches CBASE, the last one too)
COM_MAX = 57728
ZFLAGS  = +cpm -clib=sdcc_iy -SO3 -Ilib -create-app -m
LIB_SRC = lib/sysprop.c lib/syspropnum.c lib/dirscan.c lib/dirsort.c lib/work.c \
          lib/dirline.c lib/dirname.c lib/match.c lib/term.c
LIB_H   = lib/sysprop.h lib/dir.h lib/work.h lib/term.h lib/cpmdef.h
LS_SRC  = ls/main.c ls/args.c ls/layout.c ls/print.c
FM_SRC  = fm/main.c fm/panel.c fm/key.c fm/draw.c fm/prompt.c fm/ops.c

.PHONY: all check clean

# a target whose recipe fails is removed (else a wrong-size cpm22.bin would
# count as up to date on the next run)
.DELETE_ON_ERROR:

all: $(INCLUDE)/monitor_bin.h $(INCLUDE)/cpm_bin.h $(INCLUDE)/cpm_sym.h $(INCLUDE)/xr_bin.h $(INCLUDE)/xs_bin.h $(BUILD)/ls.com $(BUILD)/fm.com

$(BUILD):
	mkdir -p $(BUILD)

$(BIN2H): ../tools/bin2h.c | $(BUILD)
	$(HOSTCC) -std=c99 -Wall -Wextra -Werror -o $@ $<

$(BUILD)/monitor.bin: monitor.z80 Makefile | $(BUILD)
	$(Z80ASM) -b -l -m -O$(BUILD) -o=$@ monitor.z80

$(BUILD)/cpm22.bin: cpm22.z80 Makefile | $(BUILD)
	$(Z80ASM) -b -l -m -O$(BUILD) -o=$@ cpm22.z80
	test $$(wc -c < $@) -eq $(CCP_BDOS_SIZE)

$(BUILD)/bios.bin: bios.z80 Makefile | $(BUILD)
	$(Z80ASM) -b -l -m -O$(BUILD) -o=$@ bios.z80
	# the buffers behind the image must end at or below $$10000
	test $$(printf '%d' 0x$$(grep '^buffers_end' $(BUILD)/bios.map | sed 's/.*= \$$//; s/ .*//')) -le 65536

$(BUILD)/cpm.bin: $(BUILD)/cpm22.bin $(BUILD)/bios.bin
	cat $(BUILD)/cpm22.bin $(BUILD)/bios.bin > $@

# XR and XS: CP/M programs at $$0100, installed on A: by the controller
$(BUILD)/%.com: %.z80 xdefs.inc xutil.inc Makefile | $(BUILD)
	$(Z80ASM) -b -l -m -O$(BUILD) -o=$@ $<

# LS: zcc writes its side files (map, code image) next to the output, so it
# builds in a directory of its own; the case of the .COM name zcc picks
# differs between hosts (ls.COM, LS.COM), hence the glob
$(BUILD)/ls.com: $(LS_SRC) ls/ls.h $(LIB_SRC) $(LIB_H) Makefile | $(BUILD)
	mkdir -p $(BUILD)/ls
	$(ZCC) $(ZFLAGS) -Ils -o $(BUILD)/ls/ls $(LS_SRC) $(LIB_SRC)
	cp $$(ls $(BUILD)/ls/*.[Cc][Oo][Mm]) $@
	test $$(wc -c < $@) -le $(COM_MAX)
	@echo "ls.com $$(wc -c < $@) bytes (at most $(COM_MAX))"

$(BUILD)/fm.com: $(FM_SRC) fm/fm.h $(LIB_SRC) $(LIB_H) Makefile | $(BUILD)
	mkdir -p $(BUILD)/fm
	$(ZCC) $(ZFLAGS) -Ifm -o $(BUILD)/fm/fm $(FM_SRC) $(LIB_SRC)
	cp $$(ls $(BUILD)/fm/*.[Cc][Oo][Mm]) $@
	test $$(wc -c < $@) -le $(COM_MAX)
	@echo "fm.com $$(wc -c < $@) bytes (at most $(COM_MAX))"

$(INCLUDE)/xr_bin.h: $(BUILD)/xr.com $(BIN2H)
	./$(BIN2H) $< $@ XR_COM

$(INCLUDE)/xs_bin.h: $(BUILD)/xs.com $(BIN2H)
	./$(BIN2H) $< $@ XS_COM

$(INCLUDE)/monitor_bin.h: $(BUILD)/monitor.bin $(BIN2H)
	./$(BIN2H) $< $@ MONITOR_BIN

$(INCLUDE)/cpm_bin.h: $(BUILD)/cpm.bin $(BIN2H)
	./$(BIN2H) $< $@ CPM_BIN

# the operands the controller patches (checks their opcodes)
$(INCLUDE)/cpm_sym.h: $(BUILD)/cpm.bin ../tools/cpmsym.sh
	sh ../tools/cpmsym.sh $(BUILD)/cpm22.map $(BUILD)/bios.map $< $@

check: $(BUILD)/monitor.bin $(BUILD)/cpm.bin $(BUILD)/xr.com $(BUILD)/xs.com $(BUILD)/ls.com $(BUILD)/fm.com $(BIN2H)
	./$(BIN2H) $(BUILD)/monitor.bin $(BUILD)/monitor_bin.h MONITOR_BIN
	cmp $(BUILD)/monitor_bin.h $(INCLUDE)/monitor_bin.h
	./$(BIN2H) $(BUILD)/cpm.bin $(BUILD)/cpm_bin.h CPM_BIN
	cmp $(BUILD)/cpm_bin.h $(INCLUDE)/cpm_bin.h
	sh ../tools/cpmsym.sh $(BUILD)/cpm22.map $(BUILD)/bios.map $(BUILD)/cpm.bin $(BUILD)/cpm_sym.h
	cmp $(BUILD)/cpm_sym.h $(INCLUDE)/cpm_sym.h
	./$(BIN2H) $(BUILD)/xr.com $(BUILD)/xr_bin.h XR_COM
	cmp $(BUILD)/xr_bin.h $(INCLUDE)/xr_bin.h
	./$(BIN2H) $(BUILD)/xs.com $(BUILD)/xs_bin.h XS_COM
	cmp $(BUILD)/xs_bin.h $(INCLUDE)/xs_bin.h
	@echo "monitor_bin.h, cpm_bin.h, cpm_sym.h, xr_bin.h and xs_bin.h are up to date"

clean:
	rm -rf $(BUILD)
