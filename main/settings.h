#pragma once

#include <stdint.h>
#include "sdkconfig.h"

/* The Mega STE's 16 MHz only on the Tab5: the MaTouch has no time to spare
 * at 8 MHz (16 MHz ran at ~45% of real time), so there every model's
 * 68000 runs at 8 MHz
 */
#if CONFIG_IDF_TARGET_ESP32P4
#define SETTINGS_16MHZ 1
#else
#define SETTINGS_16MHZ 0
#endif

/* The machine (2026-12-16, the user's: the setup screen's Model row; the
 * CPU row went, the model sets the speed: the ST, the Mega ST and the STE
 * 8 MHz, the Mega STE 16 MHz). The Mega ST since 2026-12-24, last so the
 * NVS key's values stay (the row shows it after the ST: main.c)
 */
enum { SETTINGS_MODEL_ST, SETTINGS_MODEL_STE, SETTINGS_MODEL_MEGA_STE, SETTINGS_MODEL_MEGA_ST, SETTINGS_MODELS };

/* The TOS images, each in a flash partition of its name (settings_tos_
 * partition()). 0 and 1 the values the NVS key had before the models
 */
enum { TOS_162, TOS_206, TOS_100, TOS_102, TOS_104, TOS_205, TOS_IMAGES };

/* Machine settings kept in NVS (defaults from menuconfig) */
typedef struct {
    uint8_t model;          /* SETTINGS_MODEL_* */
    uint8_t tos;            /* TOS_*: one the model has (settings_model_tos()) */
    uint16_t ram_kb;        /* one the model has (settings_model_ram()) */
    int8_t resolution;      /* last desktop resolution: 0 low, 1 medium, 2 high, -1 none */
    uint8_t floppy;         /* floppy timing: SETTINGS_FLOPPY_FAST, _AUTO, _REAL */
    uint8_t video;          /* TOS's start: SETTINGS_VIDEO_50HZ (a European STE's), _60HZ (US) */
} settings_t;

enum { SETTINGS_FLOPPY_FAST, SETTINGS_FLOPPY_AUTO, SETTINGS_FLOPPY_REAL };
enum { SETTINGS_VIDEO_50HZ, SETTINGS_VIDEO_60HZ };

extern settings_t settings;

void settings_load(void);
void settings_save(void);

/* The model's TOS images, in the System row's order (*n of them); the
 * model's own when the setting isn't one of them
 */
const uint8_t *settings_model_tos(int model, int *n);
int settings_model_default_tos(int model);

/* The model's memory sizes in KB, the Memory row's order (*n of them), and
 * the one of them nearest kb
 */
const uint16_t *settings_model_ram(int model, int *n);
uint16_t settings_model_ram_kb(int model, unsigned kb);

/* Partition name of the chosen TOS (tos100, tos102, tos104, tos162,
 * tos205, tos206), and its "TOS x.xx"
 */
const char *settings_tos_partition(void);
const char *settings_tos_name(int tos);
