/* The engine's state: what the original keeps in its .data and .bss, which
 * the hybrid takes from the original's memory (src/engine/pending.h) and a
 * standalone engine keeps in one of these (src/engine/globals.c). */
#ifndef OO_ENGINE_STATE_H
#define OO_ENGINE_STATE_H

#include <stdint.h>

#include "audio/fade.h"
#include "engine/channel.h"
#include "engine/install.h"
#include "engine/pending.h"
#include "engine/settings.h"
#include "engine/voicedata.h"
#include "synth/fsynth.h"
#include "synth/select.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The original's addresses, and its sizes for the buffers. */
typedef struct oo_engine_state {
    oo_settings settings;               /* 0x2347B338 */
    oo_settings settings_saved;         /* 0x2347BA80 */
    oo_device_list devices[2];          /* 0x23479F08 Wave Out's, 0x2347BEA0 DirectSound's */
    uint8_t direct_sound;               /* 0x2347D6EA */
    uint8_t plays_8000;                 /* 0x2347D6EB */
    uint8_t plays_16000;                /* 0x2347D6F0 */
    uint8_t settings_loaded;            /* 0x2347D6F3 */
    uint8_t engine_running;             /* 0x2346E525 */
    uint8_t without_orpheus_dll;        /* 0x23483DB0 */
    oo_channel *channels[33];           /* 0x23456410, numbers 0 to 32 */
    uint32_t open_channels;             /* 0x2346E528 */
    uint32_t channel_limit;             /* 0x2346E52C */
    volatile int32_t engine_ready;      /* 0x2346E500 */
    void *engine_lock;                  /* 0x2346E51C */
    void *data_lock;                    /* 0x23483E34 */
    oo_voice_list voice_list;           /* 0x2346E758 */
    oo_voice_list installed_voices;     /* 0x2346E530 */
    oo_cached_file voice_files[OO_CACHED_FILES]; /* 0x23483EE8 */
    oo_cached_file tts_files[OO_CACHED_FILES];   /* 0x2348D078 */
    oo_cached_file exc_files[OO_CACHED_FILES];   /* 0x23496208 */
    oo_tree tree;                       /* 0x2347FA80 */
    oo_window window;                   /* 0x2347D704 */
    oo_res_tables res_tables;           /* 0x2346E994 */
    oo_language_list language_list;     /* 0x234802E8 */
    uint16_t install_folder[264];       /* 0x2347D2D0 */
    uint16_t lexicon_folder[264];       /* 0x2347B758 */
    uint16_t tts_folder[260];           /* 0x234839A0 */
    uint16_t exc_folder[260];           /* 0x23483BA8 */
    uint16_t settings_folder[261];      /* 0x2347D4E0 */
    oo_install_desc install_desc;       /* 0x2347FAB8 */
    oo_prompt prompts[320];             /* 0x23450050 */
    uint16_t prompt_buffer[16000];      /* 0x23466800 */
    uint8_t method_tables[5];           /* the text classes' method tables: only told apart */
} oo_engine_state;

/* What the original's runtime builds as the engine is loaded, before its
 * DllMain: its static constructors in their order (A3s.dll 0x234403A0 to
 * 0x234404B0), and its .data's starting values (the prompts' texts). */
void oo_engine_state_construct(oo_engine_state *st);

/* DllMain's attach and detach (A3s.dll 0x23405E20): the engine's lock made,
 * unless it is there, and deleted. Its other work (the common controls,
 * the module, the system's version) is the platform's. */
void oo_engine_state_attach(oo_engine_state *st);
void oo_engine_state_detach(oo_engine_state *st);

/* What the runtime lets go of as the engine is unloaded, after DllMain's
 * detach: the destructors it registered, the last first (A3s.dll
 * 0x23440570 to 0x234404E0). */
void oo_engine_state_destruct(oo_engine_state *st);

#ifdef __cplusplus
}
#endif

#endif
