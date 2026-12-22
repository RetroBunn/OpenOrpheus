/* The engine's settings at start-up (src/engine/settings.h). */
#include "engine/settings.h"

#include <string.h>

#include "common/coverage.h"
#include "engine/pending.h"
#include "engine/prompts.h"
#include "platform.h"

/* The record's defaults (A3s.dll 0x234513F0): every byte past the names'
 * terminators is 0. */
static const oo_settings k_defaults = {
    1, 22050, 40, 100, 1, 0, 0,
    {'P', 'r', 'i', 'm', 'a', 'r', 'y', ' ', 'S', 'o', 'u', 'n', 'd', ' ', 'D', 'r', 'i', 'v', 'e', 'r', 0},
    {'M', 'i', 'c', 'r', 'o', 's', 'o', 'f', 't', ' ', 'S', 'o', 'u', 'n', 'd', ' ', 'M', 'a', 'p', 'p', 'e', 'r', 0},
};

/* The prompts the checks show (src/engine/pending.h). */
enum { PROMPT_CAPTION = 60, PROMPT_BAD_RATE = 68, PROMPT_OLD_DIRECTX = 69, PROMPT_OLD_SERVICE_PACK = 70,
       PROMPT_NO_DIRECTX = 71 };

static void wcopy(uint16_t *dst, const uint16_t *src)
{
    do *dst++ = *src;
    while (*src++);
}

static void wcat_ascii(uint16_t *dst, const char *src)
{
    while (*dst) ++dst;
    do *dst++ = (uint16_t)(uint8_t)*src;
    while (*src++);
}

static void wcopy_ascii(uint16_t *dst, const char *src)
{
    dst[0] = 0;
    wcat_ascii(dst, src);
}

static int wsame(const uint16_t *a, const uint16_t *b)
{
    for (; *a == *b; ++a, ++b)
        if (!*a) return 1;
    return 0;
}

/* A3s.dll 0x23417040: the devices' names, the first each driver listed
 * (DirectSound's only when its driver works). */
static void default_devices(oo_settings *s)
{
    wcopy(s->wave_device, oo_global_devices(0)->names[0]);
    if (*oo_global_direct_sound())
        wcopy(s->ds_device, oo_global_devices(1)->names[0]);
    else
        s->ds_device[0] = 0;
}

static void reset(oo_settings *s)
{
    memcpy(s, &k_defaults, sizeof *s);
    default_devices(s);
}

/* A3s.dll 0x23417090: a device's place in the list, or -1. A list whose
 * count is below 0 gives 0. */
static int32_t device_find(const uint16_t *name, const oo_device_list *list)
{
    const int32_t n = list->count;
    int32_t k = 0;
    if (n > 0)
        for (; k < n; ++k)
            if (wsame(list->names[k], name)) break;
    return k == n ? -1 : k;
}

/* OpenOrpheus's own sample rate, beside the original's four (8000, 11025,
 * 16000, 22050): 44100 Hz, which the configuration program offers (the
 * user's choice). The default stays 22050. */
enum { RATE_44100 = 44100 };

/* A3s.dll 0x23417100: whether the record is one the engine can use. Asking
 * for DirectSound when its driver does not work switches to Wave Out, with
 * a message. OpenOrpheus takes 44100 Hz too, which the original refuses
 * (and so falls back to all its defaults). */
static uint8_t settings_valid(oo_settings *s)
{
    OO_COVER("settings_valid");
    if (s->speech_on < 0 || s->speech_on > 1) return 0;
    if (s->rate != 22050 && s->rate != 11025 && s->rate != 8000 && s->rate != 16000 && s->rate != RATE_44100)
        return 0;
    if (s->sfx_volume < 0 || s->sfx_volume > 100) return 0;
    if (s->threshold < 0 || s->threshold > 100) return 0;
    if (s->muting != 0 && s->muting != 1) return 0;
    if (s->ds_muting != 0 && s->ds_muting != 1) return 0;
    if (s->output != 0 && s->output != 1) return 0;
    if (s->output == 1 && !*oo_global_direct_sound()) {
        OO_COVER("settings_valid/no_direct_sound");
        s->output = 0;
        oo_plat_alert(oo_prompt_text(PROMPT_NO_DIRECTX), oo_prompt_text(PROMPT_CAPTION), 0x10030);
    }
    return (uint8_t)((s->output == 1 ? s->ds_device[0] : s->wave_device[0]) != 0);
}

/* A3s.dll 0x23416EE0: the settings store's values over the record's. Its
 * room starts at 2 bytes and is never reset, so the first value, a 4-byte
 * one, is never read; each later one has the room of the size the one
 * before it gave. */
