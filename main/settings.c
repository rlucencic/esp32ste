#include <stdbool.h>
#include "esp_log.h"
#include "nvs.h"
#include "settings.h"

#define NAMESPACE   "atari"

static const char *TAG = "settings";

settings_t settings;

/* What each model came with: the ST TOS 1.00 (1985), 1.02 (1987) and 1.04
 * (1989); the Mega ST 1.02 (its own: Mega TOS) and 1.04; the STE 1.62
 * (1990: 1.06 with its bugs fixed) and 2.06 (1991); the Mega STE 2.05
 * (1990, its own) and 2.06
 */
static const uint8_t st_tos[] = { TOS_100, TOS_102, TOS_104 };
static const uint8_t mega_st_tos[] = { TOS_102, TOS_104 };
static const uint8_t ste_tos[] = { TOS_162, TOS_206 };
static const uint8_t mega_ste_tos[] = { TOS_205, TOS_206 };

const uint8_t *settings_model_tos(int model, int *n)
{
    switch (model) {
    case SETTINGS_MODEL_ST:
        *n = sizeof(st_tos);
        return st_tos;
    case SETTINGS_MODEL_MEGA_ST:
        *n = sizeof(mega_st_tos);
        return mega_st_tos;
    case SETTINGS_MODEL_MEGA_STE:
        *n = sizeof(mega_ste_tos);
        return mega_ste_tos;
    default:
        *n = sizeof(ste_tos);
        return ste_tos;
    }
}

int settings_model_default_tos(int model)
{
    switch (model) {
    case SETTINGS_MODEL_ST:
    case SETTINGS_MODEL_MEGA_ST:
        return TOS_104;
    case SETTINGS_MODEL_MEGA_STE:
        return TOS_206;
    default:
#if CONFIG_ST_TOS_206
        return TOS_206;
#else
        return TOS_162;
#endif
    }
}

/* The memory each came with (the user's call, 2026-12-16: only those): the
 * 520 and 1040 ST, the Mega ST 1, 2 and 4, the 520, 1040 and 4160 STE, the
 * Mega STE 1, 2 and 4
 */
static const uint16_t st_ram[] = { 512, 1024 };
static const uint16_t ste_ram[] = { 512, 1024, 4096 };
static const uint16_t mega_ste_ram[] = { 1024, 2048, 4096 };

const uint16_t *settings_model_ram(int model, int *n)
{
    switch (model) {
    case SETTINGS_MODEL_ST:
        *n = sizeof(st_ram) / sizeof(st_ram[0]);
        return st_ram;
    case SETTINGS_MODEL_MEGA_ST:            /* (the same sizes: the Mega 1, 2 and 4) */
    case SETTINGS_MODEL_MEGA_STE:
        *n = sizeof(mega_ste_ram) / sizeof(mega_ste_ram[0]);
        return mega_ste_ram;
    default:
        *n = sizeof(ste_ram) / sizeof(ste_ram[0]);
        return ste_ram;
    }
}

uint16_t settings_model_ram_kb(int model, unsigned kb)
{
    int n;
    const uint16_t *r = settings_model_ram(model, &n);
    uint16_t best = r[0];
    for (int i = 1; i < n; i++) {
        unsigned d = r[i] > kb ? r[i] - kb : kb - r[i];
        unsigned b = best > kb ? best - kb : kb - best;
        if (d < b) {
            best = r[i];
        }
    }
    return best;
}

static bool model_has_tos(int model, int tos)
{
    int n;
    const uint8_t *t = settings_model_tos(model, &n);
    for (int i = 0; i < n; i++) {
        if (t[i] == tos) {
            return true;
        }
    }
    return false;
}

void settings_load(void)
{
    settings.model = SETTINGS_MODEL_STE;
    settings.tos = settings_model_default_tos(SETTINGS_MODEL_STE);
    settings.ram_kb = CONFIG_ST_RAM_KB;
    settings.resolution = -1;
    settings.floppy = SETTINGS_FLOPPY_AUTO;
    settings.video = SETTINGS_VIDEO_50HZ;  /* (the user's call, 2026-12-01: European titles) */

    nvs_handle_t h;
    if (nvs_open(NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    uint8_t u8;
    uint16_t u16;
    int8_t i8;
    /* (no "model" yet: an STE, as before the models) */
    if (nvs_get_u8(h, "model", &u8) == ESP_OK && u8 < SETTINGS_MODELS) {
        settings.model = u8;
    }
    settings.tos = settings_model_default_tos(settings.model);
    if (nvs_get_u8(h, "tos", &u8) == ESP_OK && u8 < TOS_IMAGES && model_has_tos(settings.model, u8)) {
        settings.tos = u8;
    }
    if (nvs_get_u16(h, "ram_kb", &u16) == ESP_OK &&
        (u16 == 512 || u16 == 1024 || u16 == 2048 || u16 == 4096)) {
        settings.ram_kb = u16;
    }
    settings.ram_kb = settings_model_ram_kb(settings.model, settings.ram_kb);
    if (nvs_get_i8(h, "rez", &i8) == ESP_OK && i8 >= -1 && i8 <= 2) {
        settings.resolution = i8;
    }
    /* ("cpu", the CPU row's 8 or 16 MHz until 2026-12-16: the model's now) */
    if (nvs_get_u8(h, "floppy", &u8) == ESP_OK && u8 <= SETTINGS_FLOPPY_REAL) {
        settings.floppy = u8;
    }
    if (nvs_get_u8(h, "video", &u8) == ESP_OK && u8 <= SETTINGS_VIDEO_60HZ) {
        settings.video = u8;
    }
    nvs_close(h);
}

void settings_save(void)
{
    nvs_handle_t h;
    if (nvs_open(NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "can't open NVS");
        return;
    }
    nvs_set_u8(h, "model", settings.model);
    nvs_set_u8(h, "tos", settings.tos);
    nvs_set_u16(h, "ram_kb", settings.ram_kb);
    nvs_set_i8(h, "rez", settings.resolution);
    nvs_set_u8(h, "floppy", settings.floppy);
    nvs_set_u8(h, "video", settings.video);
    nvs_commit(h);
    nvs_close(h);
}

static const char *const partitions[TOS_IMAGES] = { "tos162", "tos206", "tos100", "tos102", "tos104", "tos205" };
static const char *const names[TOS_IMAGES] = { "TOS 1.62", "TOS 2.06", "TOS 1.00", "TOS 1.02", "TOS 1.04",
                                              "TOS 2.05" };

const char *settings_tos_partition(void)
{
    return partitions[settings.tos < TOS_IMAGES ? settings.tos : TOS_162];
}

const char *settings_tos_name(int tos)
{
    return tos >= 0 && tos < TOS_IMAGES ? names[tos] : "TOS";
}
