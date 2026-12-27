# #######################################################################
# ###                                                                 ###
# ###                 Host unit tests - Makefile                      ###
# ###                                                                 ###
# #######################################################################
# PC compiler (e.g. w64devkit g++ or Linux g++).
#
#   make test     build and run all, stops at the first failing program

CXX      = g++
FW       = ../../firmware
BUILD    = build
CXXFLAGS = -std=gnu++14 -Wall -Wextra -Werror -funsigned-char -I$(FW)/include -I.
COMMON   = testlib.cpp testlib.h Makefile
ZLIB     = ../../z80/lib
ZLS      = ../../z80/ls
ZFM      = ../../z80/fm

.PHONY: test clean bin2h_check cpmput_check cpmfile_check

test: $(BUILD)/test_config.exe $(BUILD)/test_ramtest.exe $(BUILD)/test_ioreq.exe $(BUILD)/test_fat.exe $(BUILD)/test_disk.exe $(BUILD)/test_nor.exe $(BUILD)/test_ser.exe $(BUILD)/test_cpmpatch.exe $(BUILD)/test_props.exe $(BUILD)/test_ls.exe $(BUILD)/test_fm.exe
	./$(BUILD)/test_config.exe
	./$(BUILD)/test_ramtest.exe
	./$(BUILD)/test_ioreq.exe
	./$(BUILD)/test_fat.exe
	./$(BUILD)/test_disk.exe
	./$(BUILD)/test_nor.exe
	./$(BUILD)/test_ser.exe
	./$(BUILD)/test_cpmpatch.exe
	./$(BUILD)/test_props.exe
	./$(BUILD)/test_ls.exe
	./$(BUILD)/test_fm.exe
	$(MAKE) bin2h_check
	$(MAKE) cpmput_check
	$(MAKE) cpmfile_check

$(BUILD)/test_config.exe: test_config.cpp $(FW)/src/config.cpp $(FW)/include/config.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_config.cpp testlib.cpp $(FW)/src/config.cpp

$(BUILD)/test_cpmpatch.exe: test_cpmpatch.cpp $(FW)/src/cpmpatch.cpp $(FW)/include/cpmpatch.h $(FW)/include/cpm_sym.h $(FW)/include/config.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_cpmpatch.cpp testlib.cpp $(FW)/src/cpmpatch.cpp

$(BUILD)/test_props.exe: test_props.cpp $(FW)/src/props.cpp $(FW)/include/props.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_props.cpp testlib.cpp $(FW)/src/props.cpp

# the Z80 side's files without CP/M calls, compiled as C++ by g++
ZPURE    = $(ZLIB)/syspropnum.c $(ZLIB)/dirsort.c $(ZLIB)/dirline.c $(ZLIB)/dirname.c $(ZLIB)/match.c

$(BUILD)/test_ls.exe: test_ls.cpp $(ZPURE) $(ZLIB)/sysprop.h $(ZLIB)/dir.h $(ZLS)/layout.c $(ZLS)/args.c $(ZLS)/ls.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(ZLIB) -I$(ZLS) -x c++ -o $@ test_ls.cpp testlib.cpp $(ZPURE) $(ZLS)/layout.c $(ZLS)/args.c

$(BUILD)/test_fm.exe: test_fm.cpp $(ZFM)/panel.c $(ZFM)/key.c $(ZFM)/fm.h $(ZLIB)/match.c $(ZLIB)/dirname.c $(ZLIB)/dir.h $(ZLIB)/term.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(ZLIB) -I$(ZFM) -x c++ -o $@ test_fm.cpp testlib.cpp $(ZFM)/panel.c $(ZFM)/key.c $(ZLIB)/match.c $(ZLIB)/dirname.c

$(BUILD)/test_ramtest.exe: test_ramtest.cpp $(FW)/src/ramtest.cpp $(FW)/include/ramtest.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_ramtest.cpp testlib.cpp $(FW)/src/ramtest.cpp