static void settings_read(oo_settings *s)
{
    static const char *const names[7] = {"Speech On/Off", "Sample Rate", "Sound Effects Volume",
                                         "Synthesis Threshold", "Muting Type", "Output Type", "DS Muting Type"};
    int32_t *const fields[7] = {&s->speech_on, &s->rate,   &s->sfx_volume, &s->threshold,
                                &s->muting,    &s->output, &s->ds_muting};
    uint16_t name[32];
    uint32_t size = 2, room;
    void *store;
    int k;

    OO_COVER("settings_read");
    *oo_global_direct_sound() = 0;
    store = oo_plat_settings_open();
    if (!store) return;
    OO_COVER("settings_read/store");
    for (k = 0; k < 7; ++k) {
        wcopy_ascii(name, names[k]);
        oo_plat_settings_query(store, name, fields[k], &size);
    }
    room = 512;
    wcopy_ascii(name, "Wave Out Dev Name");
    oo_plat_settings_query(store, name, s->wave_device, &room);
    room = 512;
    wcopy_ascii(name, "DirectSound Dev Name");
    oo_plat_settings_query(store, name, s->ds_device, &room);
    oo_plat_settings_close(store);
}

/* A3s.dll 0x234171F0: the devices each driver lists, the record checked
 * (its defaults when it does not check out), then whether its device plays
 * the rate it asks for: 8000 Hz becomes 11025 and 16000 Hz 22050 when it
 * does not, with a message. */
static void check_devices(oo_settings *s)
{
    oo_device_list *const wave = oo_global_devices(0), *const ds = oo_global_devices(1);
    const int32_t platform = oo_plat_os_platform();
    uint8_t plays_8000 = 0;
    int32_t k;

    OO_COVER("settings_check_devices");
    if (oo_plat_audio_driver_open(0) && oo_plat_audio_driver_list(0, wave)) {
        OO_COVER("settings_check_devices/wave_out");
        oo_plat_audio_driver_close(0);
    }
    if (oo_plat_audio_driver_open(1) && oo_plat_audio_driver_list(1, ds)) {
        if (ds->count == 102 || ds->count == 103) {
            OO_COVER("settings_check_devices/old_directx");
            oo_plat_alert(oo_prompt_text(platform == 2 ? PROMPT_OLD_SERVICE_PACK : PROMPT_OLD_DIRECTX),
                          oo_prompt_text(PROMPT_CAPTION), 0x10030);
        } else {
            OO_COVER("settings_check_devices/direct_sound");
            *oo_global_direct_sound() = 1;
        }
        oo_plat_audio_driver_close(1);
    }
    if (!settings_valid(s)) {
        OO_COVER("settings_check_devices/reset");
        reset(s);
    }
    *oo_global_plays_8000() = 0;
    *oo_global_plays_16000() = 0;
    k = s->output ? device_find(s->ds_device, ds) : device_find(s->wave_device, wave);
    if (k >= 0) {
        const int32_t caps = s->output ? ds->caps[k] : wave->caps[k];
        OO_COVER("settings_check_devices/found");
        if (caps & 1) {
            plays_8000 = 1;
            *oo_global_plays_8000() = 1;
        }
        if (caps & 2) *oo_global_plays_16000() = 1;
    }
    if (s->rate == 8000 && !plays_8000) {
        OO_COVER("settings_check_devices/not_8000");
        oo_plat_alert(oo_prompt_text(PROMPT_BAD_RATE), oo_prompt_text(PROMPT_CAPTION), 0x10030);
        s->rate = 11025;
    }
    if (s->rate == 16000 && !*oo_global_plays_16000()) {
        OO_COVER("settings_check_devices/not_16000");
        oo_plat_alert(oo_prompt_text(PROMPT_BAD_RATE), oo_prompt_text(PROMPT_CAPTION), 0x10030);
        s->rate = 22050;
    }
    /* OpenOrpheus's own: where the synthesis is to be the original's, 44100 Hz
     * is the original's highest rate, 22050, the other settings kept. The
     * original's synthesis takes an utterance's first block only up to 172
     * samples, half a period below 128 Hz at 44100 Hz, and would never speak. */
    if (s->rate == RATE_44100 && oo_plat_exact_synthesis()) {
        OO_COVER("settings_check_devices/exact_44100");
        s->rate = 22050;
    }
}

/* A3s.dll 0x23417440 */
void oo_settings_load(oo_settings *s, uint8_t from_store)
{
    OO_COVER("settings_load");
    if (*oo_global_settings_loaded()) return;
    reset(s);
    if (from_store) settings_read(s);
    check_devices(s);
    if (!settings_valid(s)) {
        OO_COVER("settings_load/reset");
        reset(s);
    }
    *oo_global_settings_loaded() = 1;
}

/* A3s.dll 0x23416C90. When there is no user folder the settings' and
 * lexicons' folders stay as they were. */
void oo_settings_folders(int32_t mode)
{
    uint16_t *const settings = oo_global_settings_folder(), *const lexicon = oo_global_lexicon_folder();
    uint16_t base[262];

    OO_COVER("settings_folders");
    oo_plat_engine_folder(oo_global_install_folder());
    if (mode == 2) {
        OO_COVER("settings_folders/beside");
        wcopy(settings, oo_global_install_folder());
        wcat_ascii(settings, "\\Settings");
        wcopy(lexicon, settings);
    } else if (oo_plat_user_folder(base)) {
        OO_COVER("settings_folders/user");
        wcopy(settings, base);
        wcat_ascii(settings, oo_plat_all_voices() ? "\\PlusSettings" : "\\Settings");
        wcopy(lexicon, base);
        wcat_ascii(lexicon, "\\Lexicon");
    }
    oo_plat_make_folder(settings);
    oo_plat_make_folder(lexicon);
}
