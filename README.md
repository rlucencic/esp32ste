<h1 align="center">esp32ste</h1>

<p align="center">
  <b>An Atari ST, Mega ST, STE or Mega STE on a 7-inch ESP32-S3 touch-screen board or an M5Stack Tab5.</b><br>
  68000 at 8 MHz (the Mega STE's 16 MHz on the Tab5), TOS 1.00 to 2.06, up to 4 MB, floppies, hard disk, ACSI hard disk images, Bluetooth keyboard and mouse, the touch screen as a touchpad.
</p>

<p align="center">
  <img alt="ESP32-S3" src="https://img.shields.io/badge/ESP32--S3-N16R8-e7352c">
  <img alt="ESP32-P4" src="https://img.shields.io/badge/ESP32--P4-M5Stack%20Tab5-e7352c">
  <img alt="ESP-IDF" src="https://img.shields.io/badge/ESP--IDF-v5.5-blue">
  <img alt="LVGL" src="https://img.shields.io/badge/LVGL-9.4-5e48e8">
  <img alt="68000" src="https://img.shields.io/badge/CPU-Musashi%2068000-555">
  <img alt="MIT licence" src="https://img.shields.io/badge/licence-MIT-green">
</p>

<p align="center">
  <b>Work in progress:</b> not everything has been tested, and games and demos may or may not
  work satisfactorily.
</p>

<p align="center">
  <img src="docs/images/setup.png" width="49%" alt="Setup screen: TOS and memory choice, WiFi, Bluetooth and floppy buttons">
  <img src="docs/images/gembench.png" width="49%" alt="GEMBench 6.31 at 8 MHz: 99% of a real STE">
  <br>
  <img src="docs/images/gembench-megaste-16mhz.png" width="49%" alt="GEMBench 6.31 on the Mega STE at 16 MHz with its cache: 147% of a real STE">
  <br>
  <sub>GEMBench 6.31 against its reference STE (TOS 2.06, medium resolution, blitter on,
  1 MB): 99% at 8 MHz, the 68000 and the blitter timed as on a real ST, and the Mega STE
  at 16 MHz with its cache 147%, every test within 3% of the real Mega STE in GEMBench's
  own reference sets.</sub>
</p>

esp32ste turns the Makerfabs MaTouch ESP32-S3 Parallel TFT with Touch 7", or an
M5Stack Tab5, into an Atari STE. The ST picture fills the screen's height, a Bluetooth
keyboard and mouse stand in for the ST's own (the touch screen can be a
touchpad for the mouse), the microSD card is hard disk
C:, and floppy disk images go in drives A: and B:. A setup screen on the
touch panel, and a web page on your network, handle everything else.