$(BUILD)/test_ioreq.exe: test_ioreq.cpp $(FW)/src/ioreq.cpp $(FW)/include/ioreq.h $(FW)/src/disk.cpp $(FW)/include/disk.h $(FW)/src/props.cpp $(FW)/include/props.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_ioreq.cpp testlib.cpp $(FW)/src/ioreq.cpp $(FW)/src/disk.cpp $(FW)/src/props.cpp

$(BUILD)/test_fat.exe: test_fat.cpp $(FW)/src/fat.cpp $(FW)/include/fat.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_fat.cpp testlib.cpp $(FW)/src/fat.cpp

$(BUILD)/test_disk.exe: test_disk.cpp $(FW)/src/disk.cpp $(FW)/include/disk.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_disk.cpp testlib.cpp $(FW)/src/disk.cpp

$(BUILD)/test_nor.exe: test_nor.cpp $(FW)/src/nor.cpp $(FW)/include/nor.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_nor.cpp testlib.cpp $(FW)/src/nor.cpp

$(BUILD)/test_ser.exe: test_ser.cpp $(FW)/src/ser.cpp $(FW)/include/ser.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_ser.cpp testlib.cpp $(FW)/src/ser.cpp

$(BUILD)/test_cpmfile.exe: test_cpmfile.cpp $(FW)/src/cpmfile.cpp $(FW)/include/cpmfile.h $(FW)/src/disk.cpp $(FW)/include/disk.h $(COMMON)
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_cpmfile.cpp testlib.cpp $(FW)/src/cpmfile.cpp $(FW)/src/disk.cpp

# cpmfile: the unit test, then its final image read back by the independent
# cpmput (list and byte-exact get; the last records padded with 1A)
cpmfile_check: $(BUILD)/test_cpmfile.exe $(BUILD)/cpmput.exe
	./$(BUILD)/test_cpmfile.exe $(BUILD)
	./$(BUILD)/cpmput.exe -l $(BUILD)/cf.dsk > $(BUILD)/cf.lst
	grep -q "^XR      .COM      6 records" $(BUILD)/cf.lst
	grep -q "^BIG     .BIN     71 records" $(BUILD)/cf.lst
	grep -q "^XS      .COM    313 records" $(BUILD)/cf.lst
	grep -q "^Z0      .BIN      0 records" $(BUILD)/cf.lst
	test $$(wc -l < $(BUILD)/cf.lst) -eq 4
	./$(BUILD)/cpmput.exe -g $(BUILD)/cf.dsk XR.COM $(BUILD)/cfg_xr.bin
	./$(BUILD)/cpmput.exe -g $(BUILD)/cf.dsk BIG.BIN $(BUILD)/cfg_big.bin
	./$(BUILD)/cpmput.exe -g $(BUILD)/cf.dsk XS.COM $(BUILD)/cfg_xs.bin
	test $$(wc -c < $(BUILD)/cfg_xr.bin) -eq 768
	cmp -n 700 $(BUILD)/cf_xr.bin $(BUILD)/cfg_xr.bin
	test "$$(tail -c 68 $(BUILD)/cfg_xr.bin | od -v -An -tx1 | tr -d " \n" | tr -d 1a)" = ""
	cmp -n 9000 $(BUILD)/cf_big.bin $(BUILD)/cfg_big.bin
	cmp -n 40000 $(BUILD)/cf_xs.bin $(BUILD)/cfg_xs.bin
	@echo "cpmfile checks passed"

# bin2h: "123456789" must give size 9, the bytes, CRC 0x6F91, no NUL byte
$(BUILD)/bin2h.exe: ../../tools/bin2h.c Makefile
	mkdir -p $(BUILD)
	gcc -std=c99 -Wall -Wextra -Werror -o $@ ../../tools/bin2h.c

