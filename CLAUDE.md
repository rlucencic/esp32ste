# esp32ste: Atari STE emulator on the Makerfabs MaTouch ESP32-S3 7" and the M5Stack Tab5

An Atari ST, Mega ST, STE or Mega STE (since 2026-12-16 the setup screen's Model
row, the System and Memory rows following it: the ST TOS 1.00, 1.02 or
1.04 and 512 KB or 1 MB, the Mega ST (since 2026-12-24) TOS 1.02 or 1.04
and 1, 2 or 4 MB, the STE TOS 1.62 or 2.06 and 512 KB, 1 or 4 MB,
the Mega STE TOS 2.05 or 2.06 and 1, 2 or 4 MB; the 68000 at 8 MHz, the
Mega STE's 16 MHz on the Tab5; "Models" below) on two boards: the Makerfabs MaTouch ESP32-S3 7" (1024x600, target
esp32s3, the default) and the M5Stack Tab5 (ESP32-P4, 1280x720, target
esp32p4, see "M5Stack Tab5" below). Bluetooth keyboard and mouse, the SD
card as hard disk C:, floppy disk images in drives A: and B:, ACSI hard
disk images on devices 0 and 1, an LVGL setup
screen, and a web page for disk images and live status. ESP-IDF v5.5.6, C.

The board side (tasks, LCD, touch, SD, WiFi, BLE, setup screen, web page,
console) and the 68000 core are the shared library in `../esp32emu`, also
used by `../esp32mac`, `../esp32cpc`, `../esp32zx`, `../esp32cbm`,
`../esp32xl`, `../esp32msx` and `../esp32gs`. See its CLAUDE.md; changes
there need all eight projects built, for both boards.

## Hardware

Makerfabs MaTouch ESP32-S3 Parallel TFT with Touch 7", ESP32-S3-WROOM-1-N16R8:
16 MB flash (QIO 80 MHz), 8 MB octal PSRAM (80 MHz), 1024x600 RGB565 panel
(16 MHz pixel clock, no frame memory of its own), GT911 touch (I2C 0x5D),
microSD (SDMMC 1-bit), MAX98357A I2S amplifier. Pins are in
`../esp32emu/components/emu/include/emu/board.h`.
The board's native USB port is the console (USB-Serial-JTAG), port
`/dev/cu.usbmodem1101` on the user's Mac, until the ST starts: sound is on
(`CONFIG_EMU_SPEAKER`, 2026-11-16) and the MAX98357A takes those pins, so
the console and flashing are on the USB-to-UART port then
(`/dev/cu.wchusbserial*`, 921600 baud), the one the user connects. The Tab5 is `/dev/cu.usbmodem3101`
(its hardware: `../esp32emu/CLAUDE.md`).

## Build, flash, debug

The shell's default Python environment doesn't match the one the build was
configured with, so always build like this:

```sh
bash -c '. $IDF_PATH/export.sh >/dev/null 2>&1; \
  export IDF_PYTHON_ENV_PATH=/Users/robertlucencic/.espressif/tools/python/v5.5.6/venv; \
  export PATH=$IDF_PYTHON_ENV_PATH/bin:$PATH; \
  idf.py build && idf.py -p /dev/cu.usbmodem1101 app-flash'
```

- `app-flash` writes only the app. `idf.py flash` also writes the local
  `roms/` images into partitions `tos162`, `tos206` and `ahdi` when present.
- **The board is shared with the Mac** (`../esp32mac`): its ROM partitions
  overlap `tos162`/`tos206`, so after the Mac has been on the board, go
  back with a full `idf.py flash` here (app-flash alone finds no TOS). NVS
  (WiFi, BLE pairings) is shared, so those survive the switch.
- After editing `sdkconfig.defaults`, also edit `sdkconfig` (it exists and
  wins), then `idf.py reconfigure`.
- `../esp32emu/tools/emu_console.py PORT log N | screenshot F.png | lcd F.png | send "cmd" ... | info | reset`.
  Run it with that venv's Python (`.../venv/bin/python -I`); system Python
  has no pyserial. Opening the native USB port keeps DTR high so the board
  doesn't reset; opening the USB-to-UART port always resets it (the
  MaTouch with sound on), so there one session must do everything (wait
  for the start, send, read), and the setup screen can't be driven (its
  console is on native USB): the user taps Start, or a test build has
  `CONFIG_EMU_AUTOSTART`. The web API reads the board without a reset.
- **ESP-IDF 6.1.1** (details, measurements and the decision to stay on
  5.5 for now in `../esp32emu/CLAUDE.md`, "ESP-IDF 6.1"; the boards run
  5.5.6 builds): its own build folders, sdkconfig and lock files beside
  the 5.5 ones:
  ```sh
  bash -c '. ~/.espressif/tools/activate_idf_v6.1.1.sh >/dev/null 2>&1; \
    unset IDF_COMPONENT_LOCAL_STORAGE_URL; \
    idf.py -B build-idf6 -DSDKCONFIG=$PWD/build-idf6/sdkconfig build && \
    idf.py -B build-idf6 -DSDKCONFIG=$PWD/build-idf6/sdkconfig -p PORT flash -a'
  ```
  The Tab5: `-B build-tab5-idf6 -DIDF_TARGET=esp32p4
  -DSDKCONFIG=$PWD/build-tab5-idf6/sdkconfig`. Checked 2026-11-16: both
  boards boot and run TOS (Tab5: WiFi, Bluetooth, sound, the ACSI image,
  web page; 100%, core 1 40-42%); MaTouch 73-75% on the TOS 2.06 4 MB high
  res desktop against 76-77% on 5.5.4, with `CONFIG_FREERTOS_IN_IRAM` and
  `CONFIG_RINGBUF_IN_IRAM` (`sdkconfig.defaults`; 69-70% without).
- `CONFIG_ST_*` options for WiFi, web, setup screen, BLE and speaker became
  `CONFIG_EMU_*` (menu "Emulator board"); `main/sdkconfig.rename` carries
  old values over.
- Status from the board over WiFi: `curl http://atari-ste.local/api/status`.
- Flashing restarts the board and ends the user's ST session (disks and
  settings come back). The user is often using the board: say so first.

Console commands (`../esp32emu/components/emu/include/emu/console.h`): `s` /
`L` dump the ST screen / the whole LCD (base64, read by the tool), `r` cold
reset, `F <drive> [name|+]` insert / eject / make a blank disk, `t x y [ms]`
simulated touch (use it to drive the setup screen remotely; one tap per
`send` call), `i` machine state, `x <ms>` hold off core 0's interrupts (tests
the LCD's recovery: "LCD output was out of step" in the log); the ST's own
(in `main/main.c`): `k <hex>`
tap a key, `m dx dy btn` mouse, `j <hex>` the joystick in port 1 (held until the next
`j`: 1 up, 2 down, 4 left, 8 right, 80 fire), `R <model> <tos> <ram KB>`
restart as that model (0 ST, 1 STE, 2 Mega STE, 3 Mega ST) with that TOS (0 1.62, 1
2.06, 2 1.00, 3 1.02, 4 1.04, 5 2.05) and RAM, one the model has (`R <tos
0|1> <ram KB>`: an STE, as before the models; the `C` command went with the
CPU row),
`T <text>` type (`\n` Return; `st_type()`: the keys TOS's own tables, found
in the ROM by their Esc and digits, give each character, with Left Shift
where the shifted table has it; a key every 4 frames, after what's still
being typed; TOS 2.06 takes the first key after its memory test, 1.62
doesn't; the host script's `type`). Touches
are in the board's picture pixels: Start is `t 850 532` on the MaTouch,
`t 1065 637` on the Tab5; its rows (2026-12-16) at y 227 (Model: ST 366,
STE 603, Mega STE 840), 298 (System), 369 (Memory), 440 (Floppy), a row
of three at x 366|603|840, of two at 426|781; a failed start (a TOS not
flashed) sets the rows back to what they were, the Model row first.
Sending several commands needs ~0.1 s between them through the
tool; a GEM double-click needs them faster (write to the port directly).

## M5Stack Tab5

The same code also builds for the M5Stack Tab5 (ESP32-P4, target esp32p4),
beside the MaTouch build, on `/dev/cu.usbmodem3101`:

```sh
bash -c '. $IDF_PATH/export.sh >/dev/null 2>&1; \
  export IDF_PYTHON_ENV_PATH=/Users/robertlucencic/.espressif/tools/python/v5.5.6/venv; \
  export PATH=$IDF_PYTHON_ENV_PATH/bin:$PATH; \
  idf.py -B build-tab5 -DIDF_TARGET=esp32p4 -DSDKCONFIG=$PWD/build-tab5/sdkconfig build && \
  idf.py -B build-tab5 -DIDF_TARGET=esp32p4 -DSDKCONFIG=$PWD/build-tab5/sdkconfig -p /dev/cu.usbmodem3101 flash'
```

- Its settings: this project's `sdkconfig.defaults`, then
  `../esp32emu/boards/m5stack_tab5/sdkconfig.defaults` (`CMakeLists.txt`),
  into `build-tab5/sdkconfig` (delete it and `reconfigure` after changing
  either). Board details and lessons: `../esp32emu/CLAUDE.md`, "The two
  boards".
- The Tab5 is shared by the projects like the MaTouch: after another
  project, a full `flash` (partition table and ROMs). The MaTouch build
  afterwards recompiles everything once (shared `managed_components/`).
- Measured on the Tab5 (2026-10-17): TOS 2.06 with 4 MB at the low resolution desktop: 100% (paced by the speaker), core 1 36% busy; the picture 1152x720. Sound on by default
  (ES8388); the console stays on USB.
- Not checked by eye yet: the picture on the panel itself (orientation),
  touch, sound, the Tab5 Keyboard's keys, Bluetooth pairing.

## Layout

