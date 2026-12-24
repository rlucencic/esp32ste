# Host build of the STE core: make -C components/atari_st/host run TOS=roms/tos162.img
ROOT      := ../../..
MUSASHI   := ../../../../esp32emu/components/musashi
EMUDBG    := ../../../../esp32emu/components/emudbg
DISKSPACE := ../../../../esp32emu/components/diskspace
Z8530     := ../../../../esp32emu/components/z8530
AM7990    := ../../../../esp32emu/components/am7990
USERNET   := ../../../../esp32emu/components/usernet
ST        := ..
BUILD     := build
CFLAGS    := -O2 -g -Wall -DM68K_INSTRUCTION_HOOK=2 -DM68K_PREFETCH -DM68K_BUS_SLOTS -DM68K_DIVIDE_TIMING -DM68K_FAULT_ADDRESS -I$(ST)/include -I$(ST) -I$(MUSASHI) -I$(MUSASHI)/musashi -I$(MUSASHI)/generated -I$(EMUDBG)/include -I$(DISKSPACE)/include -I$(Z8530)/include -I$(AM7990)/include -I$(USERNET)/include
TOS       ?= $(ROOT)/roms/tos162.img
FRAMES    ?= 600
RAM_KB    ?= 1024
MONITOR   ?= color

ST_SRCS   := $(wildcard $(ST)/*.c)
M68K_SRCS := $(MUSASHI)/musashi/m68kcpu.c $(MUSASHI)/musashi/m68kdasm.c \
             $(MUSASHI)/musashi/softfloat/softfloat.c $(MUSASHI)/generated/m68kops.c \
             $(MUSASHI)/m68k_dbg.c
ST_OBJS   := $(patsubst $(ST)/%.c,$(BUILD)/st/%.o,$(ST_SRCS))
M68K_OBJS := $(patsubst $(MUSASHI)/%.c,$(BUILD)/m68k/%.o,$(M68K_SRCS)) \
             $(BUILD)/emudbg.o $(BUILD)/emudbg_posix.o
DS_OBJS   := $(BUILD)/diskspace_fat.o
CHIP_OBJS := $(BUILD)/z8530.o $(BUILD)/am7990.o     # (the Mega STE's SCC, scc.c; its VME LAN card, vme.c)
HOST_OBJS := $(BUILD)/usernet.o         # (host_main.c's ST_NET: the LAN card's cable)

# The TT030 (ST_TT, a 68030: sdltt's build): build-tt/tt_host <tos306.img> ...,
# its own objects (no 68000 bus slots, prefetch or fault address there)
TT_BUILD  := build-tt
SCSI      := ../../../../esp32emu/components/scsi
DSP56K    := ../../../../esp32emu/components/dsp56k
TT_CFLAGS := -O2 -g -Wall -DM68K_INSTRUCTION_HOOK=2 -DM68K_68030 -DM68K_FETCH_CALLBACKS -DST_TT -I$(ST)/include -I$(ST) -I$(MUSASHI) -I$(MUSASHI)/musashi -I$(MUSASHI)/generated -I$(EMUDBG)/include -I$(DISKSPACE)/include -I$(SCSI)/include -I$(Z8530)/include -I$(DSP56K)/include -I$(AM7990)/include -I$(USERNET)/include
DSP56K_SRCS := $(DSP56K)/dsp56k.c $(DSP56K)/dsp56k_rom.c $(DSP56K)/dsp56k_dis.c $(DSP56K)/dsp56k_jit.c
TT_OBJS   := $(patsubst $(ST)/%.c,$(TT_BUILD)/st/%.o,$(ST_SRCS)) \
             $(patsubst $(MUSASHI)/%.c,$(TT_BUILD)/m68k/%.o,$(M68K_SRCS)) \
             $(TT_BUILD)/emudbg.o $(TT_BUILD)/emudbg_posix.o $(TT_BUILD)/diskspace_fat.o $(TT_BUILD)/scsi.o $(TT_BUILD)/z8530.o $(TT_BUILD)/am7990.o $(TT_BUILD)/usernet.o \
             $(patsubst $(DSP56K)/%.c,$(TT_BUILD)/dsp56k/%.o,$(DSP56K_SRCS))

tt: $(TT_BUILD)/tt_host

$(TT_BUILD)/tt_host: host_main.c $(TT_OBJS)
	$(CC) $(TT_CFLAGS) $^ -lm -lpthread -o $@

# (esp32emu's chips' headers too: a struct changed there under an old tt.o
# is a machine with two layouts)
$(TT_BUILD)/st/%.o: $(ST)/%.c $(wildcard $(ST)/*.h $(ST)/include/*.h) $(SCSI)/include/scsi.h \
		$(Z8530)/include/z8530.h $(DSP56K)/include/dsp56k.h $(AM7990)/include/am7990.h
	@mkdir -p $(dir $@)
	$(CC) $(TT_CFLAGS) -c $< -o $@

$(TT_BUILD)/st/tt_mfp.o: $(ST)/mfp.c          # (tt_mfp.c includes it)

$(TT_BUILD)/m68k/%.o: $(MUSASHI)/%.c $(MUSASHI)/m68kconf.h $(EMUDBG)/include/emudbg.h $(wildcard $(MUSASHI)/musashi/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(TT_CFLAGS) -w -c $< -o $@

$(TT_BUILD)/emudbg.o $(TT_BUILD)/emudbg_posix.o: $(TT_BUILD)/%.o: $(EMUDBG)/%.c $(EMUDBG)/include/emudbg.h
	@mkdir -p $(dir $@)
	$(CC) $(TT_CFLAGS) -c $< -o $@

$(TT_BUILD)/diskspace_fat.o: $(DISKSPACE)/fat.c
	@mkdir -p $(dir $@)
	$(CC) $(TT_CFLAGS) -c $< -o $@

$(TT_BUILD)/am7990.o: $(AM7990)/am7990.c $(AM7990)/include/am7990.h
	@mkdir -p $(dir $@)
	$(CC) $(TT_CFLAGS) -c $< -o $@

$(TT_BUILD)/usernet.o: $(USERNET)/usernet.c $(USERNET)/include/usernet.h
	@mkdir -p $(dir $@)
	$(CC) $(TT_CFLAGS) -c $< -o $@

$(TT_BUILD)/scsi.o: $(SCSI)/scsi.c $(SCSI)/include/scsi.h
	@mkdir -p $(dir $@)
	$(CC) $(TT_CFLAGS) -c $< -o $@

$(TT_BUILD)/dsp56k/%.o: $(DSP56K)/%.c $(DSP56K)/include/dsp56k.h
	@mkdir -p $(dir $@)
	$(CC) $(TT_CFLAGS) -c $< -o $@

$(TT_BUILD)/z8530.o: $(Z8530)/z8530.c $(Z8530)/include/z8530.h
	@mkdir -p $(dir $@)
	$(CC) $(TT_CFLAGS) -c $< -o $@

run: $(BUILD)/st_host
	./$(BUILD)/st_host $(TOS) $(FRAMES) $(BUILD)/screen.ppm $(RAM_KB) $(MONITOR)
	sips -s format png $(BUILD)/screen.ppm --out $(BUILD)/screen.png >/dev/null

$(BUILD)/st_host: host_main.c $(ST_OBJS) $(M68K_OBJS) $(DS_OBJS) $(CHIP_OBJS) $(HOST_OBJS)
	$(CC) $(CFLAGS) $^ -lm -lpthread -o $@

$(BUILD)/st/%.o: $(ST)/%.c $(wildcard $(ST)/*.h $(ST)/include/*.h) $(Z8530)/include/z8530.h $(AM7990)/include/am7990.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/z8530.o: $(Z8530)/z8530.c $(Z8530)/include/z8530.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/am7990.o: $(AM7990)/am7990.c $(AM7990)/include/am7990.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/usernet.o: $(USERNET)/usernet.c $(USERNET)/include/usernet.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/m68k/%.o: $(MUSASHI)/%.c $(MUSASHI)/m68kconf.h $(EMUDBG)/include/emudbg.h $(wildcard $(MUSASHI)/musashi/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -w -c $< -o $@

$(BUILD)/%.o: $(EMUDBG)/%.c $(EMUDBG)/include/emudbg.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/diskspace_fat.o: $(DISKSPACE)/fat.c $(DISKSPACE)/include/diskspace.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# The blitter's fast loops against its generic one (blit_test.c)
$(BUILD)/blit_test: blit_test.c $(ST)/blitter.c $(wildcard $(ST)/*.h $(ST)/include/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $< -o $@

# .MSA images written back (msa_test.c): the packer, then the files' way
$(BUILD)/msa_test: msa_test.c $(ST)/floppy.c $(DS_OBJS) $(wildcard $(ST)/*.h $(ST)/include/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $< $(DS_OBJS) -o $@

# Pasti images formatted (stx_test.c): tracks as written, kept in the side file
$(BUILD)/stx_test: stx_test.c $(ST)/floppy.c $(DS_OBJS) $(wildcard $(ST)/*.h $(ST)/include/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $< $(DS_OBJS) -o $@

test: $(BUILD)/blit_test $(BUILD)/msa_test $(BUILD)/stx_test
	./$(BUILD)/blit_test 100000
	./$(BUILD)/msa_test
	./$(BUILD)/stx_test

# The wall clock through TOS (clock_test.c): make clock-test TOS_IMAGES="a.img b.img"
# (local TOS 1.62 and 2.06 images, any language) AHDI=roms/ahdi.img
TOS_IMAGES ?= $(ROOT)/roms/tos162.img $(ROOT)/roms/tos206.img
AHDI       ?= $(ROOT)/roms/ahdi.img

$(BUILD)/clock_test: clock_test.c $(ST_OBJS) $(M68K_OBJS) $(DS_OBJS) $(CHIP_OBJS)
	$(CC) $(CFLAGS) $^ -lm -lpthread -Wl,--wrap=time -Wl,--wrap=clock_gettime -o $@

clock-test: $(BUILD)/clock_test
	@for t in $(TOS_IMAGES); do echo "== $$t"; ./$(BUILD)/clock_test $$t $(AHDI) || exit 1; done

clean:
	rm -rf $(BUILD)

.PHONY: run test clock-test clean