bin2h_check: $(BUILD)/bin2h.exe
	printf "123456789" > $(BUILD)/b2h.bin
	./$(BUILD)/bin2h.exe $(BUILD)/b2h.bin $(BUILD)/b2h.h B2H
	grep -q "^#define B2H_SIZE 9$$" $(BUILD)/b2h.h
	grep -q "^#define B2H_CRC 0x6F91$$" $(BUILD)/b2h.h
	grep -q "^    0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39$$" $(BUILD)/b2h.h
	! grep -q "0x00" $(BUILD)/b2h.h
	@echo "bin2h checks passed"

# cpmput: put two files (40000 bytes = 313 records = two directory entries;
# 300 bytes = 3 records, read back as 384 with 84 bytes of 1A), list, get
# them back byte for byte; exactly 0, 16 and 32 KB (0, 128, 256 records,
# the edge cases of one entry); refuse a duplicate and a file over the
# 4064 KB of free space; -n truncates a longer existing file
$(BUILD)/cpmput.exe: ../../tools/cpmput.c Makefile
	mkdir -p $(BUILD)
	gcc -std=c99 -Wall -Wextra -Werror -Wstrict-prototypes -o $@ ../../tools/cpmput.c

cpmput_check: $(BUILD)/cpmput.exe
	seq 1 9000 | head -c 40000 > $(BUILD)/t2.txt
	head -c 300 $(BUILD)/t2.txt > $(BUILD)/t1.txt
	./$(BUILD)/cpmput.exe -n $(BUILD)/cp.dsk
	./$(BUILD)/cpmput.exe $(BUILD)/cp.dsk $(BUILD)/t1.txt $(BUILD)/t2.txt
	./$(BUILD)/cpmput.exe -l $(BUILD)/cp.dsk > $(BUILD)/cp.lst
	grep -q "^T1      .TXT      3 records" $(BUILD)/cp.lst
	grep -q "^T2      .TXT    313 records" $(BUILD)/cp.lst
	./$(BUILD)/cpmput.exe -g $(BUILD)/cp.dsk T1.TXT $(BUILD)/g1.txt
	./$(BUILD)/cpmput.exe -g $(BUILD)/cp.dsk T2.TXT $(BUILD)/g2.txt
	test $$(wc -c < $(BUILD)/g1.txt) -eq 384
	test $$(wc -c < $(BUILD)/g2.txt) -eq 40064
	cmp -n 300 $(BUILD)/t1.txt $(BUILD)/g1.txt
	cmp -n 40000 $(BUILD)/t2.txt $(BUILD)/g2.txt
	test "$$(tail -c 84 $(BUILD)/g1.txt | od -v -An -tx1 | tr -d " \n" | tr -d 1a)" = ""
	! ./$(BUILD)/cpmput.exe $(BUILD)/cp.dsk $(BUILD)/t1.txt
	head -c 4200000 /dev/zero > $(BUILD)/big.bin
	! ./$(BUILD)/cpmput.exe $(BUILD)/cp.dsk $(BUILD)/big.bin
	head -c 0 /dev/zero > $(BUILD)/z0.bin
	head -c 16384 /dev/zero > $(BUILD)/z16.bin
	head -c 32768 /dev/zero > $(BUILD)/z32.bin
	./$(BUILD)/cpmput.exe $(BUILD)/cp.dsk $(BUILD)/z0.bin $(BUILD)/z16.bin $(BUILD)/z32.bin
	./$(BUILD)/cpmput.exe -l $(BUILD)/cp.dsk > $(BUILD)/cp.lst
	grep -q "^Z0      .BIN      0 records" $(BUILD)/cp.lst
	grep -q "^Z16     .BIN    128 records" $(BUILD)/cp.lst
	grep -q "^Z32     .BIN    256 records" $(BUILD)/cp.lst
	head -c 5000000 /dev/zero > $(BUILD)/long.dsk
	./$(BUILD)/cpmput.exe -n $(BUILD)/long.dsk
	test $$(wc -c < $(BUILD)/long.dsk) -eq 4194304
	@echo "cpmput checks passed"

clean:
	rm -rf $(BUILD)