| Path | What |
|---|---|
| `main/main.c` | The STE as an `emu_machine_t`: memory, TOS, settings, key map, floppies, status, console commands |
| `main/settings.c`, `tos_rom.c` | NVS settings, TOS partitions |
| `components/atari_st/` | The STE itself, platform independent (`include/st.h`) |
| `components/atari_st/host/` | Host build of the STE core for testing on the Mac; `blit_test.c` the blitter's fast loops, `msa_test.c` .MSA images written back (the packer on every kind of track, then insert, writes, flush, eject, a newer copy, a read-only MSA through the public calls), `stx_test.c` Pasti tracks formatted (see Testing; `make test` runs the three), `clock_test.c` the wall clock through any TOS image |
| `tools/scrollboot.py` | Boot disks that scroll the screen (68000, blitter, STE hardware) and their pictures' check |
| `tools/fdcprobe.py` | A floppy whose AUTO program times the WD1772 directly (spin-up, index, steps, sectors, read address/track, not found, writes) and its results beside a reference's (see Testing, "Floppy timing") |
| `tools/msa.py` | `.MSA` images written apart from `floppy.c`: `pack`, `unpack`, `check` (each track's coding, against a raw image), for what the board writes back |
| `tools/fmtprobe.py` | A floppy whose AUTO program formats track 10 of the disk in B: through XBIOS Flopfmt, writes sector 3, reads the nine back and saves what it got (`read`: the read alone, for a later boot); `check` the results (see Testing, "Pasti tracks formatted") |
| `tools/stx.py` | Pasti images: `dump` one's tracks and sectors (positions, flags, read times, fuzzy, timing, track image), `scan` many (TOSEC's zips of zips) for the format's checks and the features used (see Testing, "Pasti images") |
| `tools/cpuprobe.py` | A floppy whose AUTO program times instructions, I/O accesses and interrupts on the 200 Hz clock, and its results in cycles beside a reference's (see Testing, "The 68000's timing") |
| `tools/blitprobe.py` | A floppy whose AUTO program times blits in HOG and the shared mode on the 200 Hz clock, and the cycles a line beside a reference's (see Testing, "The blitter's timing") |
| `tools/clockprobe.py` | A floppy whose AUTO program checks the clock through GEMDOS, XBIOS and both disks' file dates, and its results' check (see Clock) |
| `tools/vcprobe.py` | A floppy whose AUTO program records the video counter's low byte every 12 cycles after a demo-style sync (50 and 60 Hz, fine scroll, line offset, after HBL), and its records beside a reference's (see Testing, "The video counter") |
| `tools/mwprobe.py` | A floppy whose AUTO program reads the Microwire's mask and data registers during a transfer, and its reads beside a reference's (see Testing, "The Microwire") |
| `tools/ovprobe.py` | A floppy whose AUTO program switches 60 Hz or high resolution for 8-16 cycles at a sweep of positions in a line and records each line's fetch (left and right borders, see Testing, "The borders") |
| `tools/vbprobe.py` | The same for the top and bottom borders: 60 Hz at a line and cycle, the counter at each line around them (`step`: lines begun at 60 Hz; `start34`: the top border's first line's counter; `v60`: 60 Hz frames' borders; `mid50`: 60 Hz at a 50 Hz frame's lines 62 and 233; `len`, `len2`: whether a pulse changes a line's length; `fine4`: the decision at 4-cycle steps) |
| `tools/tbprobe.py` | A floppy whose Timer B handler (event count) records the counter into the next line: when the interrupt comes. Kinds for TODO 13: `poll` (a poll on event-count steps from 12 starts), `delay`, `step`, `late`, `irq` (The Overscan Demos' delay-mode chain, its first and 118th steps, its interrupt from STOP), `acia`, `acia2` (that chain over a keyboard ACIA poll, 60 frames: the handler's entry and exit) |
| `tools/mfpprobe.py` | A floppy that reads a running MFP timer's count at a sweep of cycles after its start, and times its interrupt against an `addq` count |
| `tools/acprobe.py` | A floppy that takes a Timer A interrupt while polling the keyboard's ACIA (E clock), 20 frames: where the handler begins, by the video counter (`show` matches a reference at the best rotation: the phase it starts at follows TOS's boot time) |
| `tools/lenprobe.py` | A floppy that switches the frequency at a line and cycle and keeps it, then runs 128-cycle passes at $7F002: each line's length and the frame's last line, from the host's `ST_PCLOG=7f002` or Hatari's breakpoint log (`len50`, `len60`, `fine50`, `fine60`, `frame50`, `frame60`; `pulse50`, `hpulse50`: short switches; `hblwin50`, `hblwin50m`, `hblwin50t`, `hblwin50s`: when a STOP wakes on a masked HBL) |
| `tools/vblprobe.py` | A floppy that waits in STOP with VBL and HBL handlers at $7F000 and $7F100: where they begin, from breakpoints |
| `tools/ioprobe.py` | A floppy that reads I/O addresses with its own bus error handler (`KIND=sweep`: 1372 of them): which answer, which raise a bus error, beside a reference's |
| `tools/palprobe.py` | A floppy that writes a colour at a sweep of cycles, a position a line, with `move.w`, `move.l`, `movem.l`, `clr.w`, `move.l` or `move.w` to -(An): where a palette write shows (see Testing, "Colours within a line") |
| `tools/spcref.py` | A Spectrum 512 `.SPC` picture as its format says it shows (the colours' places in a line), and a host's or board's picture checked against it pixel by pixel |
| `../esp32emu/components/emu/` | Board runtime: tasks, LCD, touch, SD, WiFi, BLE, setup screen, web page, console |
| `../esp32emu/components/musashi/` | 68000 core (Musashi, evansm7 fork); see its README |
| `../esp32emu/tools/emu_console.py` | Console client |
| `roms/` | `tos100.img`, `tos102.img`, `tos104.img`, `tos162.img`, `tos205.img`, `tos206.img`, optional `ahdi.img` (local copyrighted images: TOSEC's US ones, `roms/README.md`) |
| `partitions.csv` | nvs, phy, factory 8 MB, tos162, tos206, tos100, tos102, tos104, tos205 (256 KB each, type 0x40; the last four since 2026-12-16, from the storage partition, which nothing uses), storage, ahdi (512 KiB, type 0x41) |

## Architecture

- The runtime in `../esp32emu` (`emu_run()`) owns the tasks: emulation on
  core 1 (`st_run_frame()` per frame, paced by `esp_timer` or the speaker),
  presenter (ST screen scaled to 960x600 at x=32 on the MaTouch, 1152x720
  at x=64 on the Tab5, nearest pixel, the lines whose `st_line_key()`
  changed, looked at after every frame: esp32emu's line keys), console,
  stats, supervisor, WiFi,
  NimBLE and HTTP on core 0. See its CLAUDE.md.
- `main/main.c` plugs the ST in: `reserve_memory()` (settings, ST RAM + ROM
  copy + opcode tables, first thing), `storage()` (C: on the SD card),
  `start()` (TOS from its partition, `st_init()` with the model), the setup
  screen choices (Model; System and Memory following it through
  `choice_names()`, the lists in `settings.c`; Floppy, live; Video),
  `run_frame()` (the floppy's timing),
  the floppy drives (`disks_config_t`), key map (HID usages ->
  ST scancodes, both Controls/Alternates on one ST key), the mouse and
  esp32emu's touchpad (`.touchpad = hid_mouse`: a count a pixel, as GEM
  moves the pointer in every resolution), status rows and console
  commands; `every_second()` saves the desktop resolution.
- **Setup screen** (shared, LVGL 9.4): status (model, TOS, RAM, Floppy,
  Video, Sound on the Tab5: mute and volume, WiFi, time),
  networks, password, Bluetooth, pairing, floppy, disk images. While the ST
  runs it's opened by the corner long-press, the emulator pauses, and
  changing the model, TOS or RAM restarts it ("Restart"), the floppy's
  timing applies at once, "Reset" cold-resets it ("Start" before the first start,
  "Back" while paused). `CONFIG_EMU_AUTOSTART` is off by default.

### Models (2026-12-16)

The user's request: a Model row (ST, STE, Mega STE) above the System row,
the System row each model's TOS, no CPU row (the ST and the STE 8 MHz, the
Mega STE 16 MHz); the same day the Memory row the sizes each came with
(the 520 and 1040 ST, the 520, 1040 and 4160 STE, the Mega STE 1, 2 and
4). `st_config_t.model` (st.h says what differs, as Hatari's machine types
have it):

- **ST** (`io.c`, `video.c`): no blitter, DMA sound and Microwire
  ($FF8900-$FF893F) or joypad ports ($FF9200-$FF923F): bus errors;
  $FF820B, $FF820D, $FF820F and $FF8262-$FF827F read $FF and take no
  writes, the video counter takes none, $FF8260 and $FF8261 read the mode
  with the other bits 1; the palette 0x777 (its unused bits read 0,
  Hatari's at random: its byte read takes the word at the odd address and
  writes random bits back into the palette), shown with 7 the full level
  (bit 2 into the STE's low bit). Its bus answers less (2026-12-24,
  Hatari's plain ST, which the Mega ST shares; `ioprobe.py`'s sweep 1344
  of 1372, the rest values that move and those palette reads): any access
  to $FF8002-$FF800F and $FF9000-$FF9001 is a bus error, and a byte access
  (read or write) to $FF8000, the video block's even bytes but the sync
  register's and $FF8608-$FF860E's even bytes; a word or long there
  doesn't fault, since Hatari faults only when every byte of an access
  does (Life's a Bitch writes the video base as a long at $FF8200: faulted
  whole, it crashed at its boot). **Its own GLUE** (2026-12-24, `video.c`,
  Hatari's STF in its default wakeup state, WS3; before, the STE's
  timing): no preload, so it decides later. In our cycles (a write's
  access cycle; Hatari's `--trace video_sync,video_res,video_border_h`
  gives its own write cycle, 8 later for these probes' `move.b Dn,(An)`):
  high resolution at the line before's -16 (the STE's -20) empties the
  line; at -4 opens the left border from 4 (186 bytes), the counter
  reading 2 bytes fewer after that line's fetch (Hatari's `NbBytes -= 2`
  for an open left border, both machines); held at 20 or 48 blanks the
  line; 60 Hz at 44 (the STE's 28) starts it at 52, a switch to 60 Hz at
  48 (the STE's 32) blanks it; a line is 508 cycles when it's 60 Hz at 44
  (the STE's 44 and 48: Hatari's Line_Set_Pal 55 against 56); the right
  side, high resolution's end and the vertical decisions as the STE's;
  the VBL 4 cycles sooner (60 into line 0: Hatari's STF 64 against 68, its
  handler from 116, Hatari's from 120 reported 4 later). Checked against
  Hatari's `--machine st` (TOS 1.04) with the probes: `ovprobe.py` every
  row (its full sweep's first line too, which the STE misses), `vbprobe.py`
  as the STE's (the same 10 open-item rows), `lenprobe.py`'s len, fine,
  frame and pulse kinds all, `tbprobe.py`'s default, poll, delay, step,
  late and irq kinds all, its acia2 kind all 60 frames with the E clock
  at phase 4 at power-on (`ST_EPHASE=4`: TOS 1.04's boot here takes a
  number of cycles that differs from Hatari's modulo 10; with 8, 0 of 60,
  the same rows rotated). 15 demos of 1989-1991 on the ST (TOS 1.04 with
  os_conf's PAL bit, 1 MB, a picture every 1000 frames to 6000, against
  Hatari's ST and the build before): 13 as before, The Overscan Demos'
  last picture now Hatari's (17% of pixels apart, 87% before), Dark Side
  of the Spoon's loader screen without its top border, its loader the
  ULM one that fails on our STE too (Testing, "The video counter"): its
  pass at $268c takes 48 cycles less than Hatari's, so its routine at
  line 33 writes 50 Hz back at our 492, at the vertical decision (492
  since the same day; Hatari's write comes at 504-524). Hatari's ST
  crashes in the Cuddly Demos (four bombs) and shows nothing in Mindbomb;
  ours runs both. Not modelled: the other wakeup states (WS1, WS2, WS4,
  Hatari's choice too), Hatari's 224-cycle lines (`lenprobe.py hpulse50`,
  its ST positions), the counter's restart at line 310's cycle 56 (the
  STE's 60).
- **Mega STE**: the SCU ($FF8E01-$FF8E0F, odd bytes: general purpose
  register 1 reads 1 after a reset, or TOS 2 crashes, Hatari's), $FF8E21
  (bit 1 16 MHz, bit 0 the cache, cleared at 8 MHz), $FF8E20/22/23
  answering. TOS 2.05 and 2.06 find it by $FF8E09 (`_MCH` $00010010 in the
  host's RAM dumps, the STE's $00010000) and never write $FF8E21: it starts
  at 16 MHz with the cache (the user's call; Hatari starts it at 8 MHz).
  The RP5C15 clock (below, since 2026-12-24), the SCC and the VME bus
  with Riebl's LAN card (below), the 16 MHz bus and cache (below). Not
  there: an FPU.
- **The Mega STE at 16 MHz: its bus and cache** (`mem.c`, 2026-12-24,
  Hatari's `m68000.c` megaste_16 functions; before, 16 MHz ran every
  access at the CPU's speed, as if the cache held everything and writes
  took no bus time): an access that goes on the 8 MHz bus takes its 4
  cycles, 8 of the CPU's where Musashi's table counts 4; the 16 KB cache
  ($FF8E21 bit 0) answers reads of RAM below 4 MB and of the ROM
  ($E00000-$EFFFFF) at the CPU's speed: direct mapped by word (8192
  lines, address bits 13-1, the tag 23-14), a miss fills its line, writes
  through (a word's replaces its line); flushed when turned off, at a
  reset, at the DMA's sectors (`fdc_dma_to/from_ram()`) and the blitter's
  turns, at a bus error. Tags alone (what it holds is RAM's), in PSRAM,
  with a generation each (a flush a count: GEM blits for every line of
  text). A bus access waits for the CPU's slot (the bus's 4-cycle grid)
  when it's the first since Musashi's cycle count moved (an instruction's
  first: its place known as it starts); a jump's refill two fetches (one
  in Musashi). The MFP's and the DMA chip's waits 4 of the CPU's cycles at
  16 MHz (Hatari's; 4 bus cycles before). The 16 MHz Mega STE has its
  fast paths off (`st_count_accesses()`): its RAM and ROM accesses come to
  the slow paths, timed in their RAM and ROM branches, which the other
  models reach only in a shared blit, so their paths are as they were (a
  test of `st.megaste16` at the slow paths' head cost the STE's TOS
  desktop 2-3%: moved). Low memory ($8-$7FF) is timed as the rest of RAM
  (since the same day's second change, in its slow paths' low-memory
  branches: the STE's time the same), the cartridge port untimed. **E at
  16 MHz** (the same change): the 68000 makes E from its own clock (CLK /
  10, 1.6 MHz here), so the ACIAs' wait and HBL's and VBL's acknowledge
  wait 6 or 10 of its own cycles and then its own E's edge
  (`st_e_wait_own()`, Hatari's E clock wait in the CPU's cycles), where
  they had waited the bus's E in bus cycles. The word paths take the timing inline (out of
  line already), the byte paths call it (inlined into the access
  functions in internal RAM: the MaTouch's 6 of them ~100 bytes more, the
  word ones the same). Checked with `tools/cpuprobe.py` (`MSTE=` writes
  $FF8E21 first; `show` gives the ticks too) on TOS 2.06 against Hatari
  2.6.1-devel built from source (`--machine megaste --memsize 2048
  --fastfdc false`, the probe's breakpoint saving the results): at 8 MHz
  every row the same as Hatari's, as before; at 16 MHz without the cache
  (MSTE=2) all within 3% but lea and move with an index (100 against 132
  and 116: the slot waits inside an instruction aren't seen) and trap +
  rte (93 against 100; 86 before low memory's timing), the ACIA 157 as
  Hatari's (162 with the bus's E); with the cache (MSTE=3) writes the bus's (98 as Hatari's, 74 before
  the slot) and reads the CPU's, but the instructions with an odd 2-cycle
  step (exg, dbra, bra, lsl.l #1, an index: 49-66 against 37-49), since
  Musashi rounds every instruction to 4 cycles (M68K_BUS_SLOTS: Hatari's
  cached ones take their own time; an esp32emu change), the YM's movep.l
  (66 against 58); the ACIA 83 against 81 (157 with the bus's E). The old model gave 50 ticks for every one of
  these rows, cache or not. The cost: the 16 MHz Mega STE's accesses go
  the slow way, a lean host build (no per-instruction hook, setjmp
  without the signal mask) 1.25 -> 2.0 s for 6000 frames of TOS 2.06's
  desktop (all cache hits from the ROM: the worst case), the probe +31%
  (cache) and +44% (none); the STE's and every other model's time the
  same. **On the Tab5** (2026-12-24, TOS 2.06, 4 MB, its low resolution
  desktop): 78-80% of real time, core 1 flat out (100% before the bus
  timing, GEMBench's core 1 up to 93%); a profile gave slow_read16() 32%
  and slow_write16() 11%, each access missing both fast paths and walking
  the slow paths' ranges. So the 16 MHz Mega STE has timed spans of its
  own (`st.timed_span`, `timed_rom_span` and their 32-bit forms, set by
  `st_count_accesses()` when it runs and isn't counting), checked in the
  callbacks after the fast paths (the ROM first), so the other models pay
  nothing on a hit and two compares on a miss; on the Tab5 the timed
  paths inlined there and the tags in internal RAM, `s_mste_cache` (the
  tags while $FF8E21 has the cache on, `st_megaste_cache_update()`) and
  the generation's bits precomputed; only built where 16 MHz runs (the
  Tab5 and the host: `MSTE_TIMED`, the MaTouch's internal RAM 291 bytes
  less without). The lean host build 2.11 -> 1.66 s; the Tab5 90% with the
  spans, 94-96% inlined, then 98-102% (core 1 still at its limit: no time
  to spare on the desktop, the worst case); the Mega STE's pictures and end
  states and `cpuprobe.py` at MSTE=2 and 3 byte for byte as before. Every other model's pictures and end states at frame 1500 as
  before, the Mega STE's pictures the same (its end state a few ticks
  later: the waits); the SCC, SCU (its software interrupt case opened
  HBL with it: TOS's HBL handler raised the mask, which the faster cached
  routine met; HBL off now), LAN, clock, unit and smoke tests pass.
  **Against real Mega STEs** (the same day): GEMBench 6.31 ships sets
  measured on one (SETS\MSTEB8.GB6, MSTEB16, MSTEB16C: TOS 2.06, medium,
  the blitter; 8 MHz, 16 MHz, 16 MHz with the cache). Run here as the STE's
  (Testing, "GEMBench": `ST_MODEL=megaste`, 1 MB, an AUTO program writing
  $FF8E21 for 8 MHz and 16 MHz alone), each test's seconds against the
  set's:

  | | 8 MHz | 16 MHz | 16 MHz, cache |
  |---|---|---|---|
  | GEM Dialog Box | 13.205 / 13.150 | 12.635 / 12.795 | 11.220 / 11.115 |
  | VDI Text | 14.710 / 14.625 | 13.760 / 14.055 | 12.985 / 12.850 |
  | VDI Text Effects | 21.845 / 21.555 | 20.265 / 20.395 | 18.360 / 18.080 |
  | VDI Small Text | 22.795 / 22.615 | 21.250 / 21.625 | 20.870 / 20.615 |
  | VDI Graphics | 28.640 / 27.880 | 26.225 / 25.590 | 16.840 / 16.605 |
  | GEM Window | 10.000 / 10.000 | 9.180 / 9.180 | 8.020 / 8.160 |
  | Integer Division | 31.470 / 31.470 | 16.580 / 16.590 | 15.710 / 15.565 |
  | RAM Access | 36.330 / 36.330 | 36.300 / 36.325 | 26.115 / 25.870 |
  | ROM Access | 74.595 / 74.590 | 74.535 / 74.575 | 37.640 / 37.495 |
  | Blitting | 3.590 / 3.610 | 3.405 / 3.525 | 3.250 / 3.340 |
  | VDI Scroll | 9.640 / 9.580 | 9.065 / 9.280 | 8.950 / 8.995 |
  | Justified Text | 11.680 / 11.625 | 10.920 / 11.170 | 10.540 / 10.345 |
  | VDI Enquire | 20.615 / 20.720 | 20.170 / 20.460 | 12.860 / 12.820 |

  Every test within 3.5%, most within 1-2% (`docs/images/gembench-megaste-16mhz.png`:
  147% of the STE). The real machine's uncached ROM test at 16 MHz takes
  its 8 MHz time (74.575 against 74.590): its ROM is on the 8 MHz bus as
  RAM is. Hatari reads the ROM at the CPU's speed at 16 MHz, cached or not
  (its ROM bank FAST16, "tested on real STF, no bus wait from ROM"):
  tried here, the cached display tests ran 30-50% faster than the real
  ones (VDI Small Text 13.800 against 20.615), so the ROM stays on the
  bus. The ROM's fast path on for it (ROM accesses untimed, no lines
  filled: the desktop's cost 1.24 -> 1.33 s instead of 2.0) gave Hatari's
  way's results within 1.4%: as far off the real ones. Musashi's
  rounding (above) leaves the cached CPU tests 0-1% slow: not worth an
  esp32emu change and a test an instruction for every ST.
- **The Mega STE's VME bus and LAN card** (`vme.c`, 2026-12-24; the TT's
  `tt_vme.c` made the machines', the card in VME A24 addresses): the
  Mega STE sees A24 at $A00000-$DEFFFF of its 24-bit space as it is (A16
  at $DF0000-$DFFFFF; Hatari's notes), so of the card's two jumper
  settings only $C0FFF0/$C10000 is in reach, where FreeMiNT's
  RIEBLSTE.XIF looks (its `lancemem.h`: `MEGA_STE`, RCP_RDP $C0FFF0,
  RCP_MEMBOT $C10000, vector $50; read as a hardware reference only).
  Fitted when `st_config_t`'s `vme_lan` says so: its 64 KB of RAM and the
  LANCE (with its frame buffer) are allocated with it (`card_ready()`),
  so the boards, which have no network for it and little internal RAM,
  leave it out (the MaTouch's internal RAM 14 bytes more than before);
  sdlste fits it, on usernet as sdltt's TT (its CLAUDE.md); the host's
  `ST_NET` (its cable; the ST build has usernet now) or `ST_VMELAN`. Its
  IRQ 5 through the SCU's VME mask bit 5, the SCC's bit too, acknowledged
  after the SCC (`vme_ack()`: the card's last RAM byte). The rest of the
  window gives bus errors as before. `st_lan_tx()`, `st_lan_receive()`,
  `st_lan_status()` (st.h, every build; they were `st_tt_lan_*`; the
  status's `fitted`). Checked: FreeMiNT 1.18.0's MINT000.PRG, INET4.XDD
  and RIEBLSTE.XIF on a 720 KB floppy (TOS 2.06, 4 MB) print "AM7990:
  driver v1.2 (rle0) for RIEBL VME (MSTE) (00:00:36:04:54:54)", and
  without the card "not installed, board not found" (in the host and in
  sdlste: MiNT shows nothing after it either way, no init or GEM line in
  its MINT.CNF); the scratch `lan_test.c` (the CPU idling at IPL 3, a
  handler at vector $50): INIT's IDON through the SCU's mask, STRT, an ARP
  request for 192.0.2.2 sent into usernet (TINT), its reply in the
  receive ring (RINT, 64 bytes with the CRC), three interrupts; the TT the
  same at $FE00FFF0 (TOS 3.06) after the move. Every model's pictures and
  end states at frame 1500 as before (the Mega STE with the card too), the
  TT's and the Falcon's; the SCC, SCU, clock, unit and smoke tests pass.
  **A ping** (the same day): atari.joska.no's bootable FreeMiNT 1.19
  snapshot for the ST and STE (`snapshots/freemint/bootable/
  freemint-latest-st_ste.zip`, built 2026-12-24: MINT000.PRG, inet4.xdd,
  `megaste/rieblste.xix`, renamed `.xif` to load, and MiNT-Net's
  ifconfig, route and ping in its sys-root; VanillaMiNT is 68030 and up)
  copied with mtools onto a 128 MB AHDI 6.061 disk (`ST_NEWHD`; the
  partition at `@@8192`), its mint.cnf's GEM line out and `exec
  u:/bin/bash /root/net.sh` in, the script's output into a file read back
  with mtools: the Mega STE (TOS 2.06, 4 MB, 16 MHz with the cache) from
  ACSI 0 with `ST_NET=1`, `ifconfig rle0 addr 192.0.2.15 netmask
  255.255.255.0 up` (flags UP, BROADCAST, RUNNING, hwaddr
  00:00:36:04:54:54), `route add default rle0 gw 192.0.2.2`, `ping -c 3
  192.0.2.2`: 3 sent, 3 received, 20-25 ms.
- **The Mega STE's SCU masks** (`io.c`, `st_update_irq()`, 2026-12-24,
  Hatari's SCU and the TT030 Hardware Reference Manual): the system mask
  ($FF8E01) passes the software interrupt (bit 1: $FF8E05 bit 0, level 1,
  autovectored, held until written 0), HBL (2) and VBL (4); the VME mask
  ($FF8E0D) the SCC (5) and the MFP (6), which are wired through the VME
  bus's lines. Both 0 after a reset; TOS 2.05 and 2.06 write $14 and $60
  before they rely on an interrupt. The states read the requests before
  the masks ($FF8E03: 1 software, 2 HBL, 4 VBL; $FF8E0F: 5 the SCC, 6 the
  MFP). Reading or writing the system mask clears its pending requests
  (Hatari's); the MFP's and the SCC's are lines, held while their chips
  hold them (Hatari clears its latch for those too). Other models' masks
  all open (`st_status_t`'s `scu_*_mask` $FF): their paths as before. The
  status page's Interrupts row shows what passes both masks ("Mask 3, the
  SCU's $14 and $60 (VBL, SCC, MFP on)"). Checked with the scratch
  `scu_test.c` (TOS 2.06 and 2.05: the CPU taken over at frame 900): the
  system mask 0 for 40 ticks of `_hz_200`, no VBL (`_frclock` still, VBL
  pending in $FF8E03); the VME mask 0 for 8 VBLs, `_hz_200` still (the
  MFP's request in $FF8E0F); both open, 26 ticks in 8 VBLs (60 Hz); the
  software interrupt taken once with bit 1, not without. The Mega STE's
  pictures, PC, `_hz_200` and `_vbclock` at frame 1500 as before (with and
  without a hard disk), the SCC and clock tests pass, the TT's and the
  Falcon's pictures and end states the same.
- **The SCC** (`scc.c`, 2026-12-24, the Mega STE's; the TT's and the
  Falcon's moved there from `tt.c`, which keeps the TT's DMA controller
  for channel A): esp32emu's Z8530 at $FF8C80-$FF8C87 (odd bytes, A's
  control and data, then B's; the even bytes $FF), PCLK 8 MHz, the RTxC
  pins 3.672 MHz (both channels' in the Mega STE and the Falcon, Hatari's
  notes; the TT's B has the TT-MFP's Timer C there, not followed), the
  CPU's level 5, vectored (`scc_ack()`); A Serial 2 / LAN, B Modem 2.
  `st_scc_tx()` and `st_scc_receive()` (st.h, every build: they were
  `st_tt_scc_*`). TOS 2.0x probed $FF8C83 and took the bus error before
  (one bus error fewer at boot now). Checked with a host harness that
  takes the CPU over at frame 900 and calls the BIOS (the scratch
  `scc_test.c`): TOS 2.06 and 2.05 on the Mega STE sent "Hi" on device 7
  (Modem 2, SCC B) and "A" on device 8 (Serial 2, SCC A) and read "ok"
  typed into SCC B through its interrupts; the TT the same (device 9 its
  Serial 2) before and after the move; sdlste's TCP lines (its CLAUDE.md)
  echoed through an AUTO program on both. The pictures at frame 1500 of
  every model, with and without a hard disk image, byte for byte as
  before; sdlemu's smoke tests pass. The z8530 component is in internal
  RAM on the boards (its linker fragment, for esp32sun's console): 3.4 KB
  on the MaTouch, 3.9 KB on the Tab5. The Falcon's TOS 4.04 sends nothing
  through Bconout(7): TOS 4's own bug (the Falcon's "Its serial ports
  through TOS's BIOS").
- **Mega ST** (2026-12-24): the ST's chips (`ST_ST_CHIPS()`: the ST's
  video, palette, no DMA sound or joypad ports) with the blitter (TOS
  1.02's and 1.04's Options menu: Blitter, ticked) and the RP5C15; TOS
  1.02 (its own) or 1.04, 1, 2 or 4 MB (the Mega 1, 2 and 4); last in
  `st_model_t` before the 68030 machines (`ST_030()` counts from the TT).
- **Modem 1 on every model** (2026-12-24, `mfp.c`): the MFP's USART, the
  TT builds' alone before (their "The MFPs' USARTs" says how it works),
  is every model's: the ST's serial port, BIOS device 1 (AUX) and 6.
  `st_mfp_tx()`, `st_mfp_receive()` and `st_modem1_carrier()` (st.h,
  io.c; they were `st_tt_*`): sdlste puts it on TCP port 2330 as sdltt
  does, the boards on nothing (its bytes go out at the line's rate to no
  one; DCD and CTS off). `mfp_sync()` steps it only with something to do
  (a byte waiting or going out, one received): stepped at every sync it
  cost the STE's desktop ~1% of the host's time, now none (the lean
  build, six runs each); the MaTouch's internal RAM 68 bytes more (its
  state and receive queue). Checked with a host harness that takes the
  CPU over at frame 900 and calls the BIOS (the scratch `mfp_test.c`):
  "Hi" sent on device 1 and "ok" typed in read back through its
  interrupts on the ST (TOS 1.00, 1.02, 1.04), Mega ST (1.04), STE (1.62,
  2.06), Mega STE (2.05, 2.06) and the TT (devices 1 and 6, as before);
  "H" and "i" 8636 and 8132 bus cycles apart (9600 baud 8N1: 8356, a
  line's sync either way); sdlste headless, an AUTO program echoing
  device 1 on an STE with TOS 1.62 sent back what a client wrote on 2330.
  Every model's pictures and end states at frame 1500 as before (the
  Mega STE's as after its 16 MHz waits).
- **The Megas' clock** (`mega_rtc.c`, 2026-12-24): a Ricoh RP5C15 at
  $FFFC21-$FFFC3F (odd bytes, register n at $FFFC21 + 2n, 4 bits).
  TOS 1.02, 1.04 and 2.0x find it by writing $A and 5 into bank 1's alarm
  minutes ($FFFC25/$FFFC27) and reading them back (a bus error handler
  around it), read the 13 digits twice until they agree (years from
  1980), and set it by the 24-hour bit and the leap year counter in bank
  1, then the digits from the seconds up, the clock running. It's a view
  of the IKBD's clock, as the TT's MC146818 is the TT's: reads give
  `ikbd_clock_now()`, each digit written sets it at once
  (`ikbd_clock_set()`, which refreshes GEMDOS), made from the digits
  written so far, held until a read, a mode write or a frame without
  writes (so a field half written can't carry: Feb 31st while the month
  comes next). Setting it a frame later lost a Tsettime: GEMDOS stores its
  time, calls Settime, and the clock's later refresh put the old time
  back; `clock_test` caught it (TOS 1.04 and 2.05, C's GEMDOS time). Its
  reads as Hatari's: bank 0's digits with 0 above them, the mode
  register and bank 1 with 1s. Not there: the alarm, CLKOUT, the adjust, a
  stopped timer. Checked: `clock_test` (`CLOCK_MODEL=megast` TOS 1.04,
  `megaste` 2.05 and 2.06: every value right, as the STE's 1.62 and 2.06
  and the ST's 1.04), a trace of TOS 1.04's accesses (the test, then
  1980-01-01, a Tuesday: weekday 2), the ST's, STE's and Mega STE's
  pictures at frame 1500 byte for byte as before (TOS 1.00, 1.04, 1.62,
  2.05, 2.06). On the ST and the STE the area takes writes without a bus
  error and reads $FF, as Hatari's: Mega ST TOS 1.02 on an ST writes there
  to look for the clock and bombed on the bus error (2026-12-16).
- **TOS** (TOSEC's US images: the user's Drive, Development/Emulators/
  ATARI_ST_STE_TT, "Atari ST - Operating Systems - [IMG]"): 1.00, 1.02, 1.04
  192 KB at $FC0000 (1.00's header starts $601E: `tos_rom_map()` takes any
  BRA.S; `tos_rom_t.size` 192 KB there), 1.62, 2.05, 2.06 256 KB at
  $E00000. `tos_patch.c`: all resolutions in Set Preferences in each (the
  AES routine, 1.00's in longer encodings with its own bytes; the
  desktop's MOVE.W #DISABLED in 1.00-1.04; 2.05's branches as 2.06's),
  2.05's 90 s hard disk wait (`move.l #18000,d7`; no ROM CRC check there),
  the clock patches found by their code in any version (1.00 to 2.06 and
  3.06 since 2026-12-24: the Clock section). 1.0x have no ACSI boot scan
  wait to take away.
- **TOS 1.00 and 1.02 between high and colour resolutions** (the user's,
  on the board: 1.02 from high to low, the menu's titles cut off by its
  bar): they convert their desktop's menu from characters to pixels once,
  at boot, and a GEM restart from 16-pixel characters to 8 kept the old
  sizes (1.04 and later convert it again). A real ST changes between them
  only with the other monitor, a reset: so does this one. The patched AES
  routine's ADJUST call (`gemdos.c`'s `native_adjust_request()`) sees the
  request cross the line, keeps GEM where it is and asks for a cold reset
  after the frame (`st.reset_pending`) into the resolution asked for
  (`st.start_resolution`). Low and medium switch as before. Checked: the
  host's scripted Set Preferences (`ST_SCRIPT`, high to low) cut off with
  1.00 and 1.02 without it, whole with it, 1.04 whole without a restart;
  the Tab5 with 1.02 low to high and back, whole both ways.
- The status page's palette: an ST's 512 colours, shown as video.c shows
  them (7 the full level).
- Checked: the host (`ST_MODEL`, a C: folder) every model and TOS to the
  GEM desktop (1.00 once esp32emu's Musashi took MOVE16 for line F: the
  Lessons), the Mega STE at 16 MHz; the Tab5 the rows following the model,
  the ST with TOS 1.00 at 100% (8 MHz, 71 Hz high resolution), the Mega
  STE with TOS 2.06 at 16 MHz from its ACSI image's C:; the MaTouch built.

### The TT (`ST_TT` builds: sdltt, 2026-12-16)

The user's request: the TT and the Falcon in `../sdltt`, the machine in
this core behind a flag. An `ST_TT` build is the core with Musashi as a
68030 (`M68K_68030`, its MMU, the FPU on: `m68k_set_fpu()`), so its CPU is
always the 68030; only sdltt and the host's `tt_host` set it. The boards'
component lists its sources and leaves `tt.c`, `tt_mfp.c` out; sdlste
compiles them empty. Built without the flag every file's machine code and
data are what they were (compared object by object against git's, 16
files, 2026-12-16): keep it so, an `#ifdef ST_TT` alternative beside the
original code, not a rewritten one.

- `ST_MODEL_TT` (`st.h`), `st_config_t.tt_ram`/`tt_ram_size`: TOS 3.06,
  512 KB at $E00000 (`st_init()` takes that size for the TT only), the
  68030 at 32 MHz (`cpu_speed` 4 x 8 MHz; Musashi's 68030 timing, the
  TT's own frame below), the 68882 (`m68k_set_fpu(2)`, since 2026-12-17:
  FSAVE's IDLE frame the 68882's, $1F38 and 60 bytes, not the 68881's 28,
  as programs size the chip; an AUTO probe's FSAVE -(a7)/FRESTORE (a7)+
  saw that and FMUL still multiplied. TOS 3.06's `_FPU` cookie is
  $00020000, "a 68881 or 68882", whichever: its probe runs one FPU
  instruction, $E00460), a VME card: Riebl's LAN card (below, `vme.c`), no blitter (the TT has none: TOS 3.06 probes
  $FF8A00 and gets its bus error). At reset TT-RAM's `ramtop` ($5A4) and
  `ramvalid` ($5A8 = $1357BD13) as after a warm reset, as ST-RAM's
  `memvalid`: TOS takes the size without probing. **Memory sizes**
  (2026-12-17): ST-RAM up to the TT's 10 MB (mem.c goes by `st.ram_size`
  throughout, `RAM_SPACE_END` only the 4 MB gap's end below it), TT-RAM up
  to 256 MB. Past 4 MB of ST-RAM TOS 3.06 halted at GEM's start (a double
  bus fault): its MMU tables are at $700, and a user program's first
  access to a page not yet in the 68030's cache walked them in user mode,
  so `mem.c`'s supervisor-only first 2 KB faulted the descriptor read (a
  bus error "read $000700" at an instruction with no data access). A
  68030 walks its tables as supervisor data: `st_supervisor()` says so
  while esp32emu's Musashi walks (`m68k_mmu_walking()`, its patch 0027).
  Checked (tt_host, an AUTO probe: Physbase, Mxalloc of the largest
  blocks, a long written at each block's end and read back): 10 MB and
  256 MB, the screen at $9DA700, ST-RAM to there and TT-RAM's 256 MB
  ($01000000-$11000000) read back; 8 MB with 128, 10 MB with none, 4 MB
  with 256 to the desktop; sdltt with 10 MB and 256 MB at 101%.
  `st_tt_palette()` (2026-12-17): the colours the mode shows, for sdltt's
  web page (TT Low's 256, the bank's 16 or 4, the monochrome modes' paper
  and ink).
- `mem.c`: a 68030's addresses are 32 bits. The slow paths (`tt_address()`):
  TT-RAM from $01000000, the 24-bit space again at $FF000000, bus errors
  between (VME too); words and longs at odd addresses (the 68030 allows
  them) a byte at a time; the peek/poke and `st_ram_read/write` helpers
  reach TT-RAM (TOS 3 loads programs there: the folder drive's buffers).
- `ST_EXC_FRAME`: a trap's arguments 8 bytes above the stack pointer on the
  68030 (the format word), 6 on the 68000: the folder drive's trap hook and
  the Getmpb watch.
- `tt.c` (the TT's I/O, hooked first in `io.c`'s entry points; `video.c`'s
  picture functions call its own): the TT shifter (video base, $FF8260 and
  $FF8262: bits 10-8 the mode, 3-0 the bank; the 256-entry palette at
  $FF8400 as $0RGB, the ST palette a window on the bank in the STE's bit
  order), every mode drawn at its size (ST Low 320 x 200, ST Medium 640 x
  200, ST High 640 x 400, TT Medium 640 x 480, TT Low 320 x 480 with 8
  planes, TT High 1280 x 960; the one-plane modes' colours since
  2026-12-23 by the TT030 Hardware Reference Manual's 11.8.1, Hatari's
  too: TT High the monochrome output, white 0s and black 1s whatever the
  palette, ST High Duochrome, colour 254 the 0s and 255 the 1s, swapped
  by D1 of colour 0; both had been black and white swapped by colour 0's
  lowest bit, and NetBSD, which sets colour 0 black on any monitor, came
  out white on black in TT High, its console and X; TOS's desktops the
  same pixel for pixel); the SCU (its even bytes answer since
  2026-12-23, $FF on a read: System V writes the system interrupt mask
  as a word at $FF8E00; that mask passes VBL and HBL on, bits 4 and 2,
  `st_update_irq()`: TOS writes $14, System V $EA and has no VBL
  handler; its VME mask, $FF8E0D, passes level 6, both MFPs, by bit 6
  and level 5, the SCC and the LAN card, by bit 5, as Hatari's and the
  Mega STE's, since 2026-12-24: they had passed whatever it said. TOS
  3.06 writes $40, then $60, before it relies on them; TOS 3.06's,
  System V's and NetBSD's runs the same picture and end state as before,
  `ST_TIME` fixed for NetBSD); the configuration switches at $FF9200
  (TOS 3's `_SWI`: $BF since 2026-12-17, switch 7 on: a 1.44 MB drive, as
  Hatari's; $FF before, a 720 KB one); the SCC ($FF8C81-$FF8C87, since 2026-12-17
  esp32emu's Z8530: PCLK 8 MHz, RTxC 3.672 MHz, timed by the bus clock,
  synced each line; its interrupt the 68030's level 5, between the MFPs'
  6 and the VBL's 4, vectored: `z8530_vector()` in the acknowledge, the
  autovector if WR9 says no vector; its lines the front end's,
  `st_scc_tx()` and `st_scc_receive()` (scc.c since 2026-12-24); checked with an AUTO probe:
  TOS's BIOS sent "Hi" on device 7, Modem 2 = SCC B, and "A" on 9, Serial
  2 = SCC A, and took "ok" typed into SCC B through its receive
  interrupts; the host's `ST_SCC_IN=<channel>:<frame>:<text>` types,
  what's sent is printed) and its DMA controller ($FF8C01-$FF8C15, since
  2026-12-17, sdltt's TODO item 6: the TT030 Hardware Reference Manual's
  11.6.1, the SCSI controller's chip): pointer, byte count, residue,
  control (out, on, the count ran out, a bus error), paced by SCC A's
  W/REQ in request mode (WR1 bits 7-6; bit 5 on a received character,
  else on an empty transmit buffer with the transmitter on), looked at
  after every SCC access and each line's sync. In, the bytes go into the
  lanes of the long the pointer is in, a long written once its last lane
  comes, a transfer's last bytes short of a long left in the residue (the
  manual: the program merges them); out, RAM's bytes into the transmit
  buffer. RAM alone, else a bus error (bit 7, cleared by reading
  control) and the controller stopped; the count's end stops it too;
  either pulls the TT-MFP's GPIP 2 low (the SCC DMAC interrupt) until
  the count or control is written. Checked with an AUTO probe
  (`sdmaprobe.py`, scratch; TOS's interrupts off on SCC A): 10 bytes
  typed into SCC A (`ST_SCC_IN=0:...`) by DMA to an odd address, 7 in RAM
  and the last 3 in the residue, the pointer 10 on, control $40, GPIP 2
  low; "DMA out!" sent whole by DMA (control $41); a pointer at $F00000
  control $81, then $01 once read, GPIP 2 low then high. **The
  MFPs' USARTs** (2026-12-17, `mfp.c`, under `ST_TT` until 2026-12-24:
  every model's Modem 1 since, "Modem 1" in Models): the ST-MFP's is
  Modem 1 (BIOS device 6), the TT-MFP's
  Serial 1 (device 8, three wires: no handshake inputs). Each is clocked
  by its own Timer D's output as on the board (TDO into TC and RC: the
  underflow rate / 2, / 16 with UCR bit 7; a stopped Timer D gives 9600
  baud's time rather than a line that never sends), a character's bits
  by UCR (start, 5-8 data, parity, 1, 1.5 or 2 stop). A byte written to
  UDR moves into the shift register when it's free (the buffer-empty bit
  and interrupt, channel 10), goes out through `mfp_usart_hook()`'s
  callback as its last bit goes; received bytes (`mfp_usart_receive()`,
  a 32-byte queue) land one a character time apart while RSR's enable is
  set and its buffer is empty (held, never an overrun: buffer full,
  channel 12; a UDR read empties it). Both step at every sync (a register
  access, a line's end: a byte's callback up to a line late, its timing
  exact). The front end's: `st_mfp_tx()`, `st_mfp_receive()`,
  `st_modem1_carrier()` (DCD and CTS, GPIP 1 and 2, low = on: the ST's
  RS-232 receivers invert; `st_tt_*` until 2026-12-24, io.c's since). Checked with an AUTO probe
  (`ST_MFP_IN=<line>:<frame>:<text>`, `ST_MODEM1_CARRIER=1`, what's sent
  printed with its bus cycle): TOS's BIOS sent "Hi" on device 6 and "S1"
  on 8, took "ok" on 6 and "s1" on 8; "H" and "i" 8482 bus cycles apart
  (9600 baud 8N1: 8356, plus the line's wait); TOS 3.06's default has no
  handshake, so Modem 1 sends without the carrier too.
- **The TT's video timing** (2026-12-17, `tt.c`'s `tt_frame_start()`,
  st.c's `run_line_tt()`): the colour modes (ST Low, Medium and High too)
  at a 31.5 kHz line and a fixed ~60 Hz frame (Alive 6's TT article: the
  TT always 60 Hz on its colour monitor; Atari-Forum: a line 1024 clocks
  of 32 MHz), 521 lines of 257 bus cycles, 59.9 Hz, 480 shown from line
  33 (ST Low and Medium each line twice); TT High 71 Hz, 1000 lines of
  113 cycles, 960 shown (its rate assumed: no source found). The rates
  are the whole numbers sdlemu paces by. The VBL 64 cycles into line 0;
  display enable the line's three quarters from its eighth; Timer B's
  event at its end on every picture line shown, in every mode (an MFP
  read after it sees it, `st_timer_b_due()`): a doubled line's second
  scan line, so ST Low and Medium give 200 events a frame (since
  2026-12-17, sdltt's TODO item 5; 400 before, one a scan line). Alive
  6's TT article: in those modes "a HBL interrupt is only executed after
  each line has been drawn twice"; Hatari 2.6.1's TT counts 200 there
  too (the probe below on its TT: ST Low and TT Medium both 200 at 60 Hz,
  so it doesn't model the TT's own modes); the TT030 Hardware Reference
  Manual (June 1990) lists Timer B on the ST-MFP without saying what
  drives it. The video counter
  ($FF8205-$FF8209) moves along the shown lines. The frame takes the
  base and the mode as it begins and draws from them; line keys as the
  STE's (`video_wrote()` into the frame's screen memory, 150 KB in every
  TT mode, under video.c's 256 KB window; the frame's geometry and the
  shifter's writes in every key), so the presenter redraws only changed
  lines. Checked (tt_host): TOS 3.06 boots to its desktop at 60 frames
  a second (200 ticks of hz_200 every 60 frames); an AUTO probe counted
  Timer B and hz_200 over 60 VBLs after XBIOS EsetShift: ST Low 400
  events a frame at 59.7 Hz (200 since item 5), TT Medium 480 at 60.0,
  TT High 960 at 71.0;
  `ST_KEYCHECK` (now sized for 1280 x 960) through the boot and Set
  Preferences into TT High, TT Medium and TT Low: no line changed under
  an unchanged key; sdltt headless 100%, 60.0 frames a second, the
  emulation 25% of a core (22-23% with the STE's 313 longer lines).
- **The TT's memory timing and the 68030's caches** (2026-12-17, `mem.c`
  under `ST_TT`, `tt_cache_slice()` from st.c at each slice's start):
  Musashi's 68030 times instructions as the cache case (no fetch, no
  wait), so the TT ran GEMBench 6.31 2.4 times as fast as a real one
  (its RAM and ROM tests 3.2 times; only Integer Division, all in the
  cache, at the real time). Each CPU access is now charged its memory's
  extra 68030 clocks unless a cache has it: ST-RAM 10 a word or a long,
  TT-RAM 5 a long and 12 for a burst line, the ROM 11 a long and 5 more
  for an instruction, I/O its own waits (`st_tt_timing[]`); the
  instruction and data caches as tags only (16 lines of 4 longs, direct
  mapped; timing alone, the data always from memory, so DMA can't leave
  them stale), as CACR says: enable, freeze, burst fill (TT-RAM alone
  bursts), the data cache written through, WA allocating long writes;
  CACR's clear bits act at the next slice and then read 0, as a 68030's
  (TOS 3.06's $3111 read back $3919 before). Without the instruction
  cache a fetch still brings a long. Instruction reads reach mem.c apart
  from data through esp32emu's Musashi fetch callbacks (its patch 0029,
  `-DM68K_FETCH_CALLBACKS`, which `mem.c` requires), and MOVEM.L to
  -(An) writes longs now (patch 0030: it wrote two words, the 68000's
  way, and GEMBench's RAM test paid for twice the writes). Fitted to
  GEMBench's own reference sets from two real TTs (TT16MED: TOS 3.06,
  both caches, running from TT-RAM; TTNOCACH: no caches, from ST-RAM),
  run in `tt_host` by script in ST Medium (`ST_TT_TIMING=<ST word>,<ST
  long>,<TT>,<TT burst>,<ROM>,<ROM fetch>` overrides the costs,
  `ST_TT_NOCACHE=1` turns the caches off): every test but Float Math
  within 0.90-1.02 of the cached machine (geometric mean 0.98) and
  0.88-1.12 of the uncached one (0.99), against 0.28-1.00 (0.42) before;
  the two machines differ by that much themselves (RAM Access 15.3 s
  cached, 14.7 uncached). The cache-on to cache-off ratios came out as
  the real ones (VDI Text 0.64 against 0.60, Blitting 0.48 against
  0.46), so the caches' share is right, not only the level. Float Math
  (the same day, esp32emu's Musashi patch 0031: the 68882's own times
  from its manual, heads, tails and overlap, where Musashi had a
  68040's): 0.71 and 1.07 of the two machines (0.38 and 0.75 before);
  the two differ by 40% there, the uncached one the faster, so a
  machine's difference, not a cache's. Hatari 2.6.1's TT (`--machine tt
  --cpu-exact --data-cache`) times the same loops quite differently
  (uncached accesses much cheaper, cached code dearer): no reference
  for this. sdltt 100%, the emulation 17% of a core (25% before: waits
  cost no host time). For a TT-RAM program the folder drive's Pexec
  now creates the basepage with mode 7 and the program's flags (`d1`
  into the cartridge's call), so GEMDOS loads it into TT-RAM as a real
  TT does (mode 5 had put everything in ST-RAM; GEMBench's "Ran from
  ALT-RAM" needs it).
- **The VME bus and a LAN card** (2026-12-17, sdltt's TODO item 7,
  `tt_vme.c`, the TT only; `vme.c` since 2026-12-24, the Mega STE's too:
  above): Riebl's VME LAN card, an AMD Am7990 LANCE
  (esp32emu's `am7990`, moved there from esp32sun) with 64 KB of RAM of
  its own, all the LANCE sees; its map as FreeMiNT's LANCE driver has it
  for the TT (RIEBLTT.XIF, read as a hardware reference only): the
  LANCE's data and address ports at $FE00FFF0/$FE00FFF2, the RAM at
  $FE010000 (battery backed: the Ethernet address 00:00:36:04:54:54 in
  the initialization block's place, the driver checks Riebl's four
  bytes; its last byte the vector the card answers its acknowledge
  with), the rest of the VME spaces bus errors (`mem.c`'s slow paths).
  Since 2026-12-23 it answers at System V's jumper setting too,
  $FEC0FFF0/$FEC10000 (a real card at one; none of the drivers looks at
  the other's place), and its RAM holds Riebl's battery-backed copy of
  the address, the magic $09051990 at $EE8A and the address at $EE8E:
  System V's la driver reads it there, and NetBSD's le now takes
  00:00:36:04:54:54 from it (00:00:36:04:00:00, its default, before).
  Its interrupt is VME IRQ 5: the 68030's level 5 while the SCU's VME
  mask has bit 5 (TOS 3.06 writes $40, then sets bit 5: $60), acknowledged
  after the SCC. The cable is the front end's (`st_tt_lan_tx()`,
  `st_tt_lan_receive()`: sdltt's usernet, a NAT, 192.0.2.0/24); without
  one the LANCE has no transceiver. Checked with an AUTO probe
  (`lanprobe.py`, scratch, programming the LANCE as the driver does): an
  init block and one-entry rings in the card's RAM, INIT (IDON), a 32-byte
  frame to the card's own address through internal loopback received
  whole with its CRC, the descriptors handed back; with INEA its
  interrupt through vector $50 once, the handler's clear taking it down;
  in sdltt an ARP request for 192.0.2.2 answered by usernet's gateway
  into the receive ring. And FreeMiNT 1.18.0 (its release's MINT030.PRG,
  inet4.xdd and riebltt.xif on a 1.44 MB floppy) boots to its shell and
  its driver finds the card: "AM7990: driver v1.2 (rle0) for RIEBL VME
  (TT) (00:00:36:04:54:54)". FreeMiNT hadn't started on the TT before:
  esp32emu's Musashi ran a 68040's CINVA ($F418, FreeMiNT's CPU probe)
  as nothing on a 68030, so FreeMiNT took it for a 68040, ran `movec tc`
  and crashed into TOS's handler (Musashi's patch 0033: line 1111 for
  coprocessors 2-7). MiNT-Net's tools over it (2026-12-17, the FreeMiNT
  1.19 snapshot's below): `ifconfig rle0 addr 192.0.2.15 netmask
  255.255.255.0 up`, `route add default rle0 gw 192.0.2.2`, `ping -c 3
  192.0.2.2`: ARP answered, three echo replies (5-30 ms), the host's
  `ST_NET`. **STinG** (2026-12-17, sdltt's TODO item 7): STinG 1.06
  (the TCE Falcon CD's) has no driver for the LAN card, only serial
  links, so it goes over SLIP on a serial line into the same usernet
  (esp32emu's SLIP line; the host's `ST_SLIP=modem1`): TOS 3.06 with
  HSMODEM A07's DRVIN.PRG and MFP.PRG and STING.PRG in AUTO, XControl
  (the German one, the same CD) with STinG's two CPXs (Internals:
  Active; Port Setup: Modem 1, Active, IP 192.0.2.15, MTU 1500, SLIP,
  Reload Routing Table), ROUTE.TAB `0.0.0.0 0.0.0.0 Modem 1 0.0.0.0`,
  all by scripted mouse and keys: STinG's PING to 192.0.2.2 "5 packets
  sent, 5 received; 0 % lost". Without HSMODEM, STinG bombs (two, a bus
  error at $FFFB33) at its first packet: SERIAL.STX calls TOS 3.06's
  Modem 1 output routine through Bconmap's table and keeps a pointer in
  A2 across the call, and the routine (the real ROM's, $E0241E) loads
  $FFFFFA01 into A2: a real TT does the same (STinG's notes lean on
  HSMODEM). FreeMiNT 1.19's `slattach` on /dev/ttyS0 brings sl0 up but
  sends nothing, here and in Hatari 2.6.1's TT alike (its MFP driver
  never writes the transmit register): not a test for it.
- `tt_rtc.c` (2026-12-17, after esp32pc's `rtc.c`): the MC146818 at
  $FF8961/$FF8963. The time is the host's plus an offset that setting it
  moves (TOS 3.06 raises SET in B, writes binary 24-hour fields with the
  year counted from 1968, clears SET; a field alone moves it too), so a
  time set on the TT stays set (`st_tt_clock_offset()`; sdltt keeps it);
  binary or BCD, 12 or 24 hours as B says; register A's update in
  progress the last 244 us of each emulated second; interrupts on the
  TT-MFP's GPIP 6 (low): periodic at A's rate, the alarm (1, 3, 5; $C0 and
  up any), the update's end, looked at each line, register C cleared by
  its read. The NVRAM (14-63) kept across resets (`st_tt_nvram_get/set()`;
  sdltt keeps it). On the TT it's the machine's wall clock: acia.c's
  `ikbd_clock_now()` asks it, so GEMDOS's patched tick and the folder
  drive's file dates follow it, and setting it refreshes GEMDOS at once.
  The alarm registers are 1, 3 and 5 only (an odd-register test first
  took the day and year for alarms: dates read 2096-12-00). Checked with
  an AUTO probe on the folder drive: Gettime the host's time, Settime
  2031-05-17 13:45:20 read back by Gettime and GEMDOS, the file it wrote
  dated so on the host, 98 periodic interrupts in 100 ms at 1024 Hz.
  In the host build (`st_clock_base`, `ST_TIME`) the clock runs by
  emulated time from it, as the IKBD's (2026-12-23: System V's boot
  depended on the host's clock, and runs didn't repeat); the boards and
  sdltt keep real time.
- **Unix on the TT** (2026-12-23, the user's request: atariunix.com's
  hard disk images): **Atari System V Release 4.0** (UniSoft, 1.1-06, the
  vanilla runtime + networking image) and **NetBSD 6.1.4** (ATARITT,
  with X11) boot to their logins from SCSI 0 in tt_host (10 MB ST-RAM,
  16 or 64 MB TT-RAM, TOS 3.06): System V's root shell runs `uname -a`
  ("UNIX_System_V ultiasv 4.0 1.1-06 mc68030 m68k"), `df -k`, `date`
  (2026, no Y2K limit); NetBSD's `uname -a`, `df -h`, `sysctl hw.model`
  ("Atari TT (m68030 CPU/MMU mc68882 FPU)"). What it took: System V's
  loader and kernel arbitrate on the SCSI bus and wait for the phase
  mismatch interrupt (`tt_scsi.c`); its kernel writes the SCU's mask as
  a word and masks VBL there (`tt.c`, `st.c`); and when it set the clock
  `gemdos.c`'s clock hook wrote TOS's time words into its kernel's code
  ("kernel bus/addr error" now and then: `gemdos_clock_set()` publishes
  at once only while GEMDOS's tick runs, the ST builds too). NetBSD
  needed esp32emu's Musashi (page descriptors' unused bits, bus errors at
  the logical address, bit fields' bytes). System V's first boot finds
  no tape drive (TP), so mUNIX builds a kernel without its driver and
  reboots (`/stand/unix created`); its loader waits at `Boot:
  hd(0,0)unix` for Return each time. With the LAN card at its jumper
  setting (since the same day's network work) a fresh copy's first boot
  rebuilds its kernel again and reboots to that prompt. The loader takes
  a scripted Return at some moments only (2026-12-24, a fresh copy in
  tt_host: Returns at frames 1000 and 4900 load the kernel, 2000, 5000,
  7000 ... don't, and 2178310, the commit that first booted it, does the
  same): when a script sticks at the prompt, try other frames before
  suspecting the emulator. **Its network** (the same day, the
  user's request): its la driver finds the LAN card at Riebl's other
  jumper setting, $C0FFF0/$C10000 (`vme.c` answers at both), reads
  the address from the card's battery-backed RAM (Riebl's magic at
  $EE8A: "la0: Ethernet address not set" without it) and is set up for
  Hatari's network, 10.0.2.15 with the gateway 10.0.2.2, which usernet's
  `follow_guest` now gives it (sdltt and tt_host turn it on): `ping
  10.0.2.2`, `nslookup` through 10.0.2.3, a web page fetched from the
  host over `telnet 10.0.2.2 8765`, and telnet in through a forward
  (`ST_NET=2337:23`, sdltt's `SDLTT_FORWARDS`: root's login, `who` on
  pts/0). inetd and in.telnetd read NULL (inetd.conf's blank second
  line, a pty's name) and UniSoft's kernel answers a user read of page 0
  with 0 only through the 68030's long fault frame: esp32emu's Musashi
  stacked the short one for every data fault, and both died of SIGSEGV
  ("<inetd> has FAILED" in SAC's log) until it took a read's fault long
  and completed a read its handler had finished. **X** (the same day):
  System V's X server (`/usr/bin/X11/X`, X11R4 with Motif) runs on the
  TT's monochrome monitor alone, as the image's readme says (Hatari's
  `--monitor mono`): on the multisync one its kernel refuses the
  monochrome screen ("error setting monochrome screen: No such file or
  directory", "no screens found" in `/var/X11/xdm-errors`) and xdm
  restarted it about once a second, the console losing typed keys
  meanwhile (the X server opens `/dev/ikbd` at each try and takes them:
  the ACIA had no overrun, every byte read). With the config's mono
  monitor (the TTM 194, below) TOS starts in TT High and xdm's login
  comes up: root's session is mwm alone (Xsession's `exec xterm` after
  `exec mwm` never runs), its root menu's New Window an xterm that runs
  `uname -a`, telnet in beside it; in sdltt too (its Monitor row).
  NetBSD finds the card (le0) and takes 192.0.2.15 by DHCP (ping,
  ntpdate); its X (XFree86 3.3.6a's XF68_FBDev, NetBSD's own fbdev
  server on `/dev/viewNN`, `fbdev_netbsd.c` in NetBSD's xsrc;
  `/usr/X11R6/lib/X11/XF86Config`) on the monochrome monitor: `startx`
  gives twm, xclock and the xterms, which run what's typed. On the
  multisync monitor (the console in ST High) the image's XF86Config
  fails it, as it would on a real TT (2026-12-24): its Display
  subsection is `Depth 1` with "1280x960" first, the kernel has no TT
  High on a colour monitor and gives the nearest size, TT Medium
  (640x480, 4 planes), and the server starts its iplan2p4 code with
  depth 1's pixmap formats alone. `iplInitVisuals()` then finds no
  visual (`xalloc(0)` is NULL), `fbdev_netbsd.c` ignores the failed
  screen init, and `iplCreateDefColormap()` reads the NULL visuals list:
  signal 11 at `cmpl (a0),d0`, `a0` the ScreenRec's `visuals` (offset
  100). With `Depth 4` and `Modes "640x480"` in that subsection (the
  file's commented-out ones have them) X runs on the multisync monitor:
  twm, xclock and xterms in TT Medium's colours, typing in the xterm,
  `xdpyinfo` 640x480, 4 planes, PseudoColor by default. The site's "ultimate +
  SP1" System V image (gcc 3.3.6, X11 applications) boots to its login and
  root's shell runs. Its kernel is made for a NetUSBee (no `la`), so with
  the card its first boot rebuilds it once ("No driver for LA board 0 at
  0xFEC0FFF0", mUNIX) and later boots load that kernel; without the card
  there is nothing to rebuild. SP1's `sp1hw` then finds the card (en0)
  and its `dhcpc` takes 192.0.2.15 from usernet (gateway 192.0.2.2, DNS
  192.0.2.3), with no follow needed. Tested on 2026-12-23 in tt_host and
  sdltt: ping to the gateway, `nslookup`, a file from the host and a page
  from outside over bash's `/dev/tcp`, and telnet in through the forward.
  A ping past the gateway gets no answer, since usernet answers only its
  own. `ifconfig en0` shows UP,BROADCAST,NOTRAILERS without RUNNING; the
  vanilla image shows the same. On the monochrome monitor its xdm login
  comes up too. Its MINIX 1.5 is MINIX-ST and runs on the ST builds (TOS 1.04
  ST, 1.62 and 2.06 STE, its AHDI disk on ACSI 0: C:\MINIX.PRG from the
  desktop, `hd3` at its root prompt) but not the TT: it loads its kernel
  at $600, over TOS 3.06's MMU tables at $700 with translation still on,
  and its first write to the YM2149 goes through garbage tables (a bus
  error at $B8AC6600; a real TT the same). Started from AUTO it fails on
  the ST as well (sig 7 in MM): MINIX.PRG's stack is then inside the
  area it copies the kernel to, and its `jsr` into it puts the return
  address over MM's code.
- `tt_scsi.c` (2026-12-17): the NCR 5380 ($FF8781-$FF878F) as the
  initiator and the SCSI DMA controller ($FF8701-$FF8715), esp32emu's
  `components/scsi` disks on images at IDs 0-6 (`st_scsi_insert()` ...,
  `st.h`; the TT is ID 7). The bus a byte at a time as the 5380 shows it:
  the target's REQ with its phase, the initiator's ACK (its rise takes an
  outgoing byte or lets an incoming one go, its fall moves the target on),
  selection by SEL and the ID bit with BSY let go; TOS 3.06's own driver
  works that way, polled ($E01B68-$E01D16). A driver's DMA (AHDI 6's
  SHDRIVER uses it) moves a data phase at once when the 5380 (mode bit 1,
  start DMA send or initiator receive) and the controller (control bit 1)
  are both set going, then the end of DMA, the count's zero bit (control
  bit 6) and the interrupts: the 5380's on the TT-MFP's GPIP 7 (high),
  the controller's on GPIP 5 (low after its count runs out; the Atari
  Wiki's memory map, Hatari's PRs 53 and 54). A SCSI image whose root
  sector sums to $1234 boots like an ACSI one: `acsi.c` counts its
  partitions for the folder drive's letter (`acsi_boot_partitions()`) and
  its free space (`st_scsi_space()`). The host's `ST_SCSI0`-`ST_SCSI6`
  attach images, `ST_NEWHD=<path>:<MB>` makes a bootable AHDI 6.061 disk
  from `roms/ahdi.img`. Checked: TOS 3.06 boots from such a disk on SCSI
  0 (polled), AHDI mounts C: (DMA), the folder drive is D:, the desktop's
  Save Desktop wrote C:\NEWDESK.INF and it was there after a reboot.
  The DMA in (2026-12-17, sdltt's second list, item 3): the bytes go into
  the lanes of the long the pointer is in, a long written once its last
  lane comes, a transfer's tail short of a long left in the residue for
  the driver to merge (the manual's 11.6.1, as the SCC's controller). It
  wrote every byte at once, and AHDI 6's merge then put the residue's
  stale bytes over a transfer's end: FreeMiNT, loaded from a SCSI disk
  into TT-RAM, had a relocated `jsr` broken (into zeros in ST-RAM, line
  F). The host's `ST_STOP` takes a range (`lo-hi`): the first PC in it,
  a jump into data, found that. Since 2026-12-23 (UniSoft's System V,
  below) the 5380 arbitrates (mode bit 0: won at once, the TT alone on
  the bus; AIP in the initiator command register, BSY and the ID on the
  bus; that ID isn't a target at the selection after) and raises the
  phase mismatch interrupt (DMA mode, REQ, a phase the target command
  register hasn't got), checked after mode and TCR writes and each REQ;
  AHDI 6.061 from SCSI 0 unchanged (the clock probe in its C:\AUTO, its
  files on C: through DMA).
- `tt_mfp.c`: the TT-MFP ($FFFA81) is `mfp.c` compiled again with its
  functions renamed (mfp.c decodes a register by the address's low six
  bits: the same there); both MFPs at level 6, the ST's acknowledged first;
  `run_to()` stops the CPU at either's next event.
- **A multisync monitor** (the user's call: every TT mode, as on the ST and
  STE): the monochrome-detect line (the MFP's GPIP 7) follows the TT
  shifter's mode, monochrome in TT High alone (`tt.c`'s
  `monitor_follows()`; video.c's STE multisync code stays out of the TT's
  way). TOS 3.06's VBL handler watches that line and resets through
  `swv_vec` ($46E) when it disagrees with the mode: with the colour line,
  TT High lasted a frame and the TT rebooted into ST Low. **Or Atari's
  monochrome monitor** (2026-12-23, the TTM 194: `st_config_t.monitor`
  mono on the TT; sdltt's Monitor row, the host's `mono` argument): the
  line always monochrome, so TOS starts in TT High and keeps it, as a
  real TT with one (Hatari's `--monitor mono`); System V's X server needs
  it (above). GEM's first start takes a remembered colour mode on it no
  more (`native_adjust_request_306()`: TOS's VBL handler would reset the
  machine there); sdltt offers TOS's own choice of modes on it (no
  `any_resolution`): TT High.
- `tos_patch.c` for 3.06 (`ST_TT` only): the four ROM chips' CRC check
  skipped (`bra.w` past it, $007D4; the STE's clock patch matches 3.06's
  code too and the copy failed its CRCs), the 80 s spin-up wait as 2.06's
  ($009A2, with the folder drive or an image), and every resolution in
  Set Preferences (`any_resolution`): the desktop's table of allowed modes
  at $94CC filled for all six (the monitor's test at $33DFE always the
  colour path, the fill $33E14 six bytes), and GEM's start ($E066D4) no
  longer keeps TT High once in it ($066EC) or turns a request for it into
  ST Low ($06704). **The resolution remembered** (2026-12-17: the user's
  TT High was ST Low again after sdltt's restart; the ADJUST and REPORT
  calls were the STs' AES routine's alone): the same routine's `move.w
  (a0),d1` ($066E0, the request: 1 the current mode, else the mode + 2)
  and `moveq #0,d0` ($0678A, before it returns sshiftmd) are native
  calls (`gemdos.c`'s `native_adjust_request_306()`,
  `native_report_rez_306()`): GEM's first start after a reset takes
  `start_resolution` (Getrez's 0-2, 4, 6, 7), and every start reports
  the mode (`resolution_changed`) and keeps it for a reset too. Checked
  in tt_host (`ST_REZ=6/4/7/1`: TT High, TT Medium, TT Low, ST Medium;
  Set Preferences to TT High by script, then a reset: TT High again) and
  sdltt headless (TT High chosen through the console's mouse: `rez=6`
  saved, and the next start in TT High); the ST builds' objects byte for
  byte as before (st.c, gemdos.c, tos_patch.c).
- The host's `tt_host` (`make -C components/atari_st/host tt`, objects in
  `build-tt/`; its `mono` argument the TT's monochrome monitor since
  2026-12-23, the multisync one without it): `ST_MODEL=tt` (the default
  there), `ST_TTRAM=<MB>` (4),
  `ST_NET=1` or `<port>:<the TT's port>[,...]` (the LAN card's cable:
  esp32emu's usernet as sdltt has it, 192.0.2.0/24, its clock the emulated
  one; `ST_NET_LOG=1` prints each frame's kind, addresses and ports),
  `ST_SLIP=<modem1|serial1|modem2|serial2>[:<port>:<the TT's port>,...]`
  (that serial line as a SLIP link into a usernet of its own, the same
  addresses; Modem 1's carrier on; the ST build's too since 2026-12-24,
  with `ST_MFP_IN` and `ST_MODEM1_CARRIER`), `ST_PCLOG` prints A0-A6 too. Its
  bus error log gives the 68030's 32-bit addresses (a TT-RAM PC came out
  as its low 24 bits: $1050700 read as $050700, in freed ST-RAM). The
  Makefile has the TT objects depend on esp32emu's chips' headers too: a
  struct grown there (the SCC's) under an old `tt.o` made a machine with
  two layouts, and TOS crashed at once.
  TOS 3.06's bring-up went through it: each stop a bus error in a probe TOS
  doesn't catch (the DIP switches, the SCC's DMA control at $FF8C14) or a
  poll of hardware that never answers (the TT-MFP's timer), found with
  `ST_STOP`/`ST_RING` at TOS's crash handler ($E0121C: its own Pterm traps
  into itself before GEMDOS is up, so $380's record shows only the last
  trip) and `ST_PCLOG` at the code writing $FF8262.
- **The mouse from a fast host** (2026-12-18, the user's: sdltt's mouse
  wrong on Windows; `acia.c`, first under `ST_TT`, the same day for every
  model at the user's word: sdlste and the boards too): sdlemu hands on every SDL
  motion event, and on Windows a relative-mode mouse reports at its
  polling rate (1000 Hz: a packet each, 3000 bytes a second against the
  line's 781). The IKBD queued a packet per event, its 256-byte queue
  filled, `out_byte()` dropped bytes inside packets and TOS read the rest
  out of step: the pointer jumped, menus opened. The relative motion is
  summed now and a packet sent when the line is free (the queue empty),
  as the 6301 sends what it has counted, at most 127 each way a packet;
  a button change not yet sent goes out before the next one. Checked
  with sdltt headless (TOS 3.06, ST Low): 100 one-pixel moves right and
  100 left through the console at 1 kHz, the screen before and after the
  same pixel for pixel (1359 pixels differed before: the pointer
  elsewhere, at 300 a menu open); sdlste the same test with TOS 2.06.
  The boards' Bluetooth mice report ~100 times a second, under the line's
  rate, so they never filled the queue: built for both, the user's check
  on them to come.
- Checked (2026-12-16): TOS 3.06 to its desktop with 4 MB ST-RAM and 4 MB
  TT-RAM (memory test, folder drive C:), all six resolutions chosen in Set
  Preferences and shown, TT High left again for TT Medium; sdltt at
  99-100% of real time (emulation 22-23% of a core). What's left: sdltt's
  TODO.md.

### The Falcon (`ST_TT` builds: sdltt, 2026-12-17)

The user's request: the Falcon in sdltt beside the TT, the DSP from
esp32emu's `dsp56k` (the Indigo's). The same `ST_TT` build as the TT's
(the 68030 the CPU type either way); `ST_MODEL_FALCON` (`st.h`), its own
hardware in `falcon.c` (hooked in `io.c` after the TT's, its frames and
pictures through tt.c's functions, which hand them on: `ST_030()` and
`ST_FALCON()` in `st_internal.h`). The non-TT builds' objects unchanged
(objcmp: 0 of 20 differ; `falcon.c` compiles empty without the flag).

- The machine: the 68030 at 16 MHz (`cpu_speed` 2 x 8 MHz; $FF8007 bit
  0 switches it to 8), no FPU (`m68k_set_fpu(0)`: FPU instructions take
  line 1111, as on a stock Falcon; `st_config_t.fpu` puts a 68881 or a
  68882 in its socket, the host's `ST_FALCON_FPU=1` or `=68881`; the TT's
  a 68881 or its 68882, `ST_TT_FPU=68881`, since 2026-12-17: FPU-Check
  names either chip, "Line-F MC68881" with its own times), TOS 4.04 or 4.02 (512
  KB at $E00000), 1, 4 or 14 MB of ST-RAM (`memvalid` as for the others:
  TOS skips its memory test), no TT-RAM. Its 24 address lines: `mem.c`'s
  slow paths take every address past $FFFFFF as its low 24 bits (TOS 4
  reaches I/O at $FFFF8xxx and IDE at $FFF00000). $FF8006 reads the
  monitor (bits 7-6: 0 SM124, 1 RGB, 2 VGA, 3 TV; `st_config_t.
  falcon_monitor`) and the memory (bits 5, 4, 1, with the ROM's 2 waits:
  Hatari's values); $FF8007 the bus control (bit 6 a warm start, kept
  through resets); the configuration switches at $FF9200's high byte $BF
  (the AJAX floppy controller, DMA sound). The ST's MFP, ACIAs, YM2149,
  DMA chip and blitter; the TT's SCC (level 5, vectored) and MC146818 (its
  interrupt not wired on the Falcon; the machine's wall clock as on the
  TT). GPIP 7 is the sound system's SNDINT alone (`st_update_gpip7()`: no
  monochrome detect, the monitor is $FF8006's). The DMA chip's
  $FF860E (the floppy's density) reads back as written (Hatari's; AHDI's
  Falcon SCSI code waits for its bit 3 clear, and hung on our $FF).
- **High-density floppies** (2026-12-17, the TT and the Falcon): a track
  of 12 or more sectors is a high-density one (`floppy.c`'s
  `standard_track()`, `ST_TT` only: 12500 bytes a turn, 500 kbit/s, so
  its bytes come twice as fast; the 18 of a 1.44 MB disk), and both
  machines' drives read a track at its own density only: $FF860E's bits
  1-0 3 for HD, 0 for DD, else the WD1772 finds no ID there (`fdc.c`'s
  `density_matches()`, Hatari's rule; read track gives gap bytes), so TOS
  tries the other density, as on the real machines. The TT has the
  register too, and its switches say an HD drive (above). Formatting
  with the HD bits writes a track's 12500 bytes. Before, an HD image's
  18 sectors were squeezed into a DD track and read at DD speed whatever
  the register said. The host's `ST_FDCLOG` logs the register's writes.
  Checked with an AUTO probe on the disk itself (`hdprobe.py`, scratch:
  a FAT12 disk with a 20 KB file over several tracks; the program reads
  it, writes it back as A:\HDOUT.TXT and saves what it read on C:):
  TOS 4.04 and 3.06 boot from a 1.44 MB disk and from a 720 KB one, the
  file read and written back right on both (a script checked the copy in
  the image's FAT); on the HD disk all 180 sector commands at density 3,
  on the DD one all at 0 after one seek-verify failed at 3 (TOS 4 tries
  HD first); sdltt the same on both models, 99-100%.
- **MIDI** (2026-12-17, the TT and the Falcon; the ST builds' MIDI ACIA
  as before): the ACIA at $FFFC04 with a transmit data and shift register
  and a receive queue, a byte each 320 us either way (31250 baud, 10
  bits), its interrupts as the keyboard's; the front end's
  `st_tt_midi_tx()` and `st_tt_midi_receive()` (st.h; sdltt's TCP port
  2334). An overrun when the machine doesn't read in time (MIDI has no
  flow control). Checked: sdltt headless, an AUTO probe sending "MIDI"
  through TOS's BIOS device 3 and reading two bytes back, a client on
  2334: "MIDI" out, "ok" in, on both models.
- **Real Falcon programs** (2026-12-17, sdltt's TODO item 2: the user's
  TCE Falcon 030 Power CDs; a survey script in scratch unpacks each
  program from its ARJ into a C: folder of its own and starts it from the
  desktop's autorun line, NEWDESK.INF's `#Z 01 C:\...@` (GEM's mode in
  #E's fifth and sixth bytes), screenshots at four points; Hatari 2.6.1's
  Falcon on the Linux PC the reference, from its debugger's `screenshot`
  breakpoints). 47 programs: demos (DSP ones among them), games, system
  checks, trackers. Three faults of ours found and fixed:
  (1) the folder drive's loader refused a program file shorter than its
  header says (packers' output: Agony's and a plasma demo's 56 bytes
  short, Ignis's 1; the desktop said "TOS error #35"): TOS 4's own loader
  takes them (Agony from a floppy's AUTO folder ran), so `gemdos.c` loads
  what's there and zeros the rest (`ST_TT` only: the ST's build keeps
  EPLFMT, an open item for the boards);
  (2) the DSP host port's bus time: Musashi times the 68030's data
  accesses as free, and programs stream words to and from the DSP without
  its handshake, paced by each byte's bus cycle (Star Wars lost a word
  sent, Eko System read words before they came): `mem.c` charges every
  byte of a $FFA200-$FFA207 access 2 bus cycles (4 clocks at 16 MHz: a
  word 8, a long 16; Hatari 4 for each byte past the first on top of its
  own bus cycle's);
  (3) the DSP's SSI started transmitting the slot TE was set in
  (esp32emu's dsp56k): "When TE is set and a frame sync is detected, the
  transmit portion of the SSI is enabled for that frame" [UM 11.3.3.2].
  Ribbit sets TE and TIE a few instructions before its handler first
  writes TX, with 8 slots a frame and no handler for the underrun's
  exception vector: it underran and that vector ran forever. The
  matrix passes DSP56K_SSI_FIRST at each frame's first slot: TE now
  waits for it.
  Then running as in Hatari: Agony, Bound 42, Dutch demo, Firestarter,
  Flight DSP, Fractal DSP, Function Main, FPU-Check (with the 68882),
  Gloop (all its parts; its last part's 3D object not drawn), Ignis, Liquid
  and Dream Dimension (DHS menus), MegaPlayer, MP2 player (its GUI), Pinball
  Dreams VGA, Plasma (68882), Radical Race, Ribbit, Running, Sirius B,
  Star Wars, Steel Talons, Substation, SysInfo, Terminal Fuckup's zoomer,
  Vroom, the F030 test; Weltschmerz, Tunnel, Avena and Llamazap wait for
  their keys as there; the same as Hatari's: Zero 5 (a band at the top),
  Mars DSP (hangs), Ishar 3 (black), Wolfenstein 3D 0.6. Obsession shows
  its logo here, Hatari's screen stays black (not looked into); Robinson's
  Requiem and others asked their questions, not run in Hatari. Since
  2026-12-17 (sdltt's second list, item 1) four more of ours, under
  `ST_TT` (the ST builds keep theirs: open items for the boards): the
  folder drive's Fseek went past a file's end where TOS refuses with
  ERANGE and keeps the position (Graoumf Tracker tests for the end by
  seeking a byte on, then read and got 0: its "Error 026"); its Fread
  refused a count past RAM's end even for a file that ends first (TOS
  reads what's left: Graoumf reads its sub-programs with a count of
  $FFFFFF, EIMBA, and Super Bomber Man's data came back empty, so its
  sprite list called into TOS's data); a path component is cut to 8
  characters of name and 3 of extension, as TOS's parser does (Obsession
  opens "PIN.BWS" with a carriage return after it); and the Falcon's
  colours line by line (the Videl, below: Obsession's table and its panel
  have a palette each). Graoumf Tracker now reaches its main screen
  (past its shareware notice, a click), Super Bomber Man its level as in
  Hatari, Obsession its tables in their colours (Hatari 2.6.1 shows
  black there); the survey's other programs as before or further (Avena
  past its key, Llamazap to its protection screen). Gloop's last part
  and Eko System since too (the same day): a DO loop of theirs ends with
  a two-word JSR at LA-1 (allowed: the manual forbids only those that
  begin at LA), whose loop's end comes at LA's fetch, so it stacks the
  loop's start; esp32emu's core stacked the address after the JSR and
  lost the loop's end, the routine came back past the loop with its
  entries still stacked, and Gloop's object got only empty face lists
  ($00FFFF), Eko System waited at its first scene change. Found by
  stopping both DSPs at the same moment (the 68030 breakpoint where
  Gloop's routine first sends the block, then the DSP's at P:$0071 after
  its last word; Hatari's `b pc = ...`, `db pc = ...`, `dm`, `trace
  dsp_disasm,dsp_disasm_reg`) and comparing: the code the same, much of
  the data random (time-seeded), the instruction paths the same for 5220
  instructions until an RTS went elsewhere. Gloop's torus now turns, Eko
  System runs its scenes (its 3D room, the Z-buffer Gouraud spheres).
  **TT software**
  (the same day): a survey of 22 GEM applications and checkers from the
  TCE CD (`survey.py`'s monitor "tt": TOS 3.06, TT Medium through
  NEWDESK.INF's #E second byte, the resolution + 1): Thing, Kobold,
  CAT, Calamus SL, GemView, Zoom, the TT/F030 Morpher, Everest, Papyrus,
  QED, GFA Basic 3.6TT, Gemini, GemBench, Cardfile, Dacapo, GemHex,
  SysInfo, FPU-Check (the 68882) all start and show their screens;
  Diskus wants sectors (the folder drive has none), Winx is TOS 4.04's.
  **TOSEC's Falcon and TT disks** (2026-12-17, sdltt's second list, item
  2): the "Collections - Falcon" set (14 PD floppies, German GEM programs
  and games) run from the image in drive A (the survey script's floppy
  entries: the desktop's autorun at A:\, the image a copy), 25 programs
  on the Falcon: all start; ST-resolution ones run in their own mode
  through #E's Falcon mode word (ST Low $0092, ST High $0098): Coltris,
  Colorchrome, Drachen, Delta-X, HASCS II, Archivarius, SAME (a mono game
  that doesn't check). Cheetah's "Error Getting BPB!" (the folder drive
  answers no BIOS Getbpb), Mega Depack's file error after a stray key,
  Ausguck and Petra going back to the desktop: the same in Hatari 2.6.1
  (built on the Mac, `--disk-a`, BMP screenshots: its PNG ones came out
  empty, a libpng header mismatch). The floppy's boot sector runs at
  power-on as in Hatari ("Kein Virus im Bootsektor"). TOSEC's TT titles
  on the TT: TT Wars and STE Wars (Moving Pixels) run their 3D, Devpac
  TT's GenTT and MonTT, TT-Artist's resident part and SMC boot; InShape's
  IS_SHADE printed nothing and kept a busy pointer where Hatari says
  "File open error!": esp32emu's Musashi had no `FMOVE.X FPn,(d8,An,Xn)`
  (its patch 0036, every FPU addressing mode), the same as Hatari since.
  Revenge of the Mutant Camels' TT Megamix image boots to the desktop
  (its boot sector holds raw track bytes: a bad dump), Studio Effet's
  set is marked bad (its resources missing).
  **The Power CDs' party demos** (2026-12-17, the same day): 62 more
  archives from the first CD's DEMOS folders (Silly Venture 97, Fried Bits
  2 and 3, Intercon 96, Agressive 2, NAS 96, 1996, 1997); 18 are graphics
  competition entries (PCX pictures, no program), 44 ran. With the survey
  script's keys (Space, Return, fire) many quit early, as they're meant
  to; run without them (`INPUT=0`) and beside Hatari 2.6.1 (built on the
  Mac) all as there but two. Black Scorpion's Sexy Eyes drew its eyes
  edge-on: esp32emu's DSP core gave the instruction after `ORI #4,OMR`
  the old data map, and the demo reads the sine ROM there (the core now
  switches at once, as Motorola's SIM56000 and Hatari: its eyes round and
  facing front). 6 Sievert hangs on a white screen at the survey's
  timing: its DSP program sets the SSI going (CRB, then PCC) a few
  instructions before it unmasks its interrupts, a frame sync comes in
  between, the underrun's exception vector ($0012) has no handler and
  runs for ever; the 68030 waits for the DSP's first word. That happens
  for about 10 DSP clocks in every 650, so a real Falcon would hang about
  1 start in 50; with another monitor or RAM size here it runs (its logo
  and cube). Hatari never raises the exception vector (an underrun takes
  the plain transmit vector there). Not changed.
  The host's `ST_DSPLOG` logs
  each host port access, word and sound register write, an underrun,
  and at the run's end the DSP's state, vectors and code (`ST_DSPDIS=<P:
  address>` more); `ST_DSPSTOP=<P: address>:<frame>` steps the DSP an
  instruction at a time from that frame and, the first time it is at the
  address, writes its registers and X:, Y:, P: memory to `ST_DSPDUMP`'s
  file (`dsp.dump`), then `ST_DSPTRACE=<n>` instructions one a line
  (registers, SP, the stack's top, LA, LC); `tt_host`'s disassembler is
  a 68030's.
- **The DSP56001** (2026-12-17, `falcon_dsp.c`): esp32emu's `dsp56k`
  (the Indigo's core) as the Falcon wires it: its clock the 68030's
  oscillator, 4 DSP clocks a bus cycle (32 MHz, 16 MIPS at most), run up
  to the 68030's present before every host interface access and at each
  line's end; 32K words of SRAM, P: all of it, X: the upper 16K, Y: the
  lower (each 16K again up the space; Y:$FF00-$FFFF through the bus
  callback, the SRAM there too), cleared at power-on only; the host
  interface at $FFA200-$FFA207 (`dsp56k_host_read/write()`), its HREQ the
  68030's level 6 beside the MFP, acknowledged first with IVR's vector
  (Hatari's); RESET from the YM2149's port A bit 4 (high: held; the YM's
  reset makes it high, so from power-on and the RESET instruction the DSP
  waits until TOS lets it go), the mode pins 1: the real bootstrap ROM
  (the core's, from the data sheet) loads through the host interface. The
  SSI isn't clocked yet (the sound matrix's item). Checked with an AUTO
  probe (`dspprobe.py`, scratch): TOS 4.04's Dsp_ExecBoot booted a DSP
  program through the bootstrap ROM, 16 words through Dsp_DoBlock (polled)
  came back as the program's MPY X0,X0,A and x + 1 (worked out apart:
  all 32 right, negative squares too), a second program through
  Dsp_IOStream (TOS's interrupt handler on the DSP's vector, a word each
  way an interrupt) gave its 8 running sums right; sdltt the same, 100%,
  the emulation 12% of a core.
- **The sound system** (2026-12-17, `falcon_snd.c`, Hatari's crossbar.c
  the reference for the registers' bits): the matrix at $FF8900-$FF8943
  between its sources (DMA play, the DSP's transmit, the external input,
  the ADC) and destinations (the DAC, DMA record, the DSP's receive, the
  external output). Two word clocks, 25.175 MHz and 32 MHz (the rate the
  clock / 256 / (divider + 1): 49170, 32780, ... and 62500, ...; the
  STE's 6258-50066 Hz from $FF8921 when $FF8935 is 0), each a slot per
  16-bit word, 2 x tracks a sample frame; at a slot DMA play reads its word
  (8-bit samples x 256; a mono byte for both of a track's words), the
  DSP's SSI trades its word through `dsp56k_ssi_slot()` (its frame sync at
  the first; the matrix's 16 bits at RX's top, TX's top 16 the line's, as
  a serial line shifts them whatever the word length), the DAC takes its
  source's heard track ($FF8920 bits 5-4), DMA record its source's words
  into RAM (`video_wrote()`), the DSP's receive its source's. Frames end
  with Timer A's event ($FF8900 bits 2-3, SOUNDINT) and SNDINT (GPIP 7,
  bits 0-1: low while the channel runs, high for a moment at a looping
  frame's end: Hatari's measurements of a real Falcon); a running
  channel keeps its repeat bit; a stopped source gives the DAC silence.
  The slots are worked through up to the bus's present at every line's
  end, sound register access and host interface access, the DSP run
  between them (`falcon_snd_advance()`: the DSP never runs past an
  unprocessed slot). The DAC is sampled at the output rate into a ring
  (32768 frames) that audio.c's render side mixes with the YM2149 as the
  codec says: its adder ($FF8937: bit 0 the ADC, bit 1 the matrix), the
  ADC's inputs ($FF8938: the YM where set) and gain ($FF8939, 1.5 dB
  steps, the top at the STE's level), the DAC's attenuation ($FF893A). The
  Microwire isn't there ($FF8922 reads 0; $FF8924 NOTed for 4 bus cycles
  after a write, as Hatari has it). `ST_AUDIO_HZ` is 50066 in `ST_TT`
  builds (the TT's too: the STE's top DMA rate exact, the Falcon's 49170
  Hz unaliased). Since 2026-12-17 (sdltt's TODO item 3): **the
  handshake** from DMA play to the DSP's receive ($FF8932 bits 7-4
  %1000: connected, from DMA play, its handshake bit clear): DMA play
  moves a word only when the DSP's PC4 (SC1 as an output) asks,
  `falcon_dsp.c`'s port C hook, one a slot of DMA play's clock at most,
  into the SSI's receiver alone (esp32emu's `DSP56K_SSI_RX_ONLY`: the
  asynchronous mode's receive clock); at 32 MHz two bits late (the word
  before's low 14 bits and this one's top 2: Hatari's crossbar, which
  NoCrew's MP2 decoders shift back). Checked: NoCrew's MP2 player 0.95
  (the TCE CD) loaded a stereo MP2 made by ffmpeg (440 Hz left, 1000 Hz
  right, 32 kHz) through its file selector by script and played it, 450.8
  and 1024.4 Hz (the song's 32 kHz at the Falcon's 32780 Hz, 2.44% high),
  both clean; without the handshake it was silent. **The ADC** a source on
  its own clock ($FF8930 bits 13-12), running while the DAC, DMA record or
  the external output takes it: the YM2149 in time, a second YM
  synthesised here (psg.c's algorithms, every register write passed on by
  `psg_write()` with its time, stepped to each slot), 3/4 of its sum
  through the ADC's gain and its DC away, as the render side's; the
  microphone's input silence. Checked: DMA record from the ADC caught a
  1000 Hz YM tone (3905, a square of the model's level); the DAC from the
  ADC through the matrix with the adder on the matrix alone played it
  (3902; silent before). Nothing on the DSP's port connector or the
  external input (silence; a source on the external clock no slots).
  Not yet: the handshake from the DSP's transmit to DMA record (PC5 and
  each TX write: the core has no TX-write hook). Checked with AUTO probes
  (`sndprobe.py`, scratch) and the host's `ST_WAV`: 16-bit stereo DMA at
  49170 Hz in loop, 1000 Hz at 15986 (of 16000) left and 2000 Hz at 7972
  (of 8000) right, 1000 crossings a second; the STE's 8-bit mono at
  25033 Hz within 0.6% of the ideal staircase; a DSP program's square
  wave through its SSI (network mode, 16-bit words) to the DAC, 1024.4
  Hz at 10429 (of 10430); the chain DMA play -> the DSP's receive -> a
  program halving each word -> its transmit -> the DAC and DMA record:
  the recorded words play's halved one slot late, 0 of 4088 differing
  (the SSI's one-slot pipeline crosses left and right, as on the chip);
  the YM's bell through the codec at TOS's gain (0.3 of the TT's level:
  the balance against DMA not compared with a real Falcon). sdltt 99-100%
  playing the chain, the emulation 18% of a core.
- **IDE** (2026-12-17, `falcon_ide.c`): two drives (master, slave) on
  images, the drive esp32ami's gayle.c's (from esp32pc's hdc.c) at the
  Falcon's addresses: the data register at $F00000/$F00002 (a long two
  words), the task file at $F00005-$F0001D four bytes apart, alternate
  status and device control at $F00039 (`mem.c`'s slow paths, user mode
  too); recalibrate, read and write sectors and MULTIPLE, verify, seek,
  diagnostics, initialize device parameters, identify, set multiple,
  set features, flush and the power ones; CHS or LBA, the geometry up to
  16 heads and 63 sectors dividing the image. The bus straight, as
  Hatari has it: a word read gives a sector's bytes in order, so an image
  in the order TOS sees its bytes (an ACSI or SCSI one: `ST_NEWHD`'s AHDI
  disks) works there too, and IDENTIFY's words read as their values;
  INTRQ on GPIP 5 with the floppy's and the DMA chip's (`fdc.c`'s
  `fdc_set_ide_irq()`). The port is there only while an image is in
  (TOS 4 takes the bus error for no IDE at once; with the port and no
  drive it waits out its scan, which Hatari avoids the same way). Its
  disks count for booting and the folder drive's letter
  (`acsi_boot_partitions()`; TOS 4 boots from the master alone, since
  2026-12-18: an AHDI disk only on IDE 1 left no driver and no C:, and
  the folder drive had kept C: for it), their free space too (`st_ide_space()`);
  `st_ide_insert()` ... (st.h), the host's `ST_IDE0`/`ST_IDE1`. Checked:
  TOS 4.04 boots from a new 32 MB AHDI 6.061 disk on IDE 0 (AHDI's
  "Doing programmed I/O for IDE", "Unit 0 - ESP32STE IDE DISK IMAGE":
  IDENTIFY's string in order), C: on it to the desktop; the desktop's
  Save Desktop wrote C:\NEWDESK.INF (839 bytes, read back from the image's
  FAT by a script); sdltt the same from its IDE 0 slot.
- **SCSI** (2026-12-17, `tt_scsi.c`'s 5380 and disks, the Falcon's way
  in, Hatari's wiring): with the DMA chip's mode HDC bit (3) set, $FF8604
  reaches the 5380's register in the mode's bits 2-0 (`fdc.c`, under
  `ST_TT`, `falcon_scsi_read/write()`); its DMA moves a data phase through
  the DMA chip's address and sector count, a sector at a time
  (`fdc_dma_to_ram()`/`fdc_dma_from_ram()`, ACSI's), while the mode's bits
  7-6 are 0, set going by the 5380's start registers or the mode's write
  (`falcon_scsi_dma_mode()`); the end of DMA and the 5380's interrupt (a
  phase change, or EOP as its mode asks) on GPIP 5 with the floppy's and
  IDE's (`fdc_set_scsi_irq()`). The DMA chip's address takes all 8 bits of
  its high byte on the 68030 machines (the ST's 6 left the Falcon's 14 MB
  and the TT's 10 out of reach). Checked: TOS 4.04 boots from the AHDI
  6.061 disk on SCSI ID 0 (AHDI's "Unit 0 - EMU TT SCSI disk") to the
  desktop; Save Desktop wrote C:\NEWDESK.INF into the image, its data
  phases through the DMA chip both ways; the TT's own SCSI disk and boot
  as before.
- **The memory timing** (2026-12-17, `mem.c`'s `s_falcon_timing[]`, the
  TT's machinery: Musashi's cache-case times plus each access's extra
  68030 clocks unless a cache has it): fitted to GEMBench 6.31's FALCON30
  set (a real Falcon: TOS 4.04, both caches, the blitter, from ST-RAM, in
  ST Medium), run by script in `tt_host` from the folder drive: ST-RAM 2
  a word and 5 a long, the ROM 7 a long and 2 more for an instruction.
  The blitter: TOS 4 sets $FF8007 bit 2 ($25, then $65), its 16 MHz clock
  (`falcon_blitter_fast()`), and `blitter.c` then charges each access
  `TT_BLIT` half bus cycles (6: 3 of the 8 MHz bus's, the 8 MHz
  blitter's 4 otherwise). Every test but Float Math within 0.93-1.09 of
  the real one (Dialog 0.98, VDI Text 0.99, Graphics 1.09, Window 1.00,
  Integer Division 1.00, RAM 1.00, ROM 0.97, Blitting 1.04, Scroll 1.03,
  Enquire 0.93), the geometric mean 1.000; 1.10 with the bus's arithmetic
  alone and an 8 MHz blitter. `ST_TT_TIMING` takes a seventh value,
  `TT_BLIT`. **Float Math** (left out of the fit): the set's Falcon had
  a 68882 in its socket ("LineF FPU inst.", GEMBench's name for a
  coprocessor on the 68030's interface, as the TT sets have it; the 68060
  set says "Internal FPU"). esp32emu's Musashi ran FPU instructions on
  any 68030 whatever `m68k_set_fpu()` said, so ours had a 68881 by
  accident (1.75 times the real time); since its patch 0032 a stock
  Falcon traps them to TOS 4's line-F handler and GEMBench, finding no
  FPU, leaves the test out ("-----"). With `ST_FALCON_FPU=1` (a 68882 at
  the CPU's 16 MHz) it takes 10.4 s against the set's 7.33: 1.42. The
  real figure is the cached TT's at 32 MHz (7.29), where ours takes 5.2
  s at 32 MHz, twice as fast as at 16 as it should be: the set's FPU
  looks faster than a 16 MHz 68882 (one with its own oscillator, a
  common fit), or that TT's slower; one figure can't tell, so not
  fitted. The other 13 tests are the same with or without it.
  **The Videl's share of the bus** (2026-12-17, sdltt's TODO item 4): on
  each scan line it shows, the Videl reads its line's words from ST-RAM
  (a doubled line read again: it keeps no line), `TT_VIDEL` sixteenths
  of a 16 MHz bus clock each (11); the CPU's ST-RAM accesses on that line
  (their bus cycles and extra clocks) take L / (1 - L) more, L the
  Videl's share of the line (`falcon.c`'s `videl_load`, set as each line
  begins: `st_videl_load`; `mem.c`'s `access_wait()`, the fractions
  carried). Fitted to CoreMark 1.0's Atari port (czietz/coremark's
  release; its wiki's results: a stock Falcon 6.49 in ST High, 5.38 in
  true colour, the monitor not said), run by script (its own shell's
  AUTOEXEC, NEWDESK.INF's autorun and boot mode, the score read off the
  screen against TOS's own 8x8 and 8x16 system fonts): on a VGA monitor
  6.50 and 5.38 (at 8: 6.52 and 5.78; at 12: 6.50 and 5.21; before, the
  Videl free, 6.54 and 6.55); ST High on the SM124 6.44, true colour 320
  x 200 on RGB 6.22, TOS's VGA desktop (640 x 480, 16 colours) 6.06.
  GEMBench's FALCON30 set (ST Medium) with it: RAM Access 1.08 of the
  real time on VGA, 1.03 on RGB (the set's monitor not recorded), the
  rest as before, the geometric mean 1.018 and 1.006; the ST-RAM costs
  left as fitted. The survey's programs again (12 that ran): all running,
  at their own pace (Star Wars' film further behind); the Dutch demo
  quits on Space and now takes the script's key at its slower pace (run
  without keys it plays on, as before). sdltt's Falcon 10% of a core
  headless. Not modelled: the Videl's bursts within a line (its FIFO),
  the blitter's and DMA's share, ROM and I/O accesses while it reads.
  Float Math with the 68882 unchanged by it (10.4 s, 1.42). A 1994 spec
  sheet gives the Falcon's FPU socket 16 MHz, ours; the CT2's author
  found GEMBench's FPU test moving with the RAM's speed (with the
  resolution): the set's figure stays unexplained, not fitted.
- **The Videl** (`falcon.c`): video base (the high and middle bytes clear
  the low one), the counter (moving along the shown lines, as the TT's),
  sync, line offset and width, the ST palette ($0RGB, a byte written to
  both halves, as Hatari has it) and shift mode ($FF8260: writing it sets
  the line width and VMD for the monitor and makes the ST palette the one
  shown), fine scroll, SPSHIFT ($FF8266: 2 colours, true colour, 8
  planes; writing it makes the Falcon palette the one shown), HHC/HHT
  and the rest of the horizontal registers, VFC/VFT and the vertical ones,
  VCO, VMD, the Falcon palette at $FF9800 (256 longs, R G 0 B, 6 bits a
  gun; unused bits 0). The frame takes the registers as it begins and
  draws from them: the size as Hatari works it out (the line width in
  words x 16 / bits a pixel; VDE - VDB in half-lines, halved unless
  interlaced, halved again for doubled lines), no borders; 1, 2, 4 and 8
  interleaved planes (fine scroll moving the bits), 16-bit true colour
  (5-6-5, the front end's own RGB565). The timing: the line rate from HHT
  and the pixel clock (VCO bit 2: 25.175 MHz, else 32 MHz), its divider
  16 in the ST modes on any monitor (VGA's ST Low has HHT $17: 31.47
  kHz; Hatari checks the monitor first and gets 252 kHz there), else by
  VMD's pixel width; the frame's lines from VFT (half-lines), its rate
  rounded to the whole hertz sdlemu paces by (VGA 525 lines at 60 Hz,
  RGB 313 at 50, SM124 71); the VBL 64 cycles into line 0, Timer B's
  event at display enable's end on every scan line shown, as the TT's.
  Line keys as the TT's (`video_window` 1 MB in `ST_TT` builds: true
  colour with overscan). **Colours line by line** (2026-12-17): a
  palette (the ST's or the Falcon's) written during a frame takes
  effect from the next scan line (`falcon_line_start()` at each line
  makes a copy, RGB565, when it changed); a frame keeps up to 64 copies
  and the presenter draws the last finished frame's, a row by the copy
  of its first scan line; palette writes no longer bump the registers'
  change count, a line's key has its copy's checksum instead (the same
  palettes every frame redraw nothing). Within a line: not modelled.
  Checked: Obsession's table and panel (a Timer B handler's palette for
  the panel), `ST_KEYCHECK` over 4000 frames no line missed; the
  survey's other programs the same but Super Bomber Man's random level
  and two fades' phases.
  **FreeMiNT with XaAES** (2026-12-17, sdltt's second list, item 3): the
  1.18.0 release's MINT030.PRG, its system folder (\MINT\1-18-0: XaAES,
  inet4.xdd, the TT's riebltt.xif) and a mint.cnf with `GEM=` on the
  XaAES loader, written into a 32 MB AHDI 6.061 disk (`ST_NEWHD`) with
  mtools (`MTOOLS_SKIP_CHECK=1 MTOOLS_NO_VFAT=1`, the partition at
  `@@8192`): the TT from SCSI 0 and the Falcon from IDE 0 boot through
  AHDI into FreeMiNT, its TCP/IP, XaAES's 68030 kernel module, XaAES's
  screen (no desktop program set up). **The FreeMiNT 1.19 snapshot**
  (2026-12-17, the bootable "tt_falcon_clones" archive from
  atari.joska.no: kernel, XaAES, TeraDesk, TosWin2, bash and MiNT-Net's
  tools in its `sys-root`; the AUTO folder's loader picks MINT030.PRG;
  drivers in the machine's folder, `tt/riebltt.xix` renamed `.xif` to
  load) on the TT from SCSI 0, three faults found: (1) its SCC driver
  (1.18 had none) times the baud rate generator's zero count, 40 of them
  against the 200 Hz clock, to tell an 8.053976 MHz PCLK from 14.7456:
  esp32emu's Z8530 had no zero count and the boot waited forever (it has
  one now: "PCLK is 8.053976 MHz"); (2) a process that had used the FPU
  (ping's statistics) crashed the kernel at its next trap, "invalid
  stack_magic": esp32emu's Musashi read a displacement word for each
  register in `fmovem.l fpcr/fpsr/fpiar,($186,a0)`, the context save's,
  so it stored FPSR 17 KB away and ran on two words late through an unset
  A2, the MMU walk then marking a descriptor at address 0 (Musashi's
  patch 0035); (3) none of ours: with 4 MB of TT-RAM XaAES starts and
  TeraDesk doesn't (Hatari 2.6.1's TT, the same disk: the same screen).
  With 16 MB: XaAES, then TeraDesk's desktop, a double-click opens C:\ in
  its window; bash, ifconfig, route and ping run from mint.cnf (`exec
  u:/bin/bash /root/net.sh`, its output into a file read back with
  mtools); Hatari runs the same script but its TT has no LAN card.
- **Its serial ports through TOS's BIOS** (2026-12-24): TOS 4.04 copies
  a three-entry Bconmap table (device 6 the MFP's USART, 7 SCC B, 8 SCC
  A) and keeps all three only if `$FF8E09`, the Mega STE's and TT's SCU,
  answers ($E02CC8-$E02CEC under a bus error handler); the Falcon has no
  SCU, so the table keeps device 6 alone while the current AUX device is
  7: Bconout(7) and AUX send nothing, Bconin(1) never returns. The Atari
  Compendium (XBIOS, Bconmap) gives every Falcon TOS, 4.00 to 4.04, a bug
  that keeps the BIOS from the extra devices, and Atari's FPATCH2.PRG
  mends it; Hatari 2.6.1's Falcon ends with the same table (size 1,
  current 7, its RAM at VBL 1500). Device 6, the MFP's USART (whose pins a
  real Falcon leaves unconnected; sdltt gives the Falcon no Modem 1 port),
  sends "Hi" and reads "ok" through the BIOS (the scratch `mfp_test.c`).
  Programs that drive the SCC themselves (HSMODEM's, FreeMiNT's drivers)
  aren't touched by it. It had been an open item ("sent nothing through
  Bconout(7), stalled in Bconout(6)").
- **What TOS 4 does that mattered**: (1) its 4-colour modes go through
  $FF8260 = 1 (the ST palette), its ST High through SPSHIFT $400 (the
  Falcon palette), ST Low and Medium through $FF8260; (2) its Setscreen
  copies the PAL bit from the current mode, whatever a program asks for,
  so a zeroed NVRAM (video mode 0) made every RGB mode 60 Hz: `tt_rtc.c`
  gives a Falcon's NVRAM a European machine's boot mode at power-on (VGA
  $003A, 640 x 480 in 16 colours; RGB and TV $012A, 640 x 400 interlaced:
  Hatari's defaults), the front end keeps it after; (3) its GEMDOS keeps
  a process's default drive as a word at basepage + $38 (its Dgetdrv),
  not in the documented byte at $37, and its Pexec copies that: the folder
  drive's boot drive went unseen and the AUTO folder never ran
  (`gemdos.c`'s `current_drive()` and `native_install()` read and set the
  word for TOS 4, under `ST_TT`); (4) the STE's XBIOS year patch matches
  TOS 4.04's code and its ROM CRC check then warned "BAD ROM CRC IN CHIP
  E": the IKBD clock patches are left out on the Falcon (its clock is the
  RTC), the ROM copy untouched. With a blank NVRAM and no NEWDESK.INF,
  GEM starts its desktop in ST Low after the boot's 640 x 480 (Hatari
  2.6.1's Falcon does the same, the same Videl values). The boot waits on
  TOS's own: its ROM CRC, a SCSI bus reset's settling, three restores
  with no drive selected (a drive B probe; the WD1772 gives up after 255
  steps, 1.5 s each, as a real one does).
- Checked (tt_host: `ST_MODEL=falcon`, `ST_FALCON_MON=vga|rgb|tv|mono`,
  `ST_VMODE=<hex>` the NVRAM's boot mode): TOS 4.04 and 4.02 to the
  desktop with 4 and 14 MB (14,504,028 bytes free), the folder drive C:
  and its AUTO folder; an AUTO probe (`vmodeprobe.py`, scratch) going
  through Setscreen(..., 3, mode) with a pattern and a palette of its own:
  12 VGA modes (640 x 480 in 2, 4, 16, 256 colours, 320 x 480 in 16, 256
  and true colour, 640 x 240, 320 x 240 true colour, ST Low, Medium,
  High) and 13 RGB ones (640 x 200 and 400 interlaced in 16, 320 x 200 in
  16, 256 and true colour, 640 x 200 true colour, 320 x 400 true colour,
  768 x 240 and 384 x 240 true colour with overscan, 640 x 200 in 256 and
  2, ST Low and Medium) every pixel as the mode word alone says (a checker
  of its own, not our registers' arithmetic), 60 Hz on VGA and 50 Hz on
  RGB; `ST_KEYCHECK` through both runs: no missed line; the SM124
  desktop 640 x 400 at 71 Hz as Hatari's; sdltt headless 100%, 59.8
  frames a second, the emulation 13% of a core.

### The emulator core (`components/atari_st`)

- RAM/ROM stored with each 16-bit word in host order (byte n at index n^1).
- `st.c` frame loop: per scanline run CPU cycles, Timer B, MFP, ACIA, FDC,
  audio. GLUE interrupts, bus errors, halt handling, `st_ram_free()`.
  Timer B's event comes 24 cycles after the line's display enable falls
  (a handler from cycle 456 of a 50 Hz line, `tools/tbprobe.py`, as
  Hatari): `run_line()` stops the CPU there (400, 404 or 488 with the
  right border open, as the GLUE decided by then) and raises the event;
  until 2026-11-30 it came at the line's end, ~110 cycles late (Life's a
  Bitch's bottom border never opened), then 20 cycles after (the probe
  had measured a frame begun at 60 Hz). Monochrome lines: at their end.
  With the bottom border open (50 Hz) lines 308 and 309 have their event
  at 400 like the rest though 308's fetch stops at cycle 312 and 309
  fetches nothing (`video_line_fetches()`, `video_de_end()`; Hatari
  counts 263-309 there): Mindbomb's menu restarts Timer B at line 309 and
  waits for its next count to open the next frame's top border; without
  309's event it waited to line 63, its chain drifted 113 lines a frame
  and its scroller in the bottom border never showed (2026-12-01).
  Where the 68000 is in the line (its instruction, its access, its
  write) is `buspos.c`'s, from Musashi's state read directly; bus time
  since power-on is `st.line_bus` plus that (`st_bus_now()`).
  **The MFP's timers** (2026-11-30, `mfp.c`) count in bus time: brought
  up to the access's cycle before every register access (a running
  timer's data register read mid-line is its count then), to each line's
  end, and to the next underflow whose interrupt is enabled (IER and
  IMR): `run_to()` runs the 68000 only to 7 cycles after it, on the
  4-cycle grid (`mfp_next_event()`), so the 68000 takes it at the
  instruction boundary a real one would (Hatari: the interrupt seen 4
  cycles after the count runs out, after the first instruction ending
  then; ours runs out an MFP clock sooner. 8 until 2026-12-01: over a
  keyboard ACIA poll the interrupt came an instruction late for 2 of the
  E clock's 5 phases, TODO 13). A timer counts its MFP clocks
  (2457600 Hz against the 8021247 Hz bus) from its start, the first
  counted with the write. `tools/mfpprobe.py`: 32 rows of reads and 14
  interrupts, all Hatari's. Timer B's event count steps at a line event
  (display enable's end + 24); an MFP read whose data comes then or after
  (the access's start + 8: 4, and the MFP's 4 waits) sees it stepped,
  though its instruction began before (`st_timer_b_due()`; before
  2026-12-01 such a poll left a pass late for 2 of its 6 phases:
  `tools/tbprobe.py poll`). Cheap on the P4: the next event is kept until
  an underflow or a write to a timer, IER or IMR changes it; MFP clocks
  are counted in 32 bits (a line between syncs at most; the division by
  the clock a multiplication); such a write ends the 68000's slice only
  when the next event now comes before its planned end. First written
  with 64-bit divisions (software on the P4) every slice, Swedish New Year
  II's core 1 went from 74% to 88%. Until then they counted at line ends: a read
  up to a line stale, an interrupt up to a line late (The Overscan Demos'
  calibration read Timer B 11 counts off and its full screen never
  synced).
  **VBL** comes 64 cycles into line 0 (`VBL_DELAY`: its handler, the
  68000 stopped, from cycle 124 as Hatari's, `tools/vblprobe.py`; HBL's at
  a line's start, from 56-60). Until 2026-11-30 at the line's start:
  Phaleon's VBL handler opened the top border 64 cycles early, missed it,
  ran into the next frame and starved its main program (it now goes
  through its text screens as in Hatari).
  **HBL** is requested at each line's start and stays requested, masked,
  to the line's end (the next line's request is the same flip-flop). The
  GLUE clears it in the acknowledge, 20 cycles into the exception
  (`HBL_ACK`): an HBL taken in a line's last 20 cycles clears the next
  line's request as well (`st.hbl_acked_next`; `tools/lenprobe.py
  hblwin50s`, as Hatari has it, 2026-12-01). Sleepwalker's Timer B
  handler waits for two HBLs with two STOPs from line 31's end and opens
  the top border after the second: when its first STOP came at cycle
  500-504 here, line 32's HBL woke the second at once and the border
  write fell at line 33's cycle 24 instead of 440, the border shut (1
  frame in 5), its bottom border's scroller never there. A STOP that
  lowers the mask under a pending interrupt takes it once STOP is done,
  its time counted (Musashi, esp32emu, 2026-12-01: taken inside STOP
  its time was dropped, and a line's pending HBL came at the next line's
  cycle 0).
  **A line's length** (2026-11-30, `video_line_length()`): 508 cycles
  when it's 60 Hz at both its cycles 44 and 48, else 512, whatever the
  frame (a 60 Hz frame switched to 50 Hz has lines of 512 from there, a
  50 Hz frame switched to 60 lines of 508; an 8-cycle pulse changes none);
  the frame's count of lines follows the frequency as it begins. Set as
  each line begins and again by a $FF820A write up to cycle 48
  (`st_line_length()`, which ends the 68000's slice, planned to the old
  end); the audio's clock is `st.line_bus`, lines of any length.
  `tools/lenprobe.py`: every pass of its 186 tests where Hatari has it.
  Until then a frame's lines were one length: Syntax Terror's loader
  writes 50 Hz at line 5 of a US TOS's 60 Hz frame and decodes its key
  from the video counter on 508-cycle lines (Hatari 512), and failed.
- **CPU speed** (`st_set_cpu_speed()`, 1/256 of 8 MHz): the 68000 runs
  `cpu_line_cycles` (`line_cycles` x speed) per scanline, everything else
  keeps bus time (`line_cycles`, 8 MHz). The three places that read the
  position within a line (video counter, audio clock) go through
  `st_bus_cycle_in_line()`; the blitter's bus time is charged x speed, the
  I/O and interrupt waits too (`st_cpu_wait()`). At 256 all of it is the
  plain arithmetic.
  The model sets it since 2026-12-16 (the user's call: no CPU row; the ST
  and the STE 8 MHz, the Mega STE 16 MHz): the Mega STE's $FF8E21 (bit 1
  16 MHz, 16 MHz with the cache from power-on), `st_want_cpu_speed()` from
  the next line, up to the config's `max_cpu_speed`. Until then a CPU row
  (8 or 16 MHz, live, the console's `C`), and before 2026-11-17 a third
  choice, Fastest (as fast as the frames still came in time).
  **16 MHz on the Tab5 only** (`SETTINGS_16MHZ`, `settings.h`): the
  MaTouch's Mega STE runs at 8 MHz (`max_cpu_speed`). It has no time to
  spare: 16 MHz ran at ~45% of real time (6.7 vs 7.2 MHz worth of 68000
  work per second, for half-speed timers, sound and input).
- **The 68000's timing** (2026-11-29, TODO 4), as Hatari's cycle-exact
  68000 has it, measured with `tools/cpuprobe.py` (Testing): every
  instruction a whole number of 4-cycle bus slots (the video takes the
  other half of each: DBRA 12, EXG 8, LSL.L #1 12, MULU 40/72; Musashi's
  `CONFIG_M68K_BUS_SLOTS`, the remaining cycles rounded down after each
  instruction); 4 more for LEA/PEA with an index and MOVE with an index on
  both sides, whose two internal 2-cycle gaps are each padded
  (`slot_gaps()` in `st.c`, on the table copy: `st_init()` makes one when
  the caller gives none; then `m68k_cycles_changed()`, so Musashi's packed
  table on the MaTouch has them: without it 9 of the 45 Pasti titles'
  pictures moved); an index's one gap padded in the table too (the
  same alone, but a wait after it adds to the padded time: `move.l
  (d8,An,Xn),(An)` to the YM 32, 2026-11-30); ADDQ.W #n,An 8 (the fork's
  table had 4, SUBQ 8: fixed in esp32emu's `m68k_in.c` for every 68000,
  2026-11-30); ADD, SUB, AND and OR with an immediate source
  to a data register in byte and word size 8, ADDA/SUBA.W #imm 12
  (Musashi's generator gave every size the long forms' 2 more, so
  `add.w #1,d1` took 12 in slots and `adda.w #2,a1` 16: fixed in
  esp32emu's `m68kmake.c`, 2026-11-30, for every machine); DIVU/DIVS at their real, data-dependent time
  (`CONFIG_M68K_DIVIDE_TIMING`: 0/$FFFF 136, 100000/7 120 on the ST, not
  the table's 140/158); the MFP and $FF8604 (the floppy/hard disk
  register) 4 more an access, the YM2149 1 (the instruction then rounded
  to its slots: 4 more an instruction, `move.l` 16, `movep.l` 28, where 4
  an access made ULM's music players' lines 16 cycles long; until
  2026-11-30) (CLR, Scc and MOVE from SR to I/O read it
  first, as a 68000 does and Musashi doesn't: that wait and the read's
  side effects too, `mem.c`; The Overscan Demos' `clr.b $fffa1b.w` was 4
  cycles short), the ACIAs 6 and then the E clock's next
  edge (`io.c`'s `st_io_wait()`, from `mem.c`'s I/O paths; the E clock's
  phase is `st.e_phase`, a line's start, bus time / 10, 8 at power-on as
  Hatari's: `tools/acprobe.py`); the interrupt
  acknowledge: the MFP's 12 more (56 an interrupt; Musashi charged 4
  through a user vector, see Lessons), HBL's and VBL's 10 then E's edge,
  rounded up to the 4-cycle grid (56, 60 or 64; not rounded until
  2026-12-01). A bus error's group 0 frame as a 68000 stacks it: the
  status word with the instruction register's upper 11 bits, the access
  address with the top byte its 24-bit bus leaves off
  (`CONFIG_M68K_FAULT_ADDRESS`: each data access notes its whole
  address), MOVE's flags already set by a faulting write (Musashi set
  them after it); a trapping instruction (TRAP, TRAPV, CHK, a divide by
  zero) keeps its trace exception, taken after the trap's (all
  2026-11-30, esp32emu: ULM's protection checksums the frames, European
  Demos traces through traps). The host build sets the three Musashi
  options in its Makefile (`-DM68K_BUS_SLOTS -DM68K_DIVIDE_TIMING
  -DM68K_FAULT_ADDRESS`; `make clean` after changing them), the boards in
  `sdkconfig.defaults`. Before it the 68000
  ran ~20% fast on typical code (Highly Side's parts 248 frames apart
  instead of Hatari's 309, now 305-310). **Pairing** (2026-12-01,
  Musashi's `M68K_BUS_SLOTS`): only bus accesses keep to the slots, so an
  instruction ending with an odd 2-cycle internal step (EXG, CMP.L, a
  register's shift, MULU, ADD.L to a register, BTST, Scc Dn) and one
  starting with one (a taken branch or DBcc, BSR, an index or
  predecrement operand read first, JMP/JSR through a displacement) take 4
  cycles less than both rounded: `cmpa.l a2,a3` + a taken `bne` 16, not
  20 (Mindbomb's decoder XORs code with the video counter read once a
  pass: 100 cycles a pass against Hatari's 96, then an address error). Not
  ANDI.L, CHK or DIVU/DIVS, whose last step is the prefetch.
  `slot_gaps()` puts such a start's wait in the table for every
  instruction that has one (`add.l -(a0),d1` 20 alone, its two halves of
  a slot at both ends; 16 when it pairs with itself). With it: ADD, SUB,
  AND, OR.L and ADDA/SUBA.L from a register 8 (Musashi's table had 6,
  which the rounding hid), BCHG/BSET on a data register 6 for a bit in
  the low word (BCLR 8, the immediate forms 2 more), and the trace
  exception 36 in slots (its handler read the counter 4 cycles early).
  `tools/cpuprobe.py KIND=pairs` and `pairs2`: 66 pairs and controls, all
  Hatari's; the other probes as before (`ioprobe.py`'s sweep 1362 of
  1372: one more of the values that move). The survey's 51 titles
  without input: 15 the same at every picture, the rest animations' and
  loads' phases; Transbeauce 2's waves now whole as Hatari's; The
  Overscan Demos' sheared frames 10.7% (11.0% before). Tab5 (TOS 1.62,
  1 MB): the board pass's 13 titles and Mindbomb at 100% median, core 1
  up to 83% (Swedish New Year II); Mindbomb's intro, loading screen and
  menu at Hatari's frames. A board pass needs ACSI 0's AHDI image ejected:
  with it TOS boots from C: and a floppy's AUTO folder never runs (Again,
  Dungeon Master and Enchanted Land showed the desktop).
- `mem.c` memory map, `io.c` I/O map (unmapped I/O raises bus errors; TOS
  probes hardware that way; which addresses answer and which fault as
  Hatari's STE has them, `tools/ioprobe.py`'s sweep 1363 of 1372, the rest
  values that move: the MMU's block $FF8000-$FF800F answers, $FF8001 the
  configuration, the rest $FF (Utopos reads the Falcon's $FF8007 and
  stopped on the bus error); the video block's $FF8210-$FF823F and from
  $FF8280 fault, its unused bytes ($FF820B, $FF8261-$FF827F) read 0;
  $FF9000-1, $FF9200-$FF9203 and the odd $FF9211-$FF9217 read $FF, the
  rest of $FF92xx faults; byte reads of $FF8600-$FF8607, $FF9200 and the
  MFP's even bytes fault; $FFFC08-$FFFDFF read $FF; unused sound and
  blitter bytes $FF; all 2026-11-30), our folder drive's cartridge
  ($FA0000) reads $FF to a program in RAM (TOS and the cartridge's own
  code see it: European Demos reads the cartridge port, empty on its
  STE),
  `mfp.c` (above), `acia.c` (IKBD, clock from `time()`; its input queue is fed by several
  tasks, Bluetooth, USB, the Tab5 Keyboard, the touchpad, the console:
  under a lock; the relative mouse's motion summed and sent when the
  line is free, since 2026-12-18: the TT's "The mouse from a fast host"),
  `video.c` (multisync: the monitor follows the mode; below), `blitter.c`
  (below),
  `psg.c` + `audio.c` (YM and DMA sound, rendered on another task; the
  Microwire's transfer takes 16 µs from the data register's write, a bit
  a microsecond: meanwhile the data register reads shifted left, zeros
  in, and 0 once done, the mask rotated left, itself again once done:
  programs wait for the mask to move, then to come back; until
  2026-11-30 it was done at once and Paradox's Again waited forever;
  `tools/mwprobe.py`, as Hatari. DMA sound's end of a frame clocks Timer
  A, and in repeat mode "sound active" drops for a moment: a pulse on
  GPIP 7 (with the monitor's bit), as Hatari has it; until 2026-12-01
  only its end showed there, and Grotesque, whose music sequencer runs
  from the GPIP 7 interrupt, stayed black after its first part),
  `fdc.c` (WD1772 + DMA, timed commands, write track for formatting,
  disk-change via the write-protect sensor; fast, real or auto timing,
  see Testing, "Floppy timing"; a track's ID fields searched in the order
  they pass the head, by the datasheet: the track and sector registers
  compared, an ID with a wrong CRC sets CRC and the search goes on, as it
  does past an ID whose data mark doesn't come, five index pulses; an ID
  still found by a search that begins in the 12 zeros before its $A1
  syncs (Kick Off 2's sectors lie 584 bytes apart, 10 bytes between one's
  CRC and the next one's zeros: TOS, reading them one by one, waited a
  turn for each, its title 750 frames late, until 2026-12-01); a data
  CRC error ends even a multiple read, a deleted mark sets status bit 5;
  read address the next ID, read track the image's picture of the track
  or one made from the IDs. A command written while the motor spins up
  replaces the one there and starts at once, as Hatari has it: Oids
  checks its disk so, and TOS's next seek was lost while the first spun
  up for a second. A drive without a disk gives no index pulses, so a
  program's own command (real timing's) that has to spin the motor up
  there never ends, until Force Interrupt or another command (Projectyle
  restores drive B and takes the time-out as "no drive B"; ours ended at
  once and it later read drive B: "DISK READ ERROR!"); TOS's still fail
  at once. A read whose DMA sector count runs out sets no Lost Data: the
  DMA still takes the controller's bytes, they just don't reach RAM
  (Super Hang-On reads one sector by a multiple read, stops it, checks
  status bits 1-3: ours had bit 2 and it retried forever; Hatari's
  status has none). Type I commands step as the datasheet's flow does:
  restore puts $FF in the track register and 0 in the data register,
  restore and seek step until they're equal, and a step out with the head
  at track 0 (TR00) sets the track register to 0 and steps no more (TOS,
  seeking from where it last left the head, TR 79, to track 2 while a
  program's own commands had put the head at 2, used to end with TR 2
  over track 0 and fail the verify: Time Bandit; now TR 0 and the verify
  passes, as on Hatari). A Pasti image always at a real drive's speed; its
  sectors' and tracks' bytes reach the DMA and RAM 16 at a time as they
  come, at the sector's recorded read time or timing values (Macrodos,
  Speedlock), the DMA address and sector count moving with them: loaders
  stop a read by Force Interrupt once the address reaches where they want
  (Turrican, Copylock's read track a few blocks in). Its read track starts
  at the index after the spin-up's 6th, the datasheet's wait for one),
  `floppy.c` (images, and the tracks the controller sees: an .ST's
  sectors where TOS formats them, 614 bytes apart after a 60-byte gap; a
  Pasti image's as recorded),
  `acsi.c` (ACSI hard disk images behind the same DMA chip and GPIP 5),
  `gemdos.c` (C: drive), `tos_patch.c`.
- **The 68000's prefetch** (2026-12-01, `CONFIG_M68K_PREFETCH`, the host
  build's `-DM68K_PREFETCH`; esp32emu's Musashi README): two words queued,
  as the 68000's IRD and IRC hold them when an instruction begins, so an
  instruction runs the words that were there before the one ahead of it
  wrote: the next opcode (Turrican's loader NOPs the BRA after its
  `move.w d0,(a0)`, and only an emulator then decrypts its next stage into
  garbage), even its second word (a read-modify-write prefetches before it
  writes: Toki's boot code rewrites the displacement of the DBcc after
  its `add.l`; with one word queued it looped elsewhere and crashed);
  a MOVE writes before its last prefetch (to -(An) after). With it and a
  Pasti read track's bytes as they come (the same build, not told apart)
  Copylock's trace decoder (Rick Dangerous), Stunt Car Racer, Subbuteo,
  Batman The Movie, Chase HQ, Colorado, Damocles, Lemmings and Manix came
  to run as in Hatari. Off until then: the 50 and 60 Hz surveys the same
  with it but Alien Thing's intro (its animation's phase), the probes the
  same. Its cost: fetched at once (the two words after every branch's
  target) and inlined in every handler, 11% of the host's time and on the
  Tab5 core 1 45% -> 57% on the TOS 2.06 desktop (Grotesque 28-48% ->
  38-54%); lazy since (a queued word read when taken, or just before a
  write over it), 1-3% on the host, on the Tab5 the desktop's core 1
  51-52%, Grotesque's 33-51% (98-102% speed throughout; Kick Off 2, Toki
  and Rick Dangerous as on the host). On the MaTouch (2026-12-01,
  speaker-on builds with and without it, the console on the UART; core 1
  flat out there) the TOS 2.06 desktop in high resolution at 71 Hz runs
  49-51% with it, 59-61% without; TOS 2.06's boot at 50 Hz 38% against
  40-42%. Its profiles (8000 samples each) have the same shares: the cost
  is spread over the whole core (per frame `m68k_execute` +11%,
  `slow_read16` +8%, the write and read functions out of line now 3.6%),
  the opcode handlers 207 KB instead of 181 KB. The MaTouch's
  `build/sdkconfig` was older than `sdkconfig.defaults` (the prefetch
  and the speaker off): both on there since 2026-12-01, as the defaults
  have them.
- **The picture** (`video.c`): the frame's base, mode, line offset and
  STE fine scroll (`$FF8265`) latched as the frame begins (written in a
  VBL handler: the next frame, all four alike); the mode the one most of
  the last frame's display lines had in their middle (cycle 200: away
  from a demo's few cycles of high resolution around a line's start and
  end), and on a multisync monitor (the boards' `any_resolution`) the
  monitor follows it as a frame begins. A reset (the RESET
  instruction's too) leaves the sync at 60 Hz and the mode at low (or
  high on a monochrome monitor): TOS writes 50 Hz only when its header's
  os_conf says PAL, so a US TOS runs at 60 Hz, as a real one and Hatari
  (until 2026-11-30 the reset gave 50 Hz). **The Video row** (2026-12-01,
  TODO 9, `st_config_t.start_hz`, `tos_patch_start_hz()`): os_conf's PAL
  bit set (50 Hz, the default: a European STE, which most demos and many
  games expect) or cleared (60 Hz, a US STE) in the working copy of the
  ROM; programs that read os_conf through _sysbase see the same. Both
  images the boards flash are US ones. The host's `ST_PAL=1`/`0`, unset
  as the image (the survey's Hatari references run the US TOS); the web
  page's ROM row says which. Turrican II's crack intro, Froggies Over the
  Fence's menu and Decade Demo's intro run at 50 Hz (Open items; Decade
  Demo: TODO 14, 2026-12-01, against Hatari's debugger screenshots, its
  recording having stopped as the picture's size changed: at 50 Hz its
  intro the same pixel for pixel, 106 frames later there (Hatari's boot),
  no frame black in 1601; at 60 Hz black in both. The frame-by-frame
  black of the note before came with d804ae4, 2026-11-30, and went with
  the next morning's commits; Tab5 100-102%), on the
  host and the Tab5 (100%; the setup screen's fifth row, the ROM row
  "starts at 50 Hz (PAL)" with no `video` key in NVS yet); GEMBench 99%
  either way. Hatari's survey with the same patched TOS
  (`hatari-pal50`): the rest phases; Grotesque (DMA sound's GPIP 7 pulse,
  then the blitter's source reads) and Sleepwalker (the HBL acknowledge)
  since too (TODO 10, 2026-12-01).
  `$FF8260` reads the mode with
  its other bits 0, `$FF820A` the sync with them 1, as Hatari has them. With fine scroll the
  shifter reads one 16-pixel group more a line (8 bytes in low
  resolution, 4 in medium, 2 in high; programs take those words off the
  line offset) and each plane's word moves left, the next group's bits
  coming in (until 2026-11-28 fine scroll was stored and not shown: STE
  hardware scrolling sheared). **Colours within a line** (2026-11-30):
  a palette write's change shows from cycle (its bus cycle - 19) of the
  line, in the borders and the display alike: picture pixel x = cycle -
  27 with the borders, - 75 without at 50 Hz (`tools/palprobe.py`, every
  pixel Hatari's). A write's bus cycle (`st_write_cycle_in_line()`): the
  instruction's start, then 4 cycles for each extension word before it,
  each source read of a MOVE (two for a long), a read-modify-write's
  reads and prefetch (CLR, ADD, ...: `clr.w (a5)` +8), a MOVE to -(An)'s
  prefetch (it comes before the writes there: `move.l d1,-(a3)` +4 and
  +8, the low word first, as Musashi writes it; until 2026-12-01 both 4
  pixels early), and each word the instruction wrote before (`move.l
  (a3),(a4)`: +8 and +12; `movem.l d1/d3,(a4)`: +4, +8, ...). Every palette word comes through it, a
  write that changes nothing too: the next word's place counts it (a
  Spectrum 512 viewer's `move.l` whose high word changed nothing put its
  low word's colour 4 pixels early). Each line's record (from line 34)
  keeps the palette as its picture begins and its changes after (128 at
  most, 145 KB of PSRAM on the boards); the line's end records them
  (`colours_end()`), changes before the picture's left edge folded into
  its palette, those past its right edge left to the next line's. The
  presenter draws a line with changes as palette indices first, then
  each pixel's colour as the palette was there. Spectrum 512 pictures
  show exactly as their format says (`tools/spcref.py`); Ooh Crikey Wot
  a Scorcher's title too. Until then a line had one palette, taken at
  Timer B's event (raster colours right, colour bars and Spectrum 512
  pictures wrong); before that, lines were drawn with the palette of the
  moment the presenter looked (3D Scroller's text was invisible,
  Sleepwalker's intro magenta, Revenge of the Mutant Camels' horizon
  flat).
  **The video counter** ($FF8205/07/09, 2026-11-30): the MMU fetches a
  word every 4 cycles while display enable is on (from cycle 56 of a
  50 Hz line, 52 at 60 Hz, 0 in monochrome; 320 cycles, 160 in
  monochrome; with fine scroll the extra group first, 16 cycles earlier
  in low resolution), counted from the bus cycle the access is in
  (`st_access_cycle_in_line()`: the instruction's start plus 4 cycles an
  extension word fetched before the operand, from the PC; a read in
  display enable's first 4 cycles sees no word yet). Outside it the
  counter stands: at the line's start before, the next line's (the line
  offset added) after, the frame's base in the top border, past the
  last line in the bottom one. Demos sync to it (`lsl` by the low byte)
  and loaders decode with it: `tools/vcprobe.py`'s records and ULM's
  loader's 384 reads are Hatari's. Until then a line's 160 bytes were
  spread over all 512 cycles. The STE's counter is writable too
  (2026-12-01): a byte written there moves the counter, and the line's
  first fetch with it, so the line's fetch goes on and the next line
  follows from the new place (a write in mid-fetch shows that whole line
  from there; not compared with Hatari). Until then writes were ignored:
  Just Musix 2 and Paradox's Again set the counter in their VBL handlers,
  not the base, and showed other memory (both now as Hatari's, on the
  host and the Tab5 at 100%). In a 60 Hz frame, a line begun
  at 60 Hz (fetching from 52) and set to 50 Hz by its cycle 364 counts
  from 56 as Hatari has it: its counter 2 bytes less from the write on,
  160 bytes (`vcprobe.py KIND=w50c`; not in a 50 Hz frame, `vbprobe.py`'s
  step and ovprobe's start60 keep 52 there).
  **The GLUE and the borders** (2026-11-30, `video.c`): display enable is
  decided line by line from the sync and mode registers as written up to
  a few fixed cycles (a write counts from its access's cycle; the writes
  of a line kept with their cycles): high resolution at -20 (the line
  before's) blanks the line; at -8, -4 and 0 opens the left border (-4
  and 0: from cycle 4, 26 bytes more; -4 alone 8, -8 alone 16, 0 alone
  52); high resolution at 20 blanks it; 60 Hz at 28 starts it at 52; not
  50 Hz low/medium at 32 blanks it; high resolution at 156 ends it at
  164, 60 Hz at 364 at 372, 50 Hz at 368 at 376, else at 464 (the right
  border open, 44 bytes more): a demo's fullscreen line, 230 bytes.
  Vertically, at cycle 492 of a line for the next (488 until 2026-12-24:
  `vbprobe.py fine4`'s 4-cycle steps, Hatari's STE's and ST's alike; the
  8-cycle sweeps hadn't told them apart), by the frequency then:
  60 Hz at line 33 starts the display at 34 (a 50 Hz frame's top border
  open), else it starts at 63 (a 50 Hz frame's only if 50 Hz at 62: none
  that frame otherwise); 60 Hz at line 233 ends it there (a 50 Hz frame's
  too), 50 Hz at 262 a 50 Hz frame's; else (the bottom border open) it
  goes on to line 308, 258 in a 60 Hz frame, whose fetch stops at cycle
  312; the counter takes the screen's base again at line 310, 260 in a
  60 Hz frame (2026-11-30 for the 60 Hz frames' cases, `vbprobe.py v60`
  and `mid50`). Each line's first fetch and display
  enable are kept (from line 34) and the picture drawn from them; a frame
  that opened a border is shown with them, 416 x 276 (cycles 8 to 424,
  lines 34 to 309, as Hatari shows them; `main.c` gives it the panel's
  height). `tools/ovprobe.py` and `tools/vbprobe.py` against Hatari (all
  their sweeps the same but two cases noted under Testing). Enchanted
  Land's border calibration passes (its Thalion logo); Transbeauce 2,
  Turrican II's and Vroom's crack intros, Life's a Bitch's bottom
  scroller, Swedish New Year II's logo show as in Hatari.
  **Line keys** (esp32emu's `line_key`): writes into the displayed frame's
  screen memory counted per 512 bytes (`video_wrote()` after every RAM
  store: the CPU's, the blitter's, DMA's and the C: drive's; outside that
  memory one compare), a line's key their sum with its colours' changes
  and the frame's geometry changes; the signature the sum of all (it
  hashed the 32 KB screen every 40 ms). A new way into RAM must call
  `video_wrote()`; `ST_KEYCHECK` finds a missed one.
- **Blitter** (`blitter.c`): a blit's data is done whole when BUSY is
  set, its time charged to the 68000, 4 cycles a bus access. HOG mode: all
  at once. The shared mode (TOS's VDI: 158000 of a GEMBench run's 250000
  blits; the games seen use HOG) takes turns on the bus, 64 accesses each
  (2026-11-29, as Hatari has it, `tools/blitprobe.py`): BUSY stays set
  while its time runs; after each of the blitter's turns the 68000's,
  until 64 of its accesses (mem.c's fast paths off meanwhile, so the slow
  ones count each, `st_count_accesses()`; a jump's prefetch refill one
  more, Musashi reading only the opcode) or its write of BUSY (TOS waits
  with `tas (a5) / nop / bmi`: the bus straight back); a 68000 that makes
  no access for two line ends gives the bus back too (STOP). A Y count
  written while the time runs is a new blit. Without
  smudge or NFSR (GEM's, and games' clears and sprites) a loop per logic
  op does the words (the halftone word the line's, HOP a mask): Genocide's
  blits (67% clears, then OR and AND sprites with a skew) cost core 1 3-5
  points less on the Tab5 (30% -> 27% at 8 MHz, 41% -> 36% at 16 MHz), the
  host 20% less time. `host/blit_test.c` runs random blits both ways.
  The source is read, and its address moves on, only when the logic op
  uses it (not 0, 5, 10, 15) and the HOP does (2 or 3, or 1 with smudge),
  as in Hatari's `blitter.c`; the destination when the op uses it or the
  word's end mask isn't $FFFF. Until 2026-12-01 a clear with HOP 2 read
  its source: Grotesque unpacks its pictures in runs, its source address
  running on from blit to blit (copy n words, clear m, copy the next), and
  its titles and vector parts came out as streaks (the XOR fill down the
  columns ran through them); Massacre's credit texts were missing and
  Alien Thing's small sprites (the survey's three that changed, each
  toward Hatari).
- **TOS patches** (`tos_patch.c`, on the RAM copy, each checked against the
  expected bytes first): all resolutions in Set Preferences (TOS 1.62 and
  2.06, with an AES routine using native opcodes to report and adjust the
  resolution), no ACSI boot scan (1.62: when C: is present and no hard disk
  image is in), no hard disk spin-up wait (2.06: with C: or an image; it
  waits until 80 s after power-on whatever is on the bus), both applied or
  undone at each reset (`tos_patch_hd()`), but only where the ROM came
  with the original code: TOSEC's TOS 2.06 RU already waits 0 (`move.l
  #0,d7`, the patch's own bytes), and undoing the patch there (no C:, no
  image) put in an 80 s wait it never had; it logs "TOS came so already"
  now (2026-12-01; the silence of an already-applied patch had passed for
  one that didn't find its bytes). No ROM CRC check (2.06: the patched
  copy failed it).
- **C: drive** (`gemdos.c`): a cartridge at `$FA0000` (init with ca_init bit
  3; its program EMUDRIVE.TOS, as TOS's Cartridge window lists it: 0 bytes,
  ca_run only returns; STEHOST.TOS until 2026-12-16) installs a GEMDOS trap hook; native calls are illegal opcodes
  `$000A`-`$000E` honoured only inside the cartridge. Files map to the SD
  card with 8.3 names. Programs start with TOS's help: Pexec 5 (basepage) +
  native load/relocate, then the caller's own call is rewritten into
  Pexec 6 and handed to TOS (see the lessons). A disk in A: at power-on
  makes A: the boot drive instead of C:. When a hard disk image boots (its
  root sector's words add up to $1234, as TOS checks), its driver takes C:
  onward: the folder's drive is the letter after the partitions counted in
  the images (`acsi_boot_partitions()`: AHDI's and ICD's GEM/BGM entries and
  XGM chains, else a DOS MBR's FAT partitions) and isn't the boot drive
  (`st_hd_drive()`). The running program's basepage comes through the OS
  header's p_run ($28), which TOS 1.00's header hasn't (code there): its
  pointer is at $602C, $873C in the Spanish TOS (`current_basepage()`,
  2026-12-24). From $28 the folder had another DTA, drive and owner on
  1.00: Fsfirst found nothing, and a file's date read back failed.
- **ACSI** (`acsi.c`): with the DMA chip's HDC select, command bytes go to
  the device in the first byte's top bits; a device with an image answers
  each with GPIP 5, then moves the data through the DMA and gives its status
  byte; one without doesn't answer (the driver times out). 6-byte commands
  (TEST UNIT READY, REQUEST SENSE in both formats, READ, WRITE, SEEK,
  INQUIRY, MODE SENSE/SELECT, ...) and ICD's `$1F` + SCSI command (READ
  CAPACITY, READ/WRITE(10)). Images open `r+b` (else read-only), written
  through and synced after each command; ~4 MB/s. A1 low starts a command
  except on its second byte (as Hatari, whose notes say real hardware
  does so; 2026-12-24): TOS 1.00's hard disk boot writes each byte with
  the next one's mode in one long word (`move.l d0,$FF8604`, the data
  word first), so its second byte goes out with the first's A1; taken as
  a new command, the read was a byte short, never ran, and 1.00 never
  booted from a disk (its status byte the last one, the sector's sum 0).
  It boots now, and AHDI 6.061 from the user's `ahdi.img` crashes there
  (3 bombs, then the halt after TOS's Pterm0): for TOS 1.00 it adds 128
  GEMDOS pool blocks ($42 bytes, $2100) after its own memory, over its
  boot loader, still running at $D1AC (`ST_WATCH`: its `rts` overwritten).
  The loader has all free memory from Malloc on 1.00 ($A100) as on 1.02
  ($CA00), TOS's and AHDI's own code: taken as AHDI's on 1.00, not ours.
  The ST's, STE's, Mega STE's and TT's pictures at frame 1500 with and
  without the disk as before, but for 1.00's with it.
- **Floppies** (`floppy.c`): `.ST` read and written through to the file
  (write-protected if read-only); `.MSA` unpacked once into a hidden copy
  `.<name>.st` next to it and used from there, the ST's writes into the
  copy; the MSA packed again (`st_floppy_flush()`): the tracks written
  since from the copy (runs of 4 or more and every $E5 as $E5 <byte>
  <count.w>, a track not made shorter stored as is), the others' bytes as
  the old MSA has them (when its time is the one seen at insert or the
  last packing, it starts at track 0 with this geometry and its tracks
  read whole; else from the copy: a replaced or damaged MSA isn't mixed
  in; reading the whole copy took the MaTouch
  0.86 s, the emulation stopped meanwhile; 63-69 ms now for one or two
  tracks, mostly the files' creating and renaming), into a hidden `.<name>.new`,
  which then replaces it (FAT's
  rename doesn't replace a file: the old one removed first), and the copy
  touched so the next insert takes it; `main.c` packs a second after a
  drive's last write (with the free space's count), eject packs too, and a
  copy found newer than its MSA at insert (written, the power gone before
  the packing) is packed then. A read-only MSA is write-protected (since
  2026-12-01; read-only before). `.STX` (Pasti, Jean
  Louis-Guérin's "Pasti File Documentation" 0.5, 2014: little-endian but
  the IDs' CRCs and the timing values; a timing record starts at the word
  after a track's last data, its image's or a sector's): an index of the
  track records at insert, a track's record read as the head reaches it
  into one buffer a drive (the biggest record's size, 45 KB at most in
  the TOSEC set: PSRAM; the MaTouch can't hold whole images), its IDs
  sorted by position, flags (RNF with CRC: the ID's CRC wrong; RNF alone:
  no data; CRC: the data's; deleted), read times, fuzzy masks (bits that
  read at random each time), timing values (revision 0's Macrodos
  quarters 127/133/121/127), the track image. The ID's flags count, not
  its CRC bytes (Tom & Jerry's don't match and read fine). Written
  sectors go to a hidden side file `.<name>.STX.st` (`STXW`, then each
  sector's track, side, number, size code, position and data once; Hatari
  keeps them in a `.wd1772` file), so the disk is writable where its image
  is. A write track (formatting, since 2026-12-01) appends the track as
  written: its IDs where a read finds them (an `$FE` after an `$F5` sync,
  the ID's CRC right when `$F7` came right after, a data mark within 43
  bytes of it, a data field's CRC right when `$F7` follows its bytes),
  their flags and data; from then on that record is the track, the
  image's and the sectors written there before gone, later writes over
  it as sector records (`floppy_format_track()`; parsed three times over
  the written bytes, no buffer: the MaTouch has ~37 KB of PSRAM left
  with an ST running). The written sectors' table grows as they come (32
  entries, doubled as needed, 2048 at most): it was 24 KB at every insert,
  and a Pasti disk in a drive at Start left the MaTouch's runtime no room
  for its touch task (esp32emu's lessons). Blank disks: 720 KB, random serial (on every model: the TT and the
  Falcon read them too).

### Persistent state

- NVS `atari`: `model` (0 ST, 1 STE, 2 Mega STE, 3 Mega ST: the Model row
  shows it second, `model_order[]`; none: an STE), `tos` (0
  1.62, 1 2.06, 2 1.00, 3 1.02, 4 1.04, 5 2.05: one the model has, else the
  model's own: 1.04, 1.62, 2.06), `ram_kb` (one the model has, else the
  nearest), `rez` (last desktop resolution), (`cpu`, the CPU row's until
  2026-12-16, no longer read), `floppy` (the floppy's timing: 0 fast, 1 auto, the
  default, 2 real; the live Floppy row), `video` (the frequency TOS starts
  at: 0 50 Hz, the default, 1 60 Hz; the Video row, at the next start).
- NVS `floppy`: `disk_a`, `disk_b` (floppies), `disk_c`, `disk_d` (ACSI 0
  and 1), `empty_n` (last EMPTYnnnn).
- NVS `blehid`: `known` (paired devices); NimBLE keeps bonds itself. Shared
  with the Mac firmware (same NVS partition): pairings and WiFi survive
  switching between them.
- NVS `speaker`: `volume`, `muted` (esp32emu's Sound row on the setup
  screen, the console's `v`), the same for every emulator on the board.
- WiFi credentials: ESP-IDF's own NVS storage.
- SD card: C: is the whole card (`CONFIG_ST_HD_FOLDER`), disk images in
  `st/` (made if missing; `.IMG`/`.HD` hard disk images too),
  `EMPTY0001.ST` ... for new blank disks (floppies only). Until 2026-11-17
  `floppies/`, shared with the Archimedes and the Amiga, and set by
  `CONFIG_ST_FLOPPY_FOLDER` (gone): every machine has its own folder now,
  and esp32emu's `tools/sd_folders.ps1` moves an old card's files. TOS
  comes only from flash, never the card.

### Web (shared, http://atari-ste.local)

See `../esp32emu/README.md` for the API: status, upload / download /
delete (`/disks/<name>`, `/floppies/<name>` too), insert and eject
(`/api/drive/<n>`), blank disks. Uploads are limited to 4 MB for the ST.
mDNS hostname from `CONFIG_EMU_HOSTNAME`. The page unpacks `.zip` in the
browser (`DecompressionStream`). The page also takes a machine script
(`web_script`, served as `/machine.js`) that converts other files in the
browser; the Mac uses it for StuffIt archives, the ST has none. The drop
area reads "Drop disk images or .ZIP files here", and the setup screen's
floppy page "Disk images (.ST, .MSA, .STX; .IMG, .HD hard disks) from the
SD card's "st" folder." (`main.c`'s disks description).

The machine card (`status_rows()` in `main/main.c`, from the core's
`st_get_status()`, `st_get_video_status()`, `st_get_sound_status()`,
`st_get_mfp_status()`, `st_get_ikbd_status()`: plain copies, read on the web
server's task) shows the STE now: System (the 68000's speed, RAM), ROM (TOS
version, country, year, base), Memory (the MMU's banks, TOS's program
area), Free RAM, Screen (mode, Hz, video base, STE scroll and line offset),
Palette (swatches), Sound (YM2149 channels' pitch and volume, DMA sound,
the LMC1992's volume), Interrupts (the 68000's mask, the MFP's enabled
channels with the timers' rates), Keyboard (where the ST's keys are),
IKBD (mouse and joystick modes, its clock), Disks. The whole
`/api/status` reply has 4 KB (esp32emu's `STATUS_SIZE`): rows stay short
(~1.4 KB at the low resolution desktop, ~1.9 KB with every field at its
longest).

## Memory budget (measured)

- PSRAM: 8 MB; code copied to PSRAM takes ~1.3 MB, leaving a 6,784 KB heap.
  ST RAM (up to 4 MB) + ROM copy (256 KB) + opcode tables (320 KB) are
  allocated first. The rest needs ~1.7 MB at most (LCD framebuffer 1.23 MB,
  WiFi, BLE, LVGL while the setup screen is open); `PSRAM_FOR_THE_REST` is
  2 MB. With 4 MB: ~750 KB free while running, ~600 KB with the setup
  screen open. `reserve_memory()` caps the RAM to what fits; switching to a
  bigger size later restarts the board, which then reserves it first and
  goes straight into the ST (`s_start_after_restart` in RTC memory).
- Internal RAM is tight (67-100 KB free seen): WiFi before BLE, WiFi IRAM
  options off, few static RX buffers, `SPIRAM_TRY_ALLOCATE_WIFI_LWIP`,
  80 KB reserved for DMA/internal. LVGL's heap is PSRAM (`lv_mem_psram.c`,
  `CONFIG_LV_USE_CUSTOM_MALLOC`).

## Lessons (each one cost a debugging session)

Board-level ones (core 0 interrupts and the LCD, internal RAM, mDNS, SD
buffers, screen dumps, the serial port) are in `../esp32emu/CLAUDE.md`.

- **A static opcode table holds every CPU's handlers** (2026-12-16): TOS
  1.00 reached its desktop without a menu bar. Its menu tree was never
  converted from characters to pixels (a RAM dump against Hatari's at the
  desktop), because its fix-up routine is called through TOS 1.00's line-F
  dispatcher with `$F624`, and esp32emu's Musashi ran that as a 68040's
  MOVE16: its table is built once for all CPUs, each handler checking the
  CPU type itself, and MOVE16 alone didn't (a scan of every opcode with no
  68000 cycles found no other). Fixed there for every machine. When old
  code takes a path the emulator never does, watch the data it should have
  changed (`ST_WATCH`), then trace the reference to the code that changes
  it (Hatari's `b ($addr).w = value`, `history`).

- **Musashi charged 4 cycles for an interrupt through a user vector**
  (2026-11-29): its exception table has 4 for vectors 48-255, and it
  charged the table's entry for the vector the device gave, so every MFP
  interrupt (Timer B's rasters, Timer C's 200 Hz, the keyboard) cost 4
  instead of 44 (56 with the MFP's acknowledge). The other machines
  autovector and never saw it. `tools/cpuprobe.py`'s Timer A test showed
  40 cycles where entry, handler and RTE alone are 80. Fixed in Musashi for
  all (the level's autovector time); its test checks it.

- **A rounded cycle table doesn't round an instruction** (2026-11-29):
  Musashi adds the shifts' 2n, MULU's bits and the branches' not-taken
  differences in the handlers, so rounding the table (the Amiga's way)
  leaves LSL.L #1 at 10 and a Bcc.S not taken at 10, not 8. The ST rounds
  the remaining cycles after each instruction instead.

- **A protection that sums its own exception frames needs them to the
  bit** (2026-11-30): ULM's loaders checksum the stack their CHK, TAS,
  TRAPV and bus error traps wrote into a key for their next stage. Two
  bits off (MOVE's N flag, set after a faulting write in Musashi, and the
  access address's top byte, masked off before the machine sees it) and
  the next stage decrypted to an illegal instruction. Comparing our whole
  instruction path with Hatari's `trace cpu_disasm`, wait loops left out
  of both, found where they parted; then the frame's words side by side.

- **An instruction's wait states aren't each access's** (2026-11-30): the
  YM costs 4 more cycles for a `move.b`, but also 4 (not 8) for a
  `move.l` and 4 (not 16) for a `movep.l`: 1 cycle an access, the
  instruction rounded to its bus slots. Single-access probes can't tell
  the two models apart; Dark Side of the Spoon's music player in an
  overscan line, cycle-counted to 512, could (16 cycles a line too long).
  And an odd instruction time's gap before the access counts: the index's
  2 cycles, padded, then the YM's.

- **Rounding each instruction to its slots misses pairing** (2026-12-01):
  a 68000 keeps only its bus accesses on the ST's 4-cycle grid, so an
  instruction's trailing 2 internal cycles and the next one's leading 2
  share a slot (cmp + bne 16, not 20). Every single-instruction probe row
  agreed with Hatari while Mindbomb's decode loop ran 4 cycles a pass
  long. Time pairs, not only instructions (`cpuprobe.py KIND=pairs`):
  they also showed two table errors the rounding had hidden (ADD.L Dn,Dn
  6, BSET's bit number).

- **A frame's lines are decided at its VBL, not its first cycle**
  (2026-12-01): Hatari counts a frame 263 or 313 lines by the frequency
  at line 0's cycle 64. A demo that opens the right border on every line
  (60 Hz from cycle 504 to the next line's 4) has 60 Hz at the frame's
  first cycle each time; decided there, every frame of Turrican II's
  intro came out 263 lines. Probe the moments between events, not only
  the events (`lenprobe.py pulse50`).

- **A border's last lines can count for Timer B without fetching**
  (2026-12-01): Hatari's Timer B counts lines 263-309 of a 50 Hz frame
  with the bottom border open, line 309 fetching nothing. Mindbomb's menu
  waits there for the next count; a model that tied Timer B to the fetch
  pushed its handler chain 67 lines late, then 113 a frame. Trace a
  drifting chain to its first frame (`ST_PCLOG` at each handler against
  Hatari's `trace mfp_exception,video_sync`) before looking at the
  picture.

- **A frame isn't one line length** (2026-11-30): a line is 508 cycles
  only while it's 60 Hz at its cycles 44 and 48, whatever the frame began
  at. A US TOS's 60 Hz frame that a program switches to 50 Hz at line 5
  has lines of 512 from line 6; with 508 to the frame's end, Syntax
  Terror's key from the video counter came out wrong. Found when the
  survey's titles that had worked stopped working after the US TOS went
  to 60 Hz: compare against the frequency the reference really ran at.

- **Timer B at a line's end made every handler ~110 cycles late**
  (2026-11-30): the MFP counts display enable's fall (cycle ~396 of a
  50 Hz line), not the line's end. Raster colours still looked right (the
  palette was taken at the line's end too), but Life's a Bitch, which
  switches to 60 Hz from its Timer B handler to open the bottom border,
  switched at line 263, cycle 28: past the GLUE's decision at 262:488
  (492 since 2026-12-24).
  `tools/tbprobe.py` timed the handler against Hatari's (568 against 456).

- **A write that changes nothing still has its place in its
  instruction** (2026-11-30): the palette's change records asked for
  the write's cycle only when a colour changed, and the instruction's
  word count started over at the first change. A Spectrum 512 viewer
  writes its colours with `move.l (a3)+,(a0)+`: where the high word's
  colour stayed the same, the low word's took the high word's place, 4
  pixels early (48 pixels of a picture, all of odd colours, against the
  format's rule). Every palette word now comes through the count.

- **`m68k_get_reg()` is a call and a switch per register** (2026-11-30):
  three of them a palette write doubled Swedish New Year II's host time
  (17000 writes a frame); Musashi's state read directly (`buspos.c`,
  `m68kcpu.h` as esp32mac3's `mem.c` has it) took the cost back to +10%.

- **A slice that ends off the 4-cycle grid moves every instruction after
  it** (2026-11-30): Musashi's bus slots round the slice's remaining
  cycles after each instruction, so the grid is the slice's end's. The
  MFP's events first stopped the 68000 at any cycle, and the palette probe
  fell from 208 matching lines to 54-106, Timer B's handler moved 4
  cycles: `run_to()` rounds an event's stop up to a multiple of 4.

- **The first frame after a frequency write is still the old one's**
  (2026-11-30): a frame takes its frequency as it begins, so a probe that
  writes 50 Hz and measures at once may be measuring 60 Hz lines (display
  enable from 52, not 56). `tools/tbprobe.py` did, and its 456 for Timer
  B's handler, "Hatari's", was 452 in a 60 Hz frame; Hatari's 456 was a
  50 Hz one's. Seen once the clock's constant moved the probe's start to
  another frame. Probes now wait two VBLs.

- **Hatari's breakpoint cycle isn't always the instruction's start**
  (2026-11-30): The Overscan Demos' `sub.b (a0),d0` showed at line cycle
  92 in Hatari (`lock default`, a `:trace :lock` breakpoint) but read the
  video counter as at 88 (its D0, `lock registers`), where `vbprobe.py`'s
  reads give Hatari's values at their own cycles. Compare values read,
  registers and probe records; take a breakpoint's cycle as up to 4 off.

- **The E clock's phase against the picture depends on the boot**
  (2026-12-01, TODO 13): it is the bus clock since power-on mod 10, and a
  frame (160256 cycles) moves it 6, so the same program point meets
  another E phase in each emulator (Hatari took 119 frames more to boot a
  probe: 4 cycles) and on each real ST. Frame-by-frame comparisons of
  anything with ACIA accesses part for that alone; vary it on the host
  (`ST_EPHASE`, ten runs) before taking a difference for a model's, and
  compare shares over many frames (The Overscan Demos' sheared frames:
  9.4-10.5% here over the five phases, Hatari's two runs 9.0% and 9.5%).
  Hatari's breakpoint cycle at an exception handler's first instruction
  didn't follow its own video counter reads either: time handlers with
  reads in the probe.

- **Sampling every 10th frame aliased a 5-frame cycle** (2026-11-30):
  pictures of The Overscan Demos every 10 frames showed 28% sheared; its
  write cycle logged on every frame, 11%. The E clock's phase against
  the frame repeats every 5 frames (a frame's 160256 cycles leave it 6
  on), so every sample met the same phase. Count per frame from a
  log, or sample at a period prime to the effect's.

- **Musashi's CLR writes without reading** (2026-11-30): a 68000's CLR,
  Scc and MOVE from SR read their operand first; Musashi's table has the
  time but not the access, so to I/O the read's wait states (and side
  effects) were missing: `clr.b $fffa1b.w` 4 cycles short, and a demo's
  sync after it 4 cycles early. `mem.c` reads first for them, for I/O.

- **The CPU clock was an NTSC ST's** (2026-11-30): `ST_CPU_HZ` 8010613
  (32.0424 MHz / 4) under a comment saying 32.084988 MHz / 4, a PAL STE's
  8021247. Only the MFP (its 2.4576 MHz against the bus), the floppy's
  and ACSI's milliseconds, the IKBD's bytes and DMA sound's rate use it:
  0.13% made The Overscan Demos' Timer B calibration 2 counts off.

- **A sync hides a counter model's offset, not an instruction's wrong
  time** (2026-11-30): ULM's loader read the video counter one fetch
  ahead of Hatari's on every read, and moving the counter's phase
  changed nothing: its sync (`sub.w #$40,d3 / not.w d3 / lsr.w d3,d3`)
  absorbs any constant offset. The 4 cycles were `sub.w #$40,d3`
  itself, 12 in slots instead of 8 (Musashi's table, fixed in esp32emu).
  Logging each read's line and cycle in both emulators found it at once;
  `tools/cpuprobe.py` now times the immediate forms.

- **Compare GEMBench in its reference's mode** (2026-11-29): its
  reference is an STE with TOS 2.06 and the blitter in medium resolution.
  In high resolution the display tests measure another amount of work
  (one plane, not two): 116-149%, and the average hid a CPU running 5%
  slow in division and ~20% fast elsewhere. TOS 2.06 starts with the
  blitter off: the desktop's Options -> Blitter first.

- **A YM2149 register number of 16 or more deselects the chip**
  (2026-11-29): reads then see the idle bus ($FF), writes go nowhere. The
  Highly Side demo's loader writes 7, selects $FF and waits to read $FF;
  `psg.c` kept the old selection for a number over 15, the 7 came back
  and the demo sat on a black screen after its first picture (Hatari
  went on). It looked like a floppy problem: `ST_RING` showed the loop.

- **Read-only data is in flash, not PSRAM** (`SPIRAM_RODATA` off) to make
  room for 4 MB. Musashi's opcode tables are then slow (60% speed instead
  of 85%), hence `m68k_use_table_copies()` with a PSRAM buffer. Also, flash
  writes (NVS) now briefly stall both cores.
- **ST RAM must be allocated first** at power-on; later, PSRAM is too
  fragmented for 4 MB in one block. Don't overwrite `s_cfg` wholesale after
  `reserve_memory()` (that caused a restart loop).
- **Musashi `m68k_set_reg(M68K_REG_SR)` does not swap stack pointers.** Set
  ISP/USP/A7 explicitly when changing mode from outside.
- **GEMDOS saves a supervisor-mode caller's registers on the system stack,
  which the child process's interrupts overwrite.** Starting a program with
  a nested Pexec from the cartridge corrupted the parent's context (GEMBench
  4.03's float test via `BIN\AUTOFPU.BIN`, and quitting any C: program).
  Fixed by rewriting the caller's own Pexec into mode 6 and passing it on.
- **A halted CPU must stay halted**: Musashi kept taking interrupts and
  faulting; the ST now stops running the CPU (`st.halted`) until a reset.
- **Bus error logging**: each new address once (24), then a summary every
  ~5 s. A probe loop otherwise floods the log.
- **TOS 2.06 checks its ROM CRC** in the first 80 s after power-on (always,
  in emulation): patched out, else "BAD ROM CRC" twice.
- **Scripted mouse: keep off the menu bar.** TOS menus open on hover; a
  script that parks the mouse at the top-left (-900,-900) and moves on a few
  frames later had its double-click land in the open Desk menu once the CPU
  was fast enough to open it first (from ~15.5 MHz in high res): it looked
  like a 16 MHz double-click bug. Park at the bottom-left (-900,+900).
  GEM double-clicks: presses 3-6 frames apart.
- **Xtensa traps on integer division by zero** (RISC-V and the Mac's ARM
  don't): `st_bus_cycle_in_line()` ran before the first frame had set
  `cpu_line_cycles` and only the MaTouch crashed (Guru Meditation on core 0
  at start).
- **ACSI timing is TOS's own**: TOS 1.62's boot scan waits for each ACSI
  device until 10 s after power-on (`2000 - hz_200`, at least 50 ms), so a
  boot image on device 1 alone, or an image TOS can't boot, costs 10 s; on
  device 0 a driver boots at once. TOS 2.06's spin-up wait asks no drive at
  all (the memory test, then a bar until 80 s, a key skips it).
- **AHDI 6.061 booted from ACSI 1 with no unit 0 crashes, in Hatari too**
  (2026-12-18): the Pi's 32 MB AHDI disk (`st/EMPTY0001.IMG`) on ACSI 1
  alone, an STE with TOS 2.06 and 1 MB: "Unit 0 - Not responding",
  "BOOTLOADED", four bombs, then a double bus fault (the supervisor stack
  $4E7340xx, halted at $E0FBBA). Hatari 2.6.1 (its Windows build, `--acsi
  1=...`, a breakpoint `b pc = $e0fbba && a7 > $400000`) the same screen,
  the same A0 and D0 there; on ACSI 0 both boot to the desktop. The
  driver's, not ours: put a boot disk on ACSI 0. (Found when sdltt's disks
  shared sdlste's settings section: sdltt's CLAUDE.md, `ttdisks`.)
- **Atari hard disk partitions have 16-bit FATs whatever their size**: the
  HDDRIVER demo's 1215-sector partition says "FAT12" in its boot sector, and
  a FAT12 reading of it wrote over HDDRIVER.SYS (in a test tool, not here).
- **Cycle-based speed limits favour long instructions**: on Fastest (since
  taken out), Musashi ran a 68000 DIVS (~150 cycles) as one cheap
  instruction, so the controller reached the 256 MHz ceiling in GEMBench's
  integer division (2589%).
- **Probe what the program does next, not only the first step**: a
  STOP's wake by a pending HBL matched Hatari at every cycle of the line,
  yet Sleepwalker's border still failed: the difference was in its second
  STOP (whether the first one's acknowledge had cleared the next line's
  request), which only a probe with two STOPs (`lenprobe.py hblwin50s`)
  showed. Hatari's breakpoints on the program's own handlers
  (`b pc = <handler> :trace :lock`) gave the times to compare with.
- **A loader that stops a read by the DMA address finds its data there**
  (2026-12-01): Turrican's polls the address while a multiple read runs
  and stops it with Force Interrupt once it reaches the next part's start
  (2 bytes before a sector's end). The address moving 16 bytes at a time
  wasn't enough: the data still came at the sector's end, so each side's
  last sector never reached RAM; memory against Hatari's (`savebin`)
  showed 1 KB holes at each side's end. Bytes and address move together.
- **One word of prefetch isn't the 68000's** (2026-12-01): with Musashi's
  one-word prefetch Turrican ran, Toki's boot code didn't. Its `add.l
  d0,(a0)+` rewrites the displacement of the DBcc after it, which a 68000
  has fetched before the write (IRD and IRC hold two words); fetched
  after it the loop jumped elsewhere and decoded `clr.l $d5c4.w` (a bus
  error, two bombs). Hatari's breakpoint at the loop (`r`, `m a7`) beside
  ours showed the same memory and a different branch.
- **A command written while the motor spins up replaces the busy one**
  (2026-12-01): Oids writes its seek twice; the WD1772 we had ignored the
  second (busy), the first spun up for a second, TOS's next seek came
  while it was still busy and was lost, TOS read the wrong track and Oids
  said "ERROR: Reading graphics library!". Hatari's trace says
  "replaced" in prepare+spinup.

## Testing

- **Debugger** (esp32emu's `components/emudbg`, the VS Code extension
  `../esp32emu-vscode`): the board serves it on port 6502;
  `ST_DEBUG=<port> build/st_host ...` serves it from the host build, which
  then runs in real time until killed. The CPUs (68000), `where()`,
  the screen and typing are described in `components/atari_st/st.c` (`emudbg_set_machine()`
  at every init).

- **Host build** of the STE core: `make -C components/atari_st/host`, then
  `build/st_host <tos.img> [frames] [out.ppm] [ram_kb] [mono]`. Runs far
  faster than real time. Environment options: `ST_MODEL=st|ste|megast|megaste`
  (the STE unset), `ST_ANYRES`, `ST_REZ=0|1|2`,
  `ST_PAL=1|0` (TOS starts at 50 or 60 Hz; unset: as the image),
  `ST_HD=<folder>` (C:), `ST_FLOPPY_A/B=<image>`, `ST_NEWDISK=<path>`,
  `ST_NOBLIT`, `ST_WAV=<file>`, `ST_QUIET`, `ST_SCRIPT=<file>`; debugging:
  `ST_GEMDOS=<frame>` (trace GEMDOS calls), `ST_TRACE=<pc>:<n>` +
  `ST_TRACE_FRAME` (each instruction with its line and cycle), `ST_REGS`
  (with it, D0-A7 and SR each), `ST_PCLOG=<pc>[:<frame>]` (each time
  there: the line and cycle), `ST_STOP=<pc>[:<frame>]`, `ST_WATCH=<addr>` +
  `ST_WATCH_TRAIL`, `ST_RING=<n>`, `ST_DIS=<addr>`, `ST_VEC=<n>`,
  `ST_BLITLOG`; `ST_BORDERS` (every colour frame's picture with its
  borders, 416 x 276 as Hatari's, not only those that open one: for
  comparing); `ST_ACSI0`/`ST_ACSI1=<image>` (in before the first reset),
  `ST_ACSILOG` (each ACSI command), `ST_FDCLOG` (each floppy command with
  the registers, DMA, frame and PC; a Force Interrupt's stop; each end
  with its status and the sector found), `ST_IKBDLOG` (each byte to and
  from the IKBD with its frame and line), `ST_TIME=<seconds since 1970>`
  (the IKBD clock's start; else the host's time; since 2026-12-01 it runs
  by emulated time in the host build either way: by the host's, a
  program timing something with the clock would see the host's speed and
  load. The one input a run didn't fix: Ranx once wrote a file through
  GEMDOS, 56 sectors, and went black in a survey run, not seen in four
  runs since, two with each build); `ST_EPHASE=<0-9>` (the E clock's
  phase at power-on, 8 otherwise: another boot's, see Lessons). Script lines: `<frame> mouse dx dy btn |
  key <hex> 0|1 | shot <file.ppm> | dump <file> | insert <drive> <path> |
  eject <drive> | acsi <device> [path] | reset`
  (arguments up to 63 characters, up to 4096 lines). The mouse is relative:
  move by -900,+900 first to reach the bottom-left corner (not the
  top-left: the menu bar opens menus, see the lessons); GEM drags need slow
  movement. `ST_CPU=<MHz>`: the 68000's speed; `ST_PCLOG=<pc>:<frame>`
  (+ `ST_PCLOG_MEM=a,b`): the line and the cycle in it, registers, stack
  and memory each time pc runs;
  `ST_AES=<frame>`: AES calls through TRAP #2 (not the ROM desktop's).
  `ST_KEYCHECK`: every line rendered after each frame, a change under an
  unchanged line key reported. Script `<frame> joy <port> <hex>` (bit 0
  up, 1 down, 2 left, 3 right, 7 fire). `make -C components/atari_st/host
  test`: the blitter's fast loops against the generic one; `make ...
  clock-test [TOS_IMAGES="a.img b.img"] [AHDI=...]`: the wall clock through
  each TOS image (see Clock; `CLOCK_MODEL=st|megast|megaste` the machine,
  192 KB images too; it links with ld's `--wrap`, Linux's: on the Mac the
  core built with `-Dtime=__wrap_time -Dclock_gettime=__wrap_clock_gettime`
  does the same).
- **The 68000's timing** (`tools/cpuprobe.py make out.st`, 2026-11-29):
  boot TOS 1.62 from it (A:), ~40 s; it writes A:\CPURES.BIN (on a board:
  eject, download the image), `cpuprobe.py show <image> [ref.bin]` gives
  each test's cycles: 45 instructions and I/O accesses in unrolled loops
  of ~0.5 s with VBL masked (a NOP test and a DBRA one give the clock seen
  and the loop's cost), an MFP Timer A interrupt at 9600 Hz and HBL
  against a NOP baseline of their own length (5 s each: the difference of
  two times). In Hatari (2.6.1, its flatpak; `--machine ste --tos <1.62>
  --memsize 1024 --fastfdc false --run-vbls 8000 --fast-forward true`,
  `SDL_VIDEODRIVER=dummy`) a debugger breakpoint saves the results: from
  `b VBL = 20 :once :file a.ini`, a.ini sets `b ($780fc).l = $600df00d
  :file b.ini`, b.ini `savebin out.bin 0x78000 256` and `quit` (memory
  addresses aren't valid as the debugger starts; give Hatari stdin from
  `/dev/null`: under `timeout` it runs in a background process group, and
  its debugger reading the terminal stops it, no results). The host and
  the Tab5 at 8 MHz agree with Hatari to within 1% on every line (the
  Tab5 at 98-102% of real time, 2026-11-29; the MaTouch built, not run);
  at 16 MHz the CPU's own cycles are the same and the I/O and interrupt
  waits, bus time, twice as many. The immediate-source forms (add.w #1,d1
  ... suba.l #2,a1) added 2026-11-30: the word and byte ones were 12 and
  `adda.w` 16 against Hatari's 8 and 12, all within 1% since; Hatari can
  also be started with `--parse <file>` holding the first breakpoint.
  `KIND=pairs` and `KIND=pairs2` (`make` and `show` alike, 2026-12-01):
  44 and 26 rows of two instructions in a row (an end with internal steps
  and a start with them, a taken branch, an index, a predecrement, JMP,
  JSR, BSR, DBRA run out, and controls), each a test as above: all
  Hatari's on the host (Musashi's rounded slots gave 4 more for every
  pair).
- **The blitter's timing** (`tools/blitprobe.py make out.st`, `show
  <image> [ref.bin]`, the CPU probe's way, 2026-11-29): five blits (a copy,
  an XOR with the destination, a fill, a copy with FXSR and a skew, one
  word a line through a mask) in HOG mode, in the shared mode with TOS's
  TAS wait and with BTST polls (plain, with 4 NOPs, with a MULU: the
  68000's turn is 64 of its accesses, not a time), each at 40 and 80
  lines: the cycles a line, and the rest. Against Hatari: HOG the same,
  the TAS wait within 3% (the copy exactly), the polls within 1-5%.
- **The video counter** (`tools/vcprobe.py make out.st`, `show <image>
  [ref.bin]`, 2026-11-30; Hatari's breakpoint saves `savebin out.bin
  0x60000 0x3000`): with interrupts masked each test waits for the
  counter at the screen's base, syncs to its first change as demos do
  and records the low byte 2700 times, 12 cycles apart (63 lines). 50 Hz,
  60 Hz and fine scroll 4: every record Hatari's. The HBL test (a STOP
  woken by HBL) doesn't pin display enable to HBL better than ~12 cycles:
  HBL stays pending while masked, so a STOP often wakes at once. Hatari's
  line offset test sits in a two-value loop (not compared). A US TOS
  starts at 60 Hz (The picture, the sync after a reset): the probe sets 50 Hz
  first. A sync cancels a constant offset in the counter's model, so
  the probe alone can't place the counter against the CPU: ULM's loader
  (Dark Side of the Spoon, Syntax Terror, Punish your Machine: `lea
  $8209.w,a1`, a wait for $40, `lsr.w` by 63 less the bytes late, then a
  key from the counter for 384 longs) did: the host's `ST_PCLOG` (the line
  and cycle now) against Hatari's `lock default` / `lock registers` at
  a `:trace :lock` breakpoint gave the same cycles and, once
  `sub.w #$40,d3` took 8, the same 384 bytes. The loaders then fail in
  their next stage (a protection with CHK/TAS/TRAPV traps: not the
  prefetch, a host build with Musashi's made no difference, and the two
  words queued since 2026-12-01 none either).
- **The Microwire** (`tools/mwprobe.py`, 2026-11-30, the same way, 256
  bytes from $60000): the mask and data registers read 64 times, 16
  cycles apart, after a write of $07FF and $04E8: all 128 words Hatari's
  (the mask rotated 1, 3, ... 15 bits, then $07FF; the data shifted, then
  0). Paradox's Again (2008) runs through its parts on the host and the
  Tab5 (100%, core 1 ~31%).
- **The borders** (2026-11-30; `tools/ovprobe.py`, `tools/vbprobe.py
  make out.st coarse|fine` (`KIND=` for `show`), `tools/tbprobe.py`, each
  `show <image> [ref.bin]`, the Hatari breakpoint as for the CPU probe,
  saving 4 KB, 16 KB or 1 KB from $60000): every line sweep the same as
  Hatari's but the full sweep's first line (184 against 186: a line
  after 60 Hz over 340-348 and the left border; not modelled); the
  vertical fine sweep all 47 the same (`fine4`, 2026-12-24: 8 cycles of
  60 Hz at every 4th cycle of 468-508 at lines 33 and 262, all 22 the
  same once the decision moved to 492; 4 differed at 488); the coarse
  one's 128 cycles of
  60 Hz from a line's start: 8 of its 12 differences were those lines'
  length (508 in Hatari, right since 2026-11-30), the other 4 a counter
  read while 60 Hz is set (Open items); Timer B's handler at cycle 456 as Hatari's (the
  probe waits two frames after writing 50 Hz since 2026-11-30: its lines
  were a frame begun at 60 Hz's before, display enable from 52, and its
  formula then gave 456 for a handler at 452). `vbprobe.py`'s `step`
  (60 Hz from 456 of line 33 or 262 until 16-44 of the next: a line
  begun at 60 Hz) all Hatari's: 50 Hz by 28 a 50 Hz line, from 32 one
  begun at 52, at line 34 and 263 alike; `start34` (line 34's counter at
  76-104 after that) all 25 reads Hatari's. `v60` (60 Hz frames, the
  sync at line 34, cycle 136, lines of 508 cycles; 50 Hz for 8 cycles at
  lines 33 and 233, or from 233 on): 32 of 36 Hatari's, the other 4 the
  held 50 Hz's lines after the display (Open items); `mid50`: 31 of 33, the 2
  Hatari's oddities at line 62 (Open items); `len`, `len2` (an 8-cycle
  60 Hz pulse at every cycle of a line): no line's length changes, in
  either. All kinds wait two frames after their frequency write since
  2026-11-30. Hatari's debugger
  waits for its console after a `:file` breakpoint unless stdin is
  `/dev/null`. The probes need `jsr (a6)`
  to their sync: a 40 KB program is beyond `bsr.w`. On the Tab5: Life's a Bitch, Transbeauce 2, Enchanted Land,
  Swedish New Year II, Prince of Persia at 100%, core 1 27-74% (Swedish
  New Year II's raster title: 17000 palette writes a frame), core 0 up
  to 79% with a bordered picture that changes every line.
- **Lines' lengths** (2026-11-30; `tools/lenprobe.py make out.st
  <kind>`; the host's `ST_PCLOG=7f002` lines, or Hatari's `lock default`
  and `b pc = $7f002 :trace :lock` with a `b ($780fc).l = $600df00d`
  breakpoint that quits; `show <kind> <log> [ref log]`): every pass of
  its 186 tests at Hatari's line and cycle (`show` moves Hatari's records
  4 cycles back: its breakpoints report a cycle 4 later than the host).
  Before, `len50` and `len60` matched 0 of 64. 60 Hz from an instruction
  at cycle 44 of a 50 Hz line makes it 508, from 48 not; 50 Hz at 48 of a
  508-cycle line makes it 512, at 52 not; a frame held at the other
  frequency keeps its count of lines (`frame50`: a test's frame is the
  one its sync lands in, whose start the test before may have changed).
  `pulse50` (2026-12-01; `PULSES=fine` for the finer set, both make and
  show): 60 Hz for a few cycles across a 50 Hz frame's end; the next
  frame has 263 lines, and its line 0 508 cycles, only when it's 60 Hz at
  line 0's cycle 64, where the VBL comes (`video_frame_lines()`; decided
  at cycle 0 before, every pulse over the boundary gave 263): 50 tests,
  frames' ends and lines' lengths all Hatari's. `hpulse50`: high
  resolution for 12 cycles in line 0: Hatari makes line 0 224 cycles for
  some (at 60 and 68, not 56, 64 or 72: where its VBL event falls between
  instructions), not modelled (10 of 12). `tools/vcprobe.py KIND=w50` and
  `w50c`: the counter after 50 Hz is written in a 60 Hz frame's display
  line, at cycles 0-380: all Hatari's (24 rows; see the video counter).
  **The HBL request** (2026-12-01, `lenprobe.py hblwin50*`, the first pass
  after a `stop #$2100` at line 100's cycle c, interrupts at mask 3 from
  the line's start, the HBL handler returning at mask 3): `hblwin50`
  (STOP alone), `hblwin50m` (`move #$2700,sr` before it), `hblwin50t`
  (the STOP in a Timer B handler at line 63's end): a masked HBL is still
  there at the line's cycle 508 in Hatari as here. `hblwin50s` (a second
  STOP after the handler): from c = 488 the second waits for the line
  after next, as Hatari has it (the acknowledge clears the next line's
  request too: `HBL_ACK`; ours from 508 before). Their cycles differ from
  Hatari's by 4-12 in some tests (the acknowledge's E clock wait).
- **The I/O map and the VBL** (2026-11-30): `tools/ioprobe.py` (`KIND=sweep
  make`, `show`; the Hatari breakpoint saving 4 KB from $60000), 1363 of
  1372 addresses as Hatari's (931 before), the rest moving values (the
  counter, the MFP's timers). `tools/vblprobe.py`: Hatari's VBL handler
  begins at cycle 124-140 of line 0, ours at 118-126 (54-62 before);
  its HBL entries 56/60/64, ours 54-62 until the acknowledge's E clock
  wait went onto the bus's 4-cycle grid (`vpa_ack_wait()`, 2026-12-01:
  56/60/64, the VBL's 120-136; the surveys' pictures the same). Breakpoints
  on the handlers in both (`lenprobe.py hblwin50t`): a STOP that lowers the
  mask under a pending interrupt takes 60-72 cycles to its handler in
  Hatari, 60-68 here; Hatari's STOP breakpoint then hits twice (4 cycles
  more, and E's edge another), not modelled.
- **ULM's loaders** (2026-11-30; Dark Side of the Spoon, Syntax Terror,
  Punish your Machine): our instruction path against Hatari's (`trace
  cpu_disasm` from a `b pc = $10000 :once` breakpoint; the host's
  `ST_TRACE=10000:<n>`, which prints each instruction's line and cycle,
  and `ST_REGS` all sixteen registers and SR), wait loops on the FDC left
  out of both (their length differs): 479378 instructions alike in
  Syntax Terror, where it was 10074 before the frame's fixes. The key
  that decrypts the protection's next stage sums the stack, where its
  CHK, TAS and TRAPV traps and a bus error leave their frames: the bus
  error's access address with its top byte, and MOVE's flags. Then Dark
  Side of the Spoon's music player (`move.l` and `movep.l` to the YM
  every line) had to fit a line to the cycle: the YM's wait, an index's
  gap before it, ADDQ.W #1,An. `tools/cpuprobe.py`'s 58 rows (the YM's
  multi-access forms, ADDQ/SUBQ to An added) all Hatari's. All three now
  run their screens; Dark Side of the Spoon its overscan.
- **Colours within a line** (2026-11-30; `tools/palprobe.py make out.st
  w|l|m|c|p|q`, `show <picture> [Hatari's frame]`; p and q, MOVE to
  -(An), since 2026-12-01: 10 of 208 lines as Hatari's before, all now,
  on the host and the Tab5's screenshots; in the surveys only one pixel
  of Delirious 4 moved, to Hatari's): the probe never ends, so
  each emulator's frame 1491 (the host's `out.ppm`, Hatari's AVI frame,
  `--borders true`, halved) is compared, a bordered 416 x 276 both. All
  four kinds' 208 swept lines the same as Hatari's, and the pictures pixel
  for pixel. Spectrum 512 (TOSEC's "Spectrum Slideshow (The Blade
  Runners)", SPRSLIDE.PRG put in AUTO, Space at frame 2500): the eight
  pictures it shows on the host and three on the Tab5, each exactly
  `tools/spcref.py check`'s (0 of 63680 pixels; before the unchanged
  words were counted, 48 of STARSHIP's differed). Ooh Crikey Wot a
  Scorcher's title as Hatari's (TODO 8 had it as sheared data). 51
  titles against the build before: the pictures that changed are
  closer to Hatari's or the same (Swedish New Year II, Ooh Crikey by
  far), none further but Turrican II's crack intro by 1% (its text
  colour differs from Hatari's in both builds, TODO 8). The host's time:
  Swedish New Year II (17000 palette writes a frame) +10%, the
  slideshow +2%. On the Tab5 all at 100% median: Swedish New Year II
  core 1 74-75% (73-74% before), Transbeauce 2 core 0 84-88% (76-79%),
  Life's a Bitch core 0 up to 59% (32%), Ooh Crikey core 1 64-65%, the
  slideshow core 1 58-78%. The other probes as before; ASan and UBSan
  over seven titles: nothing in the ST's code.
- **The MFP's timers** (2026-11-30; `tools/mfpprobe.py make out.st`,
  `show <image> [ref.bin]`, the Hatari breakpoint as for the Timer B
  probe, saving 1 KB from $60000): its 32 rows of 24 reads and 14
  interrupt times all Hatari's (counted at line ends before, then with the
  MFP clock's own phase the reads ran 2 cycles late and the interrupts 8
  early). The Overscan Demos: its calibration (Timer B in delay mode read
  after a timed `dbra`) stores 10 as in Hatari (12 with the NTSC clock;
  -1 when the count was a line stale, and the full screen never synced);
  its full-screen flag in 89% of the frames, the rest sheared, exactly
  those whose 50 Hz write on line 34 comes at cycle 32 (its line then
  begins at 52 and its sync lands 4 cycles early); Hatari has the same
  rule (its sheared frames, counted in its recording by the rows'
  vertical noise, are exactly those its breakpoint logs at 36: the
  instruction's start + 4). The write's cycle follows its Timer B
  interrupt's latency over the main loop's ACIA poll (E clock):
  `tools/acprobe.py` (that loop, a Timer A interrupt, the handler's
  position from the video counter, 20 frames: the E clock's five phases
  against the line) all Hatari's once `st.e_phase` starts at 8 (8 of 20
  with 0; its pattern Hatari's moved 8 cycles). TODO 13 (2026-12-01):
  frames 901-2999 sheared 11.0% here against Hatari's 9.0% and 9.5% (two
  runs), the write's cycles 12-32 here, 8-32 there. `tools/tbprobe.py`'s
  kinds took the demo's chain apart: its Timer B delay-mode steps (the
  first and the 118th) as Hatari's; its interrupt over the
  `btst #0,$fc00.w / beq` poll an instruction late for 2 of the E
  clock's 5 phases (`acia2`: 36 of 60 frames; 60 with the interrupt 7
  cycles after the count, not 8); a poll on Timer B's event-count steps
  a pass late for 2 of 6 phases (`poll`: the read's data at the access's
  start + 8). Now 9.4-10.5% over the five power-on phases (`ST_EPHASE`),
  the cycles 8-32 in Hatari's proportions (8: 3.6% against 2.7%, 12: 30%
  against 29%). GEMBench 99%
  (every test 97-100%). 51 titles: the pictures that changed are
  animations' and scrollers' phases (with the E clock's phase Teramis
  closer to Hatari in 26 pictures, none further but 3); the ULM three
  halt as before. ASan and UBSan over seven titles: nothing in the ST's
  code.
- **GEMBench** (6.31 from exxosforum.co.uk/atari/last/GB6/, 4.03 on the
  "Delta Labs 165" disk at downloads.atari-home.de; the card's
  `st/GEMBENCH.ST`) runs in the host build from C: or A:. Like for like
  with its reference (TOS 2.06, medium, blitter on, 1 MB; `ST_ANYRES=1
  ST_REZ=1`, TOS 2.06's 80 s spin-up wait first): 99% average at 8 MHz
  (CPU 99%, display 99%: every test 97-100%; Blitting 107% and VDI Scroll
  106% until the blitter's shared mode took turns, 100% and 99% since),
  189% at 16 MHz (CPU 200%; the blitter's turns are bus time). Before the
  timing work: 99% (CPU 95%: division 87%; display 104%), 188%. Script for the host (frames at
  50 Hz; a US TOS starts at 60 Hz since 2026-11-30, so each frame x1.2,
  5400 ...: then the same 99%, every test 97-100%): 4500
  `mouse -285 -78 0` and a double click (A:), 4600 `mouse 160 -23 0`,
  4640 `mouse 8 110 0` and a click (Options -> Blitter), 4700 `mouse 62
  -17 0` and a double click (GB608B31.PRG), 5100 `mouse -97 -93 0`, 5145
  `mouse 27 32 0` and a click (Test -> All Tests), the result at 30000
  (the Mega STE's at 16 MHz too, 2026-12-24, 147%; with an AUTO folder on
  the disk, its icon first, 5640 `mouse 137 -17 0` and 6120 `mouse -172
  -93 0`; at 8 MHz the result by 45000: "The Mega STE at 16 MHz" above
  for the real sets). In
  high resolution (TOS 1.62) it says 107% both before and after (see
  Lessons). Its timer is emulated time:
  a slower board gives the same scores, only later. On the board: a 720 KB
  image with GEMBench 6.31 (folders BIN, SETS) uploaded to `floppies/`,
  inserted in A:, run through the console's `m` mouse moves (double-clicks
  written straight to the port, ~0.05 s apart).
- **Real time during GEMBench** (sampled from the web API every 5 s): Tab5
  8 MHz 99-103%, core 1 ~40% (up to 53%), ~5 min; 16 MHz 99-101%, core 1 up
  to 93%, ~2 3/4 min.
  MaTouch 8 MHz 51-101% (~78% average), core 1 ~90%, ~6 1/2 min; 16 MHz
  ~45% on the desktop (why its build is now 8 MHz only).
- **Scrolling** (`tools/scrollboot.py <cpu|blit|hw> out.st`, 2026-11-28):
  boot disks that scroll the low resolution screen every VBL: a line up
  by the 68000's MOVEM (one step every 2 frames at 8 MHz), by the blitter
  (every frame), and STE hardware scrolling over a 640 x 400 picture
  (base, fine scroll, line offset: a pixel right and a line down a frame).
  `scrollboot.py check <kind> shot.ppm` names the step or position a host
  picture shows: all three exact (hw at every fine scroll value), the
  68000's picture every other frame excepted since its timing (2026-11-29:
  its copy now runs on into the second frame) and its bottom line before
  (the picture taken at the frame's end may
  catch its copy). A board screenshot can't be checked: `s` sends 12 rows
  at a time and the scroll moves on meanwhile.
  Titles (TOSEC's STE games and demos; a disk's program put in an AUTO
  folder with mtools, `LOWREZ.PRG` first when TOS starts in high
  resolution; an ACSI image that boots makes C: the boot drive and AUTO
  on A: isn't run): Genocide (blitter, base low byte), Revenge of the
  Mutant Camels (the 68000, raster colours), 3D Scroller, Sleepwalker,
  Highly Side, Superscroller, Blitter Mania, Utopos, Zaptastic: none sets
  the fine scroll in the parts reached; 15 runs of 5000 frames with
  `ST_KEYCHECK`: no missed line. mtools reads ST disks once their boot
  sector has a PC jump, 1 reserved sector and a media byte (a copy).
  **The Tab5** (TOS 1.62, 1 MB, 2026-11-28): the presenter with line keys
  shows a full screen scroll at ~21 pictures a second instead of ~11 (the
  PPA turning 1152-pixel strips is the limit, core 0 51% instead of 34%),
  Revenge of the Mutant Camels at 18-21 instead of 12-13.5, Genocide at
  its own rate (12.5, 17 at 16 MHz) either way; GEM's pointer on the panel
  25 ms after a move instead of 51; the emulation at 100% throughout.
  Since the PPA turns a strip while the presenter makes the next
  (esp32emu, 2026-11-29): the scroll at ~24 pictures a second (every second
  frame, the presenter's budget; 49 ms a picture became 29), Revenge of the
  Mutant Camels at its own ~17 (8 MHz) with core 0 37% busy instead of
  45%.
- **Floppy timing** (2026-11-29, TODO's former item 3): Hatari (2.6.1,
  `flatpak install --user flathub org.tuxfamily.hatari`, `--fastfdc
  false`) is the reference. `tools/fdcprobe.py make out.st`: a floppy
  whose AUTO program drives the WD1772 itself and times it on the 200 Hz
  clock; in Hatari headless (`SDL_VIDEODRIVER=dummy`, `--fast-forward`)
  a breakpoint saves the results (`b VBL = 20 :file x` setting `b
  ($780fc).l = $600df00d :file y`, y `savebin ... $78000 256` and `quit`:
  Hatari takes memory addresses only once the ST runs). The old timing
  had steps, index (200 ms) and motor-off (9 pulses) right and nothing
  of the turning disk (a sector 2 ms wherever it was, no spin-up, not
  found after 200 ms). Real timing now (`fdc.c`): sectors where TOS
  formats them (614 bytes apart after a 60-byte gap, 32 us a byte),
  spin-up 6 index pulses, settle 15 ms (E; verify), not found after 5
  index pulses from when the search began (Hatari's 1005 ms single, 1025
  after a 9-sector read). The probe's 17 timings and 4 statuses as
  Hatari's, host and Tab5, 8 and 16 MHz (read address x 9: 160 against
  200 ms, the index pulse's phase; spin-up 1050-1145 ms by the disk's
  phase). Loaders: Genocide's whole load with Real within 3% of Hatari
  at every change of picture (title at 3580 frames, 3680), Highly Side's
  first part (its own loader) 3300-3370 frames against 3496 (Fast: 780);
  Highly Side's later parts differ by our 68000 (~25% faster there, not
  the disk). Auto = Real for programs' own loaders, Fast for TOS's: the
  AHDI boot the same picture in all three, the probe in Fast the same as
  before the change, TOS-loaded titles (Camels, Genocide) as fast as
  before; 13 titles' pictures at 1500/4000/9000 frames the same in Fast
  and Auto but Highly Side's (later, as it should be). Video frames from
  Hatari: `--avirecord --avi-vcodec png --frameskips 0`, one a VBL.
- **.MSA written back** (2026-12-01, TODO 12): `make -C
  components/atari_st/host test` runs `msa_test.c` (its checks caught a
  dropped $E5 rule, writes not marked, no packing at eject, written
  tracks taken from the old MSA, an MSA from track 2 read as from 0, a
  replaced MSA's tracks mixed in and an MSA cut short failing each
  packing);
  `tools/fdcprobe.py make` then `tools/msa.py pack` gives an MSA the ST
  writes to (the probe's sector, its results file): on the host, the Tab5
  and the MaTouch (an autostart build: its web API won't start a machine
  from the setup screen) the MSA downloaded back decodes with `msa.py
  check` and `fdcprobe.py show` reads its results; Hatari boots our
  written MSA and runs the probe from it (it doesn't save MSAs at exit).
- **Pasti tracks formatted** (2026-12-01): `stx_test.c` (in `make
  test`) makes a single-sided STX and formats through the controller's
  calls: a TOS-style track (the sector written there before gone), odd
  IDs (a wrong ID CRC, no data field, a deleted mark, a data field shorter
  than its size, 1024 bytes, another track's number), a write over a
  formatted sector, all again after an eject and insert, a second format
  (the last counts; an ID with no data where a sector was reads none), a
  track the image doesn't have, a write-protected image refusing it; it
  fails with a format that doesn't forget the track's earlier writes, or
  with a write over a formatted sector made in place (the record's bytes).
  `tools/fmtprobe.py make a.st` (and `a2.st read`), with a Pasti game in
  B: (TOS 2.06, a C: folder so A: boots without the 80 s wait): Flopfmt,
  Flopwr and Floprd 0 and the track as written, again on a fresh boot
  from the side file; before, Flopfmt -13 (write-protected). An .ST in B:
  the same with the old build and the new, the image byte for byte. The
  145 Pasti titles (`disks/`, `disks2/`, 50 Hz, no input) the same
  pictures and side files as before. On the MaTouch (its web API: the
  probes and the STX uploaded, A: downloaded back; its ACSI 0 image
  boots, so C: is the boot drive and A:'s AUTO never runs: ejected for
  the test) both checks right.
- **Pasti images** (2026-12-01, TODO 11; `build/stx-2026-12-01/`, not in
  git). `tools/stx.py scan` over TOSEC's "Atari ST - Games - [STX]" (1442
  disks, on the user's Drive; copied locally, 18 s): every timing record
  where the rule above puts it, the IDs' CRCs big-endian (2175 wrong, 79
  of them unflagged), the sync offset on the first ID's first sync as a
  read track gives it (`$14 $A1 $A1 $FE`), a sector's bit position on its
  `$FE` give or take a byte; images with track images 1208, fuzzy sectors
  285, data CRC errors 638, ID CRC errors 47, sectors with no data 68,
  duplicate IDs 18, read times 1130, bit widths 63; `features.tsv` lists
  each disk's. 45 titles (`picks.txt`: each feature, and well-known
  protected games) on the host at 50 Hz with no input (`ST_PAL=1 INPUT=0
  hostpass.py`, `ST_TIME` fixed since 2026-12-01: European Space
  Simulator and Paris-Dakar 1990 read the clock and moved from run to
  run) and in Hatari 2.6.1 (`TOS=st-survey-2026-11-30/
  tos162pal.img hatari_pass.py`), 9000 frames each, every 1000th frame
  compared (`compare.py host4 hatari`): all as Hatari's but Kick Off 2
  (its title ~1000 frames later, until the sync window above; its last
  command at frame 3545 against Hatari's 3565 since) and Tom & Jerry
  (where its demo is); Operation Wolf bombs here and doesn't start in
  Hatari (no AVI: its debugger's `screenshot` at VBL 1500 black, TOS
  running); Space Harrier white in both; Arena asks for disk B (as in Hatari), Barbarian,
  Defender of the Crown and Sundog are desktop programs. The .ST surveys,
  the probes and `fdcprobe.py` in Fast, Auto and Real the same as before
  the track view. The host's `ST_FDCLOG` logs each command, a Force
  Interrupt's stop and each end; Hatari's `--trace fdc` beside it, and its
  `--parse` breakpoints saving memory (`savebin`) and registers (`r`, `m`)
  at the same point, found every difference. A second survey (100 more
  disks drawn at random from the 608 first or only disks, `picks2.txt`,
  `disks2/`, `host11w` against `hatari2`; `flag.py` lists the titles
  blank or bombed on one side only, and those whose pictures stand still
  here but move in Hatari's): Super Hang-On (Lost Data) and Projectyle
  (the empty drive's spin-up) fixed; the rest as in Hatari or failing in
  both (Astaroth, Kennedy Approach, New Zealand Story); Tracksuit Manager
  and Taipan run here and stop on Hatari's desktop (Taipan's 1024-byte
  boot sector: TOS reads it twice in Hatari and gives up; here it boots,
  as an original should, not checked on a real ST); Hatari recorded
  nothing for International Karate+, Time Soldier and Twin World
  (screenshots from its debugger: Twin World the same plain screen as
  ours). Hatari's AVI frames run ahead of its VBLs in a long run: Shadow
  of the Beast II's scenes looked ~1000 frames late here against the
  AVI's numbering, yet its debugger's `screenshot` at VBL 2300 and 4800
  shows the scenes ours has at 2250 and 4750 (its floppy commands within
  44 frames of ours too). Times against Hatari: from its trace's VBLs or
  a `b VBL = n` screenshot, not the AVI's frame number. A third (150
  more, `picks3.txt`, `disks3/`, `host13x` against `hatari3`): Time Bandit
  fixed (TR00 when stepping out); Italy 1990 bombs here and runs in
  Hatari, a race of its own: it calls Super() a second time in supervisor
  mode with the IPL at 0 and its HBL vector an RTE, and an HBL between
  two of TOS's stack moves there (28 cycles of a 512-cycle line) puts its
  frame over the return address (a real ST would crash one boot in ~18
  so); Victory Road "doesn't work with TOS 1.06 or later" (TOSEC's own
  note: blank here, Hatari recorded nothing); Bombuzal, Esprit, Exolon,
  Lords of Doom and Renegade fail in both. A fourth (150 more,
  `picks5.txt`, `disks5/`, `host16y` against `hatari5`): nothing that
  runs in Hatari fails here. F16 Combat Pilot and Slayer crash in both
  (white: a double bus fault) and hung the host build, a halted 68000
  running on (Musashi, fixed: esp32emu's Musashi README, 2026-12-01;
  on the Tab5 both now end "halted" at 98-102% speed, core 1 7%, the
  web page answering);
  New Zealand Story, Passing Shot, Beverly Hills Cop and Roller Coaster
  Rumbler share a loader (a trace decoder at $AA36, its bus error handler
  at $AB9C reading past 4 MB from $ABEA) that bombs or halts here and
  stays white in Hatari; Licence to Kill bombs and returns to the desktop
  here, white in Hatari; X-Out reaches its title here, black in Hatari.
  `flag.py` takes Hatari's bordered desktop for content: ~40 titles whose
  DESKTOP.INF opens a window are the same on both. The fix changed only
  New Zealand Story's pictures in the four surveys and the 50 and 60 Hz
  ones (green, its stack's writes into the palette, before; white as in
  Hatari now), the probes the same. On the Tab5
  (`board_pass.py` with the Pasti disks, TOS 1.62 at 50 Hz): Turrican,
  Toki, Rick Dangerous, Dungeon Master, Oids, Batman The Movie, Stunt Car
  Racer, Kick Off 2, Super Hang-On, Projectyle and Taipan as on the host,
  98-102% speed, core 1 ~40% in play (up to 83% while loading).
- **On the board:** status via the web API, screenshots via the console,
  the setup screen via `t x y` touches. Things that only the user can see
  (the panel itself, touch feel, audio) need them to check.
- **Touchpad** (Tab5, 2026-10-21, TOS 1.62 high resolution, `t x y ms x2
  y2` drags measured on screenshots): 180 panel pixels move the pointer
  97-100 ST pixels either way, slow or fast; a double tap anywhere opened
  C:, a tap and a drag moved its window. Two of the first drags (before the
  queue's lock) went wrong, 170 pixels the wrong way with a stray vertical
  move; the cause wasn't found (no Bluetooth device was connected, the
  console's 50 small `m` moves landed exactly), and twelve drags after it
  were right.
- Speed: on the Tab5 100%. On the MaTouch 59-61% on the TOS 2.06 desktop
  in high resolution (71 Hz) without the prefetch, 49-51% with it
  (2026-12-01, speaker-on builds); the first version, before the bus
  slots and the I/O waits, had 83-85% there and 77-81% with TOS 1.62.
  The ROM's reads in the callbacks' fast paths (2026-12-01; TOS runs
  from there, and every word went out of line into `slow_read16()`, in
  flash, 11% of core 1): 56-58% (the host's desktop 7% faster, the
  pictures and the 145 Pasti titles the same). Its profile then (an
  autostart build, `build-prof`, the console on the UART; core 0 89%
  idle): `m68k_execute` 31% (the jump table's load and call 15%, the
  cycle table's 8%: 256 KB and 64 KB in PSRAM against the S3's 32 KB data
  cache, the LCD's DMA reading PSRAM beside), the read callbacks 10%,
  `setjmp` 5% plus 2% (two a slice, the register windows spilled; a slice
  a line at least, 501 lines a frame), the line's end 3%, the MFP's events
  4%. Musashi's one `setjmp` a slice since (esp32emu's patch 0023):
  `setjmp` 2.6%, the desktop 39.4 -> 40.2-41.6 frames a second (60 s
  counts from the fps lines, two runs each; the 5 s lines' whole fps
  can't show it). Musashi's packed table (esp32emu's
  `CONFIG_M68K_PACKED_TABLE`, the S3's: a handler's offset and cycles in
  one word an opcode, one load instead of two): 45.2 frames a second,
  63-65%, `m68k_execute` 30% -> 26% of core 1; the 145 Pasti titles'
  pictures the same with and without it on the host. A 16-bit index an
  opcode into the distinct words instead (128 KB and 1968 words, 8 KB;
  2026-12-02) was slower: 41.6 frames a second against 45.2 in the same
  session, the second load waiting on the first. What's left there: the
  packed word's load 8.8% of core 1 and the handler's call 5.3% (its
  code through the 16 KB instruction cache), the ST's memory reads ~13%,
  its line's work ~10%. Flash and PSRAM at 120 MHz (esp32emu's
  `boards/matouch_120mhz`, 2026-12-02): 56.8-58.7 frames a second, 79-83%
  (two A/B runs, 45.1-45.2 at 80 MHz); clean through 20 min warm, 25 min
  from 41 C and 30 min from a cold power-on (35 -> 44 C), an 8 MB upload
  and download identical each time. Internal RAM 33.7 KB free (2.8 KB
  less), 4.8 KB at its lowest during an 8 MB upload.
- **Free disk space** (web page, under each drive): A: and B: from the
  floppy's FAT (`st_floppy_space()`, esp32emu's `diskspace`), counted at
  insert and on the emulation task a second after the drive's last write;
  C: the SD card's. Host: a blank disk 728064 free, TOS's DESKTOP.INF took
  one cluster; Tab5 (2026-10-21): a GEMBench disk 578560 of 728064.

- **ACSI** (2026-11-16, host build): HDDRIVER 13.02's demo image
  (`hddrdemo130_scsi.img` from hddriver.net) on ACSI 0 boots TOS 1.62 and
  2.06 (4 MB too): the driver lists "ACSI 0.0: EMU ACSI disk image", mounts
  C:, the folder is D:. A test program in its AUTO folder wrote 1080 bytes
  to C: (3 sectors, WRITE(6); the file matched byte for byte in the image)
  and wrote and read files on D:. HDDRIVER uses READ(6), INQUIRY in both
  forms and ICD's READ CAPACITY. Desktop at frame 248 (1.62) / 409 (2.06)
  with the demo's 10 s banner skipped, against 29 / 94 without images;
  floppies boot as before. An image put in while running is booted from at
  the next reset. Tab5 (2026-11-16): the image uploaded and inserted
  through the web API, Start by the console: TOS booted through HDDRIVER
  (57 sectors read), C: opened by a double click showed its files, the SD
  card's drive D:. MaTouch: flashed (sound on), the image inserted; booting
  it there not yet seen; its speed with sound on not measured.
- **AHDI 6.061** (Atari's own driver, 2026-11-16, host build; AHDI.PRG from
  atari-wiki.co.uk, HINSTALL from its AHDI 5.00 package; the whole story and
  the image's layout in `docs/hard-disks.md`): works with the
  ACSI emulation. An image made on the Mac (Atari root sector, one `GEM`
  partition, FAT16, 32766 sectors) mounts as C: with AHDI.PRG in a boot
  floppy's AUTO folder; but with the SD card's folder (always there on the
  boards) C: stays the folder, so the image must boot: HINSTALL (menu File,
  Install, drive C:, OK, OK; it needs `SHDRIVER.RAW` beside it, AHDI.PRG
  renamed) wrote its loader into the root sector ($1234) and
  `C:\SHDRIVER.SYS`. That image boots TOS 1.62 and 2.06 (4 MB too), the
  folder is D:, desktop at frame 110 (1.62). A test program writing 256 KB
  in 32 KB pieces: AHDI 13-16 frames (~1 MB/s, one 64-sector WRITE(6) a
  piece), reads 9-10; HDDRIVER 13.02's demo ~19 frames a piece (~70 KB/s:
  its demo writes slowly on purpose, "significantly slower than the full
  version"), reads 5. In scripted GEM dialogs a click shows ~20 frames
  later (the AES waits for a double click): click the next button after
  that, or it is lost. Tab5 (2026-11-16): that image (`AHDI6061.IMG`, 16 MB)
  uploaded and put in ACSI 0 through the web API, `POST /api/reset`: TOS
  1.62 booted through AHDI (94 reads), C: showed SHDRIVER.SYS, Save Desktop
  wrote C:\DESKTOP.INF (6 writes), the SD card D:.
- **New bootable ACSI disks** (2026-11-23): the web page offers 32, 128 and
  256 MiB with Atari's AHDI 6.061 from the local `roms/ahdi.img` flash
  partition or a bootable `st/AHDI.IMG` on the SD card. Setup makes 32 MiB on the
  selected ACSI drive. The host tested boot and a 256 KiB write/read on
  all sizes under TOS 1.62 and 2.06. The Tab5 and MaTouch both made and
  booted generated images with the second ACSI disk on D: and the SD
  folder on E:. Format and measurements are in `docs/hard-disks.md`.
- **ACSI's 2 GB** (2026-11-29, TODO's former item 2): the boards' `off_t`
  is 32 bits, exFAT's files aren't. Before esp32emu's FAT layer refused
  what `off_t` can't hold, inserting a 2-4 GB image would have stretched
  the file over the card's free space (`fseeko(SEEK_END)` got a negative
  size, FatFs a position near 2^64 in a file open for writing; read in
  FatFs's `f_lseek()`, not tried), a 4 GB + 1 MB one been taken for 1 MB.
  Now `acsi.c` refuses them ("over 2 GB, past what the board's files
  reach", the web's insert answers 422). On the Tab5, images made by FatFs
  directly (`f_expand()`, a test build's console commands, not kept): 2 GB
  - 512 bytes accepted (the drive row "2047 MB hard disk", the web list's
  size the same), its first, next-to-last and last sectors read through
  `acsi.c`'s paths, the last written and read back through FatFs, the
  others unchanged, one past the end refused; exactly 2 GB, 3 GB and 4 GB
  + 1 MB refused, their sizes unchanged after (FatFs's own), the web list
  showing their real sizes; all deleted from the web page. The host build
  took a sparse 3 GB image (3072 MB).
- **ACSI free space** (2026-11-23): the web drive rows show the totals
  for readable FAT partitions. Tested on Atari primary, ICD and XGM
  entries, DOS-style images and all three generated sizes. The scan
  uses the second FAT for Atari volumes with two copies and reruns
  between frames when writes settle.

## Clock

The IKBD follows the board's local clock, starting at 1980-01-01 while
the board time is unset. A clock set through TOS or IKBD advances with
monotonic elapsed time, so later network time adjustments leave it
alone. The GEMDOS timer patch for TOS 1.62 and 2.06 keeps its scheduler
counter and reads the IKBD clock for the GEMDOS date, time and disk
timestamps. The XBIOS patches convert correctly between the IKBD's
two-digit BCD year and the DOS year for 1980–2079. ROM signatures guard
the patches: they find their code in every TOS 1.62 and 2.06 language
TOSEC has (below). The folder drive (`gemdos.c`) dates the files the ST
writes by the same clock (since 2026-11-29): a created or written file
gets the IKBD clock's time as it closes (`utime()`, which the board's FAT
honours), one given a date by Fdatime keeps it, as TOS keeps it on its
own disks, and Dcreate's folders get the clock's time. Before, they had
the board's own time (a clock set on the ST, or not yet synced, didn't
show) and Fdatime's setting was ignored.

The host reproduced a boot before time sync and ran TOS at half its
usual frame rate. Both automatic clocks picked up the time change
without a reset and kept pace with wall time. Manual GEMDOS setters
returned the new values to immediate reads and held them across the
same simulated sync. An AHDI-booted guest probe checked GEMDOS and XBIOS
against each other while the guest's 200 Hz timer advanced.
The MaTouch with TOS 2.06 and the Tab5 with TOS 1.62 both passed the
guest probe against network-synchronized board time.

Every language (2026-11-29, TODO's first item): `host/clock_test.c`
(`make -C components/atari_st/host clock-test TOS_IMAGES="..."`) boots a
TOS with an AHDI disk on C: and a folder on D:, the board's time unset
until frame 1300 and the emulation at half the wall clock's pace, and
five times takes the CPU over (where no interrupt is being handled: TOS's
mask is 3) for GEMDOS's and XBIOS's date and time and a file written on
each drive, read back with Fsfirst: before the sync, after it, after
Tsetdate/Tsettime to 2066, after the board's time moved an hour, and
with Fdatime before Fclose. Every value must be the IKBD clock's (and
the IKBD clock where it should be). TOS 1.x's GEMDOS isn't reentrant: a
take-over while the desktop was inside a call finishes that call and
returns to the AES, so a probe that doesn't finish goes again. TOSEC's
TOS 1.62 DE, FR (three dumps), GB (two), SE and US and TOS 2.06 DE, FR,
GB (two), SE, RU (country 7), Swiss German (country 8) and US: all 25
checks right in each; before the folder drive's fix its file's date was
wrong in every probe of every image (this PC's time). On the Tab5 (`tools/clockprobe.py`, a
floppy whose AUTO folder runs the same rounds against A:, TOS's FAT, and
the SD folder as C:): German TOS 1.62 and French TOS 2.06 in the TOS
partitions, every value right against the board's synced time, 2066 set
by hand and Fdatime's dates kept on both drives.

TOS 1.00 and 1.02 (2026-12-24): their GEMDOS tick handler is 1.04's,
compiled longer (a `clr.w d0` before each word read, the 2 s count's
`blt.w` farther from the epilogue, `cmp.l #$c000` for `cmp.w`), and their
XBIOS decoding calls its BCD routine from nearer: `patch_clock()` takes
the blt.w's distance and finds the time and date words by their reads
and the midnight `clr.w`, `find_year_decode()` takes any distance with
both calls to one routine (the addresses as before in 1.04, 1.62, 2.05,
2.06 and both 3.06 images; 1.00's and 1.02's those their disassembly
gives).
Unpatched, 1.02 told the IKBD the time at boot (the folder drive's
start sets TOS's clock with Tsettime, then Tsetdate: 1.02's send Settime,
the first with the ROM's date, 1987-04-22), and from then the IKBD
clock was a guest-set one: it never followed the board's time.
1.00's Tsetdate and Tsettime store GEMDOS's words alone (1.02's call
Settime too): with the tick writing them from the IKBD clock a time set
by hand went in a second, so on TOS 1.00 (`gemdos.c`,
`words_set_clock()`) words the tick didn't write, a valid date and time,
set the IKBD clock (the tick's own since a reset kept, so TOS's boot
values don't count). `clock_test` (192 KB images, `CLOCK_MODEL`): 1.00
and 1.02 on the ST and 1.02 on the Mega ST pass, as 1.04, 1.62, 2.05 and
2.06 still do; 1.00 without the disk (its AHDI crashes there: ACSI
above), its folder on C:. Two of 1.0x's GEMDOS ways the test now
expects: their Fdatime turns the caller's DOSTIME into Intel order in
place (`ror.w #8` on both words, set or get: the D: file had C:'s
swapped date, 2059-09-07 for 1999-12-31) and their Fclose dates a written
file anew (C:'s file has the close time, Fdatime's lost); each Fdatime
gets the buffer afresh, and a time set by hand is read back a GEMDOS
tick later (25 ms). Before: 1.02 19 values wrong (11 on the Mega ST),
1.00 9 of its clock's and every file's.

## Open items

- The models (2026-12-16): the Mega STE's FPU socket; at 16 MHz its
  cached instructions to their own time (Musashi's M68K_BUS_SLOTS rounds
  each to 4 cycles: a runtime grid, an esp32emu change; GEMBench's real
  sets leave it 0-1% in the CPU tests), the slot waits inside an
  instruction (trap + rte 93 against Hatari's 100 without the cache), and
  the Tab5's core 1 at its limit at 16 MHz (98-102% on TOS 2.06's
  desktop). The ST's own GLUE (since 2026-12-24) in one wakeup state. The
  TT and the Falcon are sdltt's (its TODO.md, all done but the macOS
  mouse fix tried on another machine; sdlste's TODO.md the plan as it
  moved there).

- A Pasti image's titles at real speed only (a TOS-loaded
  game's files load as on a real drive). Among the 45 Pasti titles
  (Testing): Operation Wolf bombs, and doesn't start in Hatari either
  (black, its CPU in TOS at VBL 1500, as an STE with TOS 1.62).
  An .ST's sector still moves through the DMA whole at its end (the
  Pasti path's 16 bytes at a time not tried there: the surveys' timing).
- A 60 Hz frame held at 50 Hz from its line 233 (`vbprobe.py v60`'s 4
  "50 Hz 233-" cases, the lines' lengths right since 2026-11-30): Hatari
  still fetches on line 259, after the display's last line, and with 50
  Hz there doesn't reload the counter at line 260. `vbprobe.py coarse`'s
  4: a counter read while 60 Hz is set mid-line gives Hatari 2 bytes
  more (its count from the frequency at the read, it seems, not where
  the line's fetch began). Hatari's oddities with 60 Hz at a 50 Hz
  frame's line 62 (a part of line 63 shown, the next test's frames
  thrown) not followed.
- A palette write's place in its instruction is worked out for the
  common forms (MOVE, MOVEM, read-modify-write). The GLUE's and the
  counter's accesses still take an
  instruction's first data access (`st_access_cycle_in_line()`), right
  for the `move.b Dn,(An)` and `move.b (An),...` forms demos use.
- No FPU, no MIDI; of the Mega STE's own only the SCU, $FF8E21, the clock
  and the SCC (on the boards its lines lead nowhere: sdlste has them on
  TCP ports).
- ACSI images on the boards: up to 2 GB - 512 bytes (4194303 sectors,
  "2047 MB"; `off_t` has 32 bits there), larger ones refused ("ACSI's
  2 GB" above); the host build takes up to 2^32 sectors.
- README images: `setup.png` (the MaTouch's setup screen: two rows, no CPU
  choice there; checked identical to a capture on 2026-10-17; the old
  `setup-cpu.png` with a MaTouch CPU row is gone), `gembench.png` (8 MHz,
  host, TOS 2.06 medium: 99%), `gembench-16mhz.png` (16 MHz, host: 189%;
  both 2026-11-29, with the blitter's turns; an STE with its CPU at 16
  MHz, no longer shown), `gembench-megaste-16mhz.png` (the Mega STE at 16
  MHz with its cache, host: 147%, 2026-12-24, shown in its place),
  `tab5-setup.png`, `tab5-desktop.png` (the Tab5's whole 1280x720 picture).
- The floppy is Auto by default: a program's own loader at a real
  drive's speed (Highly Side's load ~66 s, as on Hatari, not 15), TOS's
  loads fast (Fast: 2 ms a sector; Real: TOS's too, Camels 14 s -> 50 s).
  The setup screen's Floppy row; Testing, "Floppy timing".
- Prince of Persia (the survey's copy: `\AUTO\POP.PRG`) wants TOS 1.x:
  its loader indexes its file names' table by D1.w after setting only
  D1's low byte, and TOS 2.06's trap dispatcher leaves the XBIOS
  handler's address there ($E01042 after Setscreen; 1.62 leaves 8), so
  it opens `$10301000`, TOS's scan of the name runs to $400000 and the
  68000 halts (a double bus fault). Hatari 2.6.1 with TOS 2.06 does the
  same, to the register (2026-12-01); the folder drive only takes 2.06's
  80 s hard disk wait away, so the halt comes sooner.
- Froggies Over the Fence's main menu at 60 Hz (a US TOS, the survey's):
  its sample player, armed from the main loop, comes 19 lines later each
  frame, and ~40 frames in its HBL handler takes $F2FE from past its table
  and reads $FFF2FE: bus errors down the stack, a double bus fault. Hatari
  does the same, the same instruction and address (VBL 8572 there, its
  menu loaded ~150 frames later than here; 2026-12-01). At 50 Hz it runs
  (a TOS copy whose os_conf says PAL: in its menu from frame ~7000).
- Turrican II's crack intro at 60 Hz (a US TOS): its full-screen VBL
  handler, ~290 lines from line 0, runs past its first frame (60 Hz,
  263 lines), starts ~15 lines late from then on and never catches up:
  the main loop never runs its fade-in (its text black), the top border
  stays shut. Hatari's catches up because its line 0 there is 224 cycles
  (high resolution written around its VBL event: `lenprobe.py hpulse50`,
  for some cycles and not others; not modelled). The rest of that frame
  matches Hatari to the cycle. At 50 Hz (os_conf PAL) it runs as
  Hatari's picture shows it (2026-12-01).
- Public on GitHub (`github.com/rlucencic/esp32ste`, pushed to `main`).
  Licence: MIT (`LICENSE`), like Musashi.

## Working with the user

- Expects changes built, flashed and checked on the board, then a short
  report of what was verified and what wasn't.
- Keep their private data (WiFi name, IP, SD card contents) out of anything
  meant for publishing.
