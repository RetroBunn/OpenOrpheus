/* The engine's settings, read at start-up: the settings record (the output
 * sample rate, the sound effects' volume, the audio device and its type),
 * checked against the audio devices there are, and the folders the engine
 * keeps its settings and the users' lexicons in. */
#ifndef OO_ENGINE_SETTINGS_H
#define OO_ENGINE_SETTINGS_H

#include <stdint.h>

/* The settings record (A3s.dll 0x2347B338, 0x41C bytes; its defaults at
 * 0x234513F0). The names are the values' names in the settings store. */
typedef struct oo_settings {
    int32_t speech_on;          /* +0x000 "Speech On/Off", 0 or 1 (1) */
    int32_t rate;               /* +0x004 "Sample Rate": 8000, 11025, 16000 or 22050 (22050) */
    int32_t sfx_volume;         /* +0x008 "Sound Effects Volume", percent (40) */
    int32_t threshold;          /* +0x00C "Synthesis Threshold", 0 to 100 (100) */
    int32_t muting;             /* +0x010 "Muting Type", 0 or 1 (1) */
    int32_t output;             /* +0x014 "Output Type": 0 Wave Out, 1 DirectSound (0) */
    int32_t ds_muting;          /* +0x018 "DS Muting Type", 0 or 1 (0) */
    uint16_t ds_device[256];    /* +0x01C "DirectSound Dev Name" ("Primary Sound Driver") */
    uint16_t wave_device[256];  /* +0x21C "Wave Out Dev Name" ("Microsoft Sound Mapper") */
} oo_settings;

/* The devices one of the original's audio libraries lists (its AudioEnum):
 * Wave Out's at A3s.dll 0x23479F08, DirectSound's at 0x2347BEA0. */
typedef struct oo_device_list {
    int32_t count;              /* the devices; DirectSound's library gives 102 or 103 when DirectX is too old */
    uint16_t names[10][256];
    int32_t caps[10];           /* 1: the device plays 8000 Hz, 2: it plays 16000 Hz */
} oo_device_list;

/* Fill the settings record, once (later calls do nothing): its defaults,
 * then, when asked, the settings store's values; then the devices listed
 * and the record checked against them. A record that does not check out
 * goes back to its defaults. A3s.dll 0x23417440. */
void oo_settings_load(oo_settings *s, uint8_t from_store);

/* The engine's folder, and the folders for its settings (the voice lists)
 * and the users' lexicons: in mode 2 (the original's pen-drive edition)
 * both are the engine's folder's Settings; otherwise its user folder's
 * PlusSettings (Settings in the formant-only edition) and Lexicon. Both are
 * made if missing. A3s.dll 0x23416C90. */
void oo_settings_folders(int32_t mode);

#endif
