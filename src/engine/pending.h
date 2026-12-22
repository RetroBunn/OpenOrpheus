/*
 * pending.h - the original's data that decompiled code uses: its globals
 * (the settings record, the channels, the caches, the install description)
 * and its constant tables and texts (the default parameters and units, the
 * method tables, the prompts' English texts, the product's defaults).
 *
 * No original function is called from C any more. In the hybrid build
 * hybrid/hybrid.c gives each accessor the original's own memory, so that
 * the original code still running there sees the same state; a standalone
 * engine needs C definitions of the same data in their place.
 */
#ifndef OO_ENGINE_PENDING_H
#define OO_ENGINE_PENDING_H

#include <stdint.h>

#include "engine/channel.h"
#include "engine/params.h"

#ifdef __cplusplus
extern "C" {
#endif





/* Original globals, until the engine's global state is decompiled. */
int32_t oo_global_rate(void);       /* output sample rate (A3s.dll 0x2347B33C) */
int32_t oo_global_sfx_volume(void); /* sound-effect volume, percent (A3s.dll 0x2347B340) */
int32_t oo_global_join_rule(void);   /* rule for the kind of join, never set: 0 (A3s.dll 0x2346EA14) */
struct oo_window *oo_global_window(void); /* the fades' window (src/audio/fade.h, A3s.dll 0x2347D704) */
const oo_segment *oo_global_no_segment(void); /* stands in for a missing neighbour (A3s.dll 0x23451E38) */
/* The unit search's constants (src/synth/select.c) around the blank segment:
 * 12 parameter words for a position without a rule (0x23451DF4, the blank
 * segment's own), a candidate with none (0x23451E0C: 1 segment from -1),
 * then oo_global_default_unit and oo_global_no_segment. The search steps
 * off the blank segment onto the 56 bytes either side of it, as the
 * original does: these four must be one block, 0x23451DF4 to 0x23451E8F of
 * the original's .data, with its bytes. */
const uint16_t *oo_global_no_params(void);
const uint8_t *oo_global_no_candidate(void);
const int16_t *oo_global_default_params(void); /* 15 unit parameters before a unit's (A3s.dll 0x23451AD0) */
const oo_unit_record *oo_global_default_unit(void); /* stands in for the units with no_units (A3s.dll 0x23451E14) */
const oo_source *oo_global_default_source(void); /* the formant synthesiser's default source (A3s.dll 0x23451A30) */

/* The formant synthesiser's resonator tables (struct oo_res_tables in
 * src/synth/fsynth.h), shared by every channel (A3s.dll 0x2346E994). */
struct oo_res_tables *oo_global_res_tables(void);

/* The voice data (src/engine/voicedata.h): the voice list's entries (the
 * pointer at A3s.dll 0x2346E978, in the list object at 0x2346E758), the
 * three file caches (0x23483EE8 voice files, 0x2348D078 .tts files,
 * 0x23496208 .exc files) and their lock (the pointer at 0x23483E34, NULL
 * before start-up). */
struct oo_voice_entry *oo_global_voices(void);
struct oo_cached_file *oo_global_voice_files(void);
struct oo_cached_file *oo_global_tts_files(void);
struct oo_cached_file *oo_global_exc_files(void);
void *oo_global_data_lock(void);

/* The voice list (src/engine/voicedata.h, A3s.dll 0x2346E758), made at
 * start-up. */
struct oo_voice_list *oo_global_voice_list(void);


/* (?) What the formant tracks point at (A3s.dll 0x23451338): 100, 250,
 * 500, 1500, 2500 as 16-bit words. */
const oo_track_rec *oo_global_track_defaults(void);
/* The unit search's tree, one for the whole engine (A3s.dll 0x2347FA80, src/synth/select.h). */
struct oo_tree *oo_global_tree(void);

/* The text classes' method tables (src/text/symbols.h): an object's
 * first word, which says its class and which original code still calls
 * through. The original's: ISYMBOL 0x23444DAC, TEXTS 0x23444DD0, GRAMMAR
 * 0x23444DF4, PHONEME 0x23444E18, PROSODY 0x23444E3C. */
const void *oo_global_vtable(int32_t cls);
int32_t oo_global_language_count(void); /* languages installed (A3s.dll 0x234802E8) */
int32_t oo_global_language_id(int32_t language); /* an installed language's id, e.g. 1 for 00001.tts (A3s.dll 0x234802F0, 140 bytes each) */

/* The folders the language files are found in (src/engine/voicedata.c):
 * the engine's, without a final backslash (A3s.dll 0x2347D2D0), and the
 * user's lexicons, %APPDATA%\Orpheus\Lexicon (0x2347B758), both set at
 * start-up; and the .tts and .exc files' folders made from them
 * (0x234839A0 and 0x23483BA8, 260 characters each), empty until
 * oo_language_folders_init. */
uint16_t *oo_global_install_folder(void);
uint16_t *oo_global_lexicon_folder(void);
uint16_t *oo_global_tts_folder(void);
uint16_t *oo_global_exc_folder(void);

/* The engine's folder, ending in a backslash: its audio DLL, its settings
 * files and the SFX folder are found from it (A3s.dll 0x2347FACA). */
const uint16_t *oo_global_folder(void);
const int16_t *oo_global_default_shape(void); /* the default source's 18 steps (A3s.dll 0x23451A3C) */

/* The open channels by number, 0 to 32, NULL where none is (A3s.dll
 * 0x23456410, filled by TTSOpen); how many are open (0x2346E528) and one
 * past the highest in use (0x2346E52C); whether the engine thread runs
 * (0x2346E525, set by TTSStartUp). */
struct oo_channel **oo_global_channels(void);
uint32_t *oo_global_open_channels(void);
uint32_t *oo_global_channel_limit(void);
uint8_t *oo_global_engine_running(void);

/* What TTSGetInstallDesc gives (A3s.dll 0x2347FAB8, filled at start-up;
 * src/engine/install.h), the product's defaults (0x23451E70), and the
 * engine's own lock, a critical section (A3s.dll 0x2346E51C). */
struct oo_install_desc *oo_global_install_desc(void);
const struct oo_product *oo_global_default_product(void);

/* The engine's version as TTSVersion gives it: the original's 3.06 (in its
 * code), OpenOrpheus's own 1.00 in the standalone engine. */
void oo_global_version(uint16_t *major, uint16_t *minor);
void *oo_global_engine_lock(void);

/* Whether the engine thread is ready (A3s.dll 0x2346E500: it sets it once
 * its settings are read, and clears it when it ends); the install
 * description's state (+8, 0x2347FAC0: 3 for the activated original, 1 when
 * its licence refuses it), which the engine's start waits for; the settings
 * record as the thread read it (0x2347BA80, which nothing reads back); the
 * volume each tick passes to a channel (0x234523BC, percent: 100; only the
 * original's licence code changes it). */
volatile int32_t *oo_global_engine_ready(void);
int32_t oo_global_install_status(void);
struct oo_settings *oo_global_settings_saved(void);
int32_t oo_global_tick_volume(void);

/* The installed languages' 140-byte records (A3s.dll 0x234802F0, as
 * TTSGetLangs gives them), and whether the engine's folder has no
 * Orpheus.dll (0x23483DB0, set when the voice list is made). */
const void *oo_global_languages(void);
/* The same list whole (A3s.dll 0x234802E8, src/engine/voicedata.h). */
struct oo_language_list *oo_global_language_list(void);
/* The engine's settings folder (A3s.dll 0x2347D4E0, 260 characters), where the voice lists are kept. */
uint16_t *oo_global_settings_folder(void);
/* The voices found in the languages' folders (A3s.dll 0x2346E530, a voice list), and the voice data's lock's
 * pointer itself (0x23483E34), which the voice list makes and deletes. */
struct oo_voice_list *oo_global_installed_voices(void);
void **oo_global_data_lock_slot(void);
uint8_t *oo_global_without_orpheus_dll(void);

/* Whether speech is on: the first of the engine's settings ("Speech
 * On/Off", A3s.dll 0x2347B338, read from the registry at start-up, before
 * the rate and the effects' volume). TTSOpen refuses while it is 0. */
int32_t oo_global_speech_on(void);

/* The settings record whole (A3s.dll 0x2347B338, src/engine/settings.h),
 * whose first fields oo_global_speech_on, oo_global_rate and
 * oo_global_sfx_volume read; the devices the audio drivers list, Wave
 * Out's (kind 0, 0x23479F08) and DirectSound's (1, 0x2347BEA0); whether
 * DirectSound's driver works (0x2347D6EA); whether the chosen device plays
 * 8000 Hz (0x2347D6EB) and 16000 Hz (0x2347D6F0); whether the record is
 * loaded (0x2347D6F3, which the engine thread clears before it loads it). */
struct oo_settings *oo_global_settings(void);
struct oo_device_list *oo_global_devices(int32_t kind);
uint8_t *oo_global_direct_sound(void);
uint8_t *oo_global_plays_8000(void);
uint8_t *oo_global_plays_16000(void);
uint8_t *oo_global_settings_loaded(void);

/* The engine's messages, 160 (key, text) pairs (A3s.dll 0x23450050), then
 * the languages' names, 160 more (0x23450550): each text starts as the
 * original's default, behind a marker character the prompts file does not
 * have (an "x"), until a prompts file replaces it (src/engine/prompts.c;
 * the 60th message is the messages' caption). The buffer the file's texts
 * are read into (0x23466800), and the language number the prompts default
 * to (0x23480014: nothing sets it, so 0, which means 44). */
typedef struct oo_prompt {
    const uint16_t *key;
    const uint16_t *text;
} oo_prompt;
oo_prompt *oo_global_prompts(void);
uint16_t *oo_global_prompt_buffer(void);
int32_t oo_global_prompt_language(void);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_PENDING_H */