It's the sibling of [esp32mac](https://github.com/rlucencic/esp32mac)
(Macintosh Plus, SE, Classic),
[esp32mac2](https://github.com/rlucencic/esp32mac2) (Macintosh LC and II,
Tab5 only), [esp32mac3](https://github.com/rlucencic/esp32mac3) (Macintosh
LC II and LC III, Tab5 only),
[esp32oric](https://github.com/rlucencic/esp32oric) (Oric Atmos and Oric-1),
[esp32cpc](https://github.com/rlucencic/esp32cpc) (Amstrad CPC),
[esp32pcw](https://github.com/rlucencic/esp32pcw) (Amstrad PCW 8256 and 8512),
[esp32zx](https://github.com/rlucencic/esp32zx) (ZX Spectrum),
[esp32cbm](https://github.com/rlucencic/esp32cbm) (Commodore 64 and 128),
[esp32xl](https://github.com/rlucencic/esp32xl) (Atari 800XL and 130XE),
[esp32msx](https://github.com/rlucencic/esp32msx) (MSX1 and MSX2),
[esp32gs](https://github.com/rlucencic/esp32gs) (Apple IIGS),
[esp32coco](https://github.com/rlucencic/esp32coco) (Tandy Color Computer 2
and 3),
[esp32pc](https://github.com/rlucencic/esp32pc) (IBM PC/XT and PC/AT),
[esp32ql](https://github.com/rlucencic/esp32ql) (Sinclair QL),
[esp32electron](https://github.com/rlucencic/esp32electron) (Acorn Electron) and
[esp32ami](https://github.com/rlucencic/esp32ami) (Amiga 500, 2000 and 600);
all are built on the shared runtime
[esp32emu](https://github.com/rlucencic/esp32emu).

## Features

**The machine**
- Four models, chosen on the setup screen with the TOS and memory each came with:
  - **ST**: TOS 1.00, 1.02 or 1.04, 512 KB or 1 MB; no blitter, DMA sound
    or STE video registers, 3-bit colours, and the ST's own video timing:
    its borders open where an ST's do, not an STE's
  - **Mega ST**: TOS 1.02 or 1.04, 1, 2 or 4 MB; the ST with the blitter and
    a battery clock, which TOS reads at boot and sets with the time
  - **STE**: TOS 1.62 or 2.06, 512 KB, 1 MB or 4 MB
  - **Mega STE**: TOS 2.05 or 2.06, 1, 2 or 4 MB; its 68000 at **16 MHz**
    (8 MHz when a program asks for it through its control register); the
    battery clock too, and its second serial chip (two more serial ports
    for TOS and programs, with nothing connected on the boards)
- 68000 ([Musashi](https://github.com/kstenerud/Musashi) core) at **8 MHz**. The Mega STE's
  16 MHz runs the CPU faster while the rest of the machine keeps the STE's
  timing: with its 16 KB cache, code and data it holds run at 16 MHz,
  while writes and what it misses wait for the 8 MHz bus, as on a real
  one (GEMBench within 3% of a real Mega STE's at 8 MHz and at 16 MHz,
  with and without the cache). The MaTouch has no time to spare for it
  and stays at 8 MHz
- Real-time speed at 8 MHz: 100% on the Tab5, about 80–85% on the MaTouch
- Low, medium and high resolution on one screen, like a multisync monitor;
  Set Preferences offers all three, and the last one is remembered
- Blitter, YM2149 and STE DMA sound, MFP 68901, IKBD with the clock set from the internet
- The STE's hardware scrolling (video base, fine scroll, line offset) and
  colours changed from line to line (raster effects); the panel follows a
  scrolling screen at about 24 pictures a second (every second frame) on
  the Tab5

**Disks**
- **Hard disk C:** the SD card, at file level: copy programs onto the card
  from any computer, no disk image or driver needed
- **Floppy drives A: and B:** `.ST` and `.MSA` images (read and written:
  an MSA is packed again a moment after the ST stops writing) and `.STX`
  (Pasti) images of copy-protected originals, with a WD1772 controller
  that TOS can format disks on.
  The disk turns as a real one does (spin-up, sectors coming round, as
  Hatari times them) for a program's own loader, while TOS's loads stay
  quick: the setup screen's Floppy row (Auto) also offers Fast and Real
- **ACSI hard disks 0 and 1:** raw images of a whole disk (`.IMG`, `.HD`, as
  Hatari and the MiSTer use them), read and written, in the same folder.
  With a hard disk driver on the image (AHDI, HDDRIVER, ICD, PPDriver) TOS
  boots from it and the driver's partitions take C: onward; the SD card then
  moves to the next free letter. Images are looked for at a reset; the boot
  image goes on ACSI 0 (TOS 1.62 waits 10 s for a drive 0 that isn't there)
- The web page shows used and free space for the FAT partitions it can
  read on each mounted ACSI disk.
- **New disks** from the setup screen and web page. Floppies are 720 KiB
  `.ST` images. To create bootable ACSI disks, flash a local copy of
  Atari's AHDI 6.061 from `roms/ahdi.img`, or upload a bootable `AHDI.IMG`
  to the SD card and reload the web page. Choose 32, 128 or 256 MiB
  in the web page, or use **New** on an ACSI drive in setup for 32 MiB.
  [Hard disk setup and template instructions](docs/hard-disks.md)
- A disk in A: at power-on boots, as games expect

**Around it**
- **Setup screen** before the ST starts, and any time while it runs (hold
  the top-right corner for 2 seconds): WiFi, Bluetooth pairing, TOS, RAM,
  CPU speed (Tab5), floppy timing, floppy disks, reset
- **Bluetooth keyboard and mouse** (BLE HID), with battery levels; on the
  Tab5 also M5Stack's Tab5 Keyboard
- **The touch screen as a touchpad**, on both boards, for when there's no
  mouse at hand (a Bluetooth mouse is the better way): drag a finger
  anywhere to move the pointer, tap to click where it points, tap and
  touch again to drag, hold still half a second for the right button
- **Web page** at `http://atari-ste.local`: drop floppy images, hard disk
  images or ZIP archives onto it to put them on the SD card. The page shows
  transfer progress and live status for the machine, drives, board and
  Bluetooth devices.
- **Sound** on the board's speaker: on the Tab5 its built-in one (on by
  default), on the MaTouch an optional speaker on its amplifier output
  (`menuconfig`)
- **Clock** follows the board's local time, including when network time
  arrives after TOS starts. A clock set inside TOS keeps its own time.

<p align="center">
  <img src="docs/images/web-disks.png" width="80%" alt="Atari STE web page with ACSI free space, disk uploads and a hard disk size selector">
  <br><sub>The web page (example data)</sub>
</p>

## Hardware

| | Makerfabs MaTouch ESP32-S3 7" | M5Stack Tab5 |
|---|---|---|
| Chip | ESP32-S3-WROOM-1-N16R8: 16 MB flash, 8 MB octal PSRAM | ESP32-P4 (RISC-V, 360 MHz): 16 MB flash, 32 MB PSRAM; an ESP32-C6 for WiFi and Bluetooth |
| Screen | 7" 1024×600 RGB, GT911 capacitive touch | 5" 1280×720 MIPI-DSI, capacitive touch, held landscape |
| Storage | microSD card (FAT32 or exFAT) | microSD card (FAT32 or exFAT) |
| Input | any BLE keyboard and mouse; the touch screen as a touchpad | any BLE keyboard and mouse, or the Tab5 Keyboard; the touch screen as a touchpad |
| Sound | a speaker on the MAX98357A output (optional, `menuconfig`) | the built-in speaker (ES8388) |

On the MaTouch the ST picture is 960×600, on the Tab5 1152×720 (high
resolution: 640×400 shown 1.8 times), centred on the panel. The setup
screen is the same on both, laid out for each panel; the Tab5's has the CPU
speed choice too.

<p align="center">
  <img src="docs/images/tab5-setup.png" width="49%" alt="The setup screen on the Tab5's 1280×720 panel: TOS, memory and CPU speed choice">
  <img src="docs/images/tab5-desktop.png" width="49%" alt="The ST's high-resolution desktop on the Tab5, 1152×720 between black borders">
  <br><sub>On the M5Stack Tab5: the setup screen, and the ST's desktop on the whole 1280×720 picture</sub>
</p>

## Getting started

### 1. What you need

- [ESP-IDF](https://github.com/espressif/esp-idf) v5.5 (developed with v5.5.6)
- TOS ROM images, which are copyrighted and **not included**: dumps of your
  own machines' TOS. Put them in `roms/` as `tos100.img`, `tos102.img`,
  `tos104.img` (192 KB each, the ST's), `tos162.img`, `tos206.img` (256 KB,
  the STE's) and `tos205.img` (256 KB, the Mega STE's; it uses `tos206.img`
  too). Any of them is enough: the setup screen offers every model, and a
  TOS that isn't there says so (`roms/README.md`).
- A microSD card, FAT32 or exFAT
- [esp32emu](https://github.com/rlucencic/esp32emu), the shared board runtime, checked out next to
  this project (`../esp32emu`)

### 2. Build and flash

```sh
git clone https://github.com/rlucencic/esp32emu.git     # the shared runtime, next to it
git clone https://github.com/rlucencic/esp32ste.git && cd esp32ste
idf.py build
idf.py -p /dev/cu.usbmodem… flash      # app and both TOS images

# or for the M5Stack Tab5 (its own build folder and settings):
idf.py -B build-tab5 -DIDF_TARGET=esp32p4 -DSDKCONFIG=build-tab5/sdkconfig build
idf.py -B build-tab5 -DIDF_TARGET=esp32p4 -DSDKCONFIG=build-tab5/sdkconfig -p /dev/cu.usbmodem… flash
```

Later updates only need `idf.py -p … app-flash` (on the Tab5 with the same
`-B build-tab5 …` options). The Tab5 keeps the ST's settings and disks in its
own flash; WiFi networks are remembered by its ESP32-C6.

### 3. First start

1. The board starts on the **setup screen**. Tap **WiFi** to join your
   network: the clock is set from the internet, and the web page becomes
   reachable.
2. Tap **Bluetooth**, put your keyboard or mouse into pairing mode, and tap
   it in the list. Paired devices reconnect by themselves from then on.
3. Choose **TOS**, **memory** and, on the Tab5, the **CPU** speed, then tap **Start**.

## Using it

| To | Do |
|---|---|
| Get back to the setup screen | Hold the top-right corner of the screen for 2 s |
| Use the mouse without one | The touch screen is a touchpad: drag a finger anywhere to move the pointer, tap to click, tap and touch again to drag, hold still for half a second for the right button |
| Change the model, TOS or RAM | On the setup screen; **Restart** applies it |
| Insert a disk image | Setup screen → **Disks** → **Insert** on the drive, or **Insert into…** on the web page |
| Make a blank floppy | Setup screen → **Disks** → **New** on A: or B: |
| Make a bootable hard disk | Setup screen → **Disks** → **New** on ACSI 0 or 1, or choose a hard disk size on the web page. Requires an [AHDI template](docs/hard-disks.md). |
| Copy disk images from a computer | Open `http://atari-ste.local` and drop them onto the page (ZIP files are unpacked) |
| …or from the command line | `curl -T game.st http://atari-ste.local/disks/` |
| Use programs from the SD card | Copy them anywhere on the card; they're on drive C: |

Disk images live in the `st` folder on the SD card, the ST's own (until
2026-11-17 `floppies`, shared with the Archimedes and the Amiga: esp32emu's
`tools/sd_folders.ps1 E:\` moves an older card's files into each machine's
folder). The inserted disks are remembered across restarts.

<p align="center">
  <img src="docs/images/tab5-disks.png" width="60%" alt="Tab5 Disks screen with Insert, New and Eject controls for two floppy drives and two ACSI drives">
</p>

## Configuration

`idf.py menuconfig` → **Atari STE emulator**:

| Option | Default | |
|---|---|---|
| TOS, RAM | 1.62, 1 MB | Starting values; the setup screen's choice is remembered |
| Monochrome monitor | off | Start in high resolution |
| Offer all resolutions | on | Low, medium and high in Set Preferences |
| SD card as hard disk C: | on | Optionally only a folder of the card; boot from C: |

and → **Emulator board** (the shared runtime):

| Option | Default | |
|---|---|---|
| WiFi, setup screen | on | Time zone for the clock (POSIX TZ) |
| Start by itself | off | Countdown on the setup screen |
| Web page, network name | on, `atari-ste` | `http://<name>.local` |
| BLE keyboard and mouse | on | Mouse speed divider |
| Sound on the speaker | MaTouch off, Tab5 on | Volume; on the MaTouch it moves the console to the UART port |

## How it works

```mermaid
flowchart LR
  subgraph core1 [Core 1]
    EMU["Emulation<br>68000 · MFP · shifter · blitter<br>WD1772 · YM2149 · DMA sound · IKBD"]
  end
  subgraph core0 [Core 0]
    PRES[Presenter<br>ST screen → 960×600 / 1152×720]
    UI[Setup screen<br>LVGL]
    NET[WiFi · web page · mDNS]
    BLE[Bluetooth HID · touchpad]
  end
  PSRAM[(PSRAM<br>ST RAM · framebuffer)]
  SD[(microSD<br>C: · st/)]
  EMU <--> PSRAM
  PRES --> LCD[1024×600 or 1280×720 panel]
  PSRAM --> PRES
  BLE -- keys, mouse --> EMU
  EMU <--> SD
  NET <--> SD
```

- **`components/atari_st`**: the STE, platform independent. It also builds
  on a desktop (`components/atari_st/host`) for testing with scripted mouse
  and keyboard input, screenshots and CPU traces.
- **`main`**: the STE on the board: memory, TOS, settings, keyboard map,
  floppy drives and status.
- **[esp32emu](https://github.com/rlucencic/esp32emu)** (shared with
  [esp32mac](https://github.com/rlucencic/esp32mac),
  [esp32mac2](https://github.com/rlucencic/esp32mac2),
  [esp32mac3](https://github.com/rlucencic/esp32mac3),
  [esp32cpc](https://github.com/rlucencic/esp32cpc),
  [esp32pcw](https://github.com/rlucencic/esp32pcw),
  [esp32zx](https://github.com/rlucencic/esp32zx),
  [esp32cbm](https://github.com/rlucencic/esp32cbm),
  [esp32xl](https://github.com/rlucencic/esp32xl),
  [esp32msx](https://github.com/rlucencic/esp32msx),
  [esp32gs](https://github.com/rlucencic/esp32gs),
  [esp32coco](https://github.com/rlucencic/esp32coco),
  [esp32pc](https://github.com/rlucencic/esp32pc),
  [esp32ql](https://github.com/rlucencic/esp32ql),
  [esp32electron](https://github.com/rlucencic/esp32electron) and
  [esp32ami](https://github.com/rlucencic/esp32ami)): the board runtime for
  both boards (display, touch, SD card, WiFi, Bluetooth, setup screen, web
  page, serial console; on the Tab5 its ESP32-C6 radio, keyboard and
  charging) and the 68000 core, Musashi from
  [evansm7's fork](https://github.com/evansm7/Musashi) with static opcode
  tables and the 68000 bus error frame.

On the Tab5 the Mega STE's 68000 runs faster than the rest of the machine: per scanline
it gets the STE's 8 MHz worth of cycles times the CPU speed, while video,
timers, sound, the blitter and the floppy keep counting the STE's bus cycles.

TOS is patched in RAM, with every patch checked against the expected bytes:
all resolutions in Set Preferences, no ACSI boot scan when C: is the SD card
and no hard disk image is in, no wait for hard disks to spin up, and no ROM
checksum test. Drive C: works at GEMDOS level through a small cartridge
program (EMUDRIVE.TOS in TOS's Cartridge window), so programs on the SD card
run without a disk image or hard disk driver. Hard disk images sit on the ACSI
bus behind the same DMA chip as the floppies; the 6-byte ACSI commands and
ICD's extended ones (READ CAPACITY, 10-byte READ and WRITE) are answered.

## Development

```sh
make -C components/atari_st/host                     # desktop build of the STE
components/atari_st/host/build/st_host roms/tos206.img 600 out.ppm 1024
ST_CPU=16 components/atari_st/host/build/st_host roms/tos206.img 600 out.ppm   # the 68000 at 16 MHz
ST_MODEL=st components/atari_st/host/build/st_host roms/tos104.img 600 out.ppm  # an ST (or megaste)

python ../esp32emu/tools/emu_console.py /dev/cu.usbmodem… lcd screen.png   # screenshot of the panel
python ../esp32emu/tools/emu_console.py /dev/cu.usbmodem… log 10           # board log
curl http://atari-ste.local/api/status                        # live status as JSON
```

`CLAUDE.md` has the details: architecture, memory budget, debugging options
and the lessons learned along the way.

## Limitations

- The M5Stack Tab5 port is new: GEMBench runs there in real time at 8 MHz,
  and the Mega STE at 16 MHz keeps real time on TOS 2.06's desktop with
  no time to spare; sound, touch, Bluetooth and the Tab5 Keyboard have
  not been tried on it by hand yet.
- A `.STX` (Pasti) image takes written sectors (kept in a hidden file
  beside it) but can't be formatted.
- No FPU or MIDI; of the Mega STE's own hardware only its control
  registers, its clock, its serial chip and its 16 MHz bus and cache. Its VME
  network card is sdlste's only (the boards have no network for it).
  The serial ports (every model's Modem 1, the Mega STE's serial chip's
  two) aren't connected to anything on the boards.
- The Megas' clock is the machine's one clock (the keyboard's too): it
  follows the board's time, and a time set on the Mega stays set as long
  as the emulator runs.
- On the MaTouch, about 50% of real speed on the high-resolution desktop
  and less in colour, so games and demos run slow there; it stays at
  8 MHz. The Tab5 keeps 100% at 8 MHz, and at 16 MHz 98-102% on the
  desktop.
- The Mega STE's 16 MHz (Tab5) changes a program's timing as on a real
  one: games and demos that count on an 8 MHz 68000 can misbehave.
- The ST and Mega ST have one of a real ST's four video timings (the
  wakeup state Hatari uses by default): a demo that only works in another
  one won't open its borders here either.
- TOS 1.00 can't start Atari's AHDI 6.061 from a hard disk image: the
  driver puts memory it adds for TOS 1.00 over its own boot loader and
  crashes. Use TOS 1.02 or later with that driver.

## Roadmap

See [TODO.md](TODO.md) for proposed work and how to verify it.

## Credits

- [Musashi](https://github.com/kstenerud/Musashi) by Karl Stenerud (MIT
  licence), via Matt Evans' [fork](https://github.com/evansm7/Musashi) for
  embedded use
- [LVGL](https://lvgl.io) for the setup screen
- [ESP-IDF](https://github.com/espressif/esp-idf) and NimBLE
- The Atari ST community's documentation of the hardware, and
  [Hatari](https://www.hatari-emu.org) as the reference for how it behaves

## Licence

[MIT](LICENSE). The Musashi core in esp32emu is MIT licensed too (see
`../esp32emu/components/musashi/musashi/readme.txt`). LVGL (MIT) and ESP-IDF (Apache 2.0)
are fetched at build time and keep their own licences.

Atari, ST and TOS are trademarks of their respective owners. This project
contains no Atari code; you need your own TOS ROM images.
