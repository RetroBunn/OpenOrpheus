/* OpenOConfig.exe's state for the engine's voice lists. Oconfig.exe carries
 * its own copy of the engine's code for the languages installed and the
 * voice lists (oconfig.exe 0x23107D00 to 0x2310B4C0: the same functions as
 * A3s.dll's, the writer byte for byte the same size), with its own folders,
 * file caches, language table and lock. OpenOConfig compiles the engine's
 * decompiled code instead (src/engine/voicedata.c, from oo_core), over the
 * accessors of src/engine/pending.h it uses, here: the program's own
 * state, as the original's is its own. */
#include "openoconfig.h"

uint16_t *oo_global_install_folder(void) { return (uint16_t *)g_oc.folder; }
uint16_t *oo_global_lexicon_folder(void) { return (uint16_t *)g_oc.lexicon_folder; }
uint16_t *oo_global_settings_folder(void) { return (uint16_t *)g_oc.settings_folder; }
uint16_t *oo_global_tts_folder(void) { return g_oc.tts_folder; }
uint16_t *oo_global_exc_folder(void) { return g_oc.exc_folder; }
void *oo_global_data_lock(void) { return g_oc.data_lock; }
void **oo_global_data_lock_slot(void) { return &g_oc.data_lock; }
struct oo_cached_file *oo_global_voice_files(void) { return g_oc.voice_files; }
struct oo_cached_file *oo_global_tts_files(void) { return g_oc.tts_files; }
struct oo_cached_file *oo_global_exc_files(void) { return g_oc.exc_files; }
struct oo_language_list *oo_global_language_list(void) { return &g_oc.language_list; }
int32_t oo_global_language_count(void) { return g_oc.language_list.count; }
int32_t oo_global_language_id(int32_t language) { return g_oc.language_list.recs[language].id; }
struct oo_voice_list *oo_global_installed_voices(void) { return &g_oc.installed; }
struct oo_voice_list *oo_global_voice_list(void) { return &g_oc.saved; }
struct oo_voice_entry *oo_global_voices(void) { return g_oc.saved.entries; }
uint8_t *oo_global_without_orpheus_dll(void) { return &g_oc.without_orpheus_dll; }

/* One edition, with every voice, as the engine's (platform/windows/windows.c) */
uint8_t oo_plat_all_voices(void) { return 1; }
uint8_t oo_plat_exact_synthesis(void) { return 1; }
uint8_t oo_plat_keeps_voice_keys(void) { return 1; }

/* The caches empty and the lists made, as the engine's runtime makes its own
 * when it is loaded (src/engine/state.c). */
void oc_state_init(void)
{
    int k;
    for (k = 0; k < 68; ++k) {
        oo_cached_file_init(&g_oc.voice_files[k]);
        oo_cached_file_init(&g_oc.tts_files[k]);
        oo_cached_file_init(&g_oc.exc_files[k]);
    }
    oo_voice_list_init(&g_oc.saved);
    oo_voice_list_init(&g_oc.working);
    oo_voice_list_init(&g_oc.edited);
    oo_voice_list_init(&g_oc.installed);
}

/* 0x23109FE0: the caches let go, once nothing uses the installed voices */
void oc_state_release_files(void)
{
    int k;
    if (g_oc.installed.users) return;
    for (k = 0; k < 68; ++k) {
        oo_cached_file_end(&g_oc.voice_files[k]);
        oo_cached_file_end(&g_oc.tts_files[k]);
        oo_cached_file_end(&g_oc.exc_files[k]);
    }
}

/* A list's users counted down; with none left, emptied (0x23108590): the
 * original's ending, for each of its four lists */
void oc_state_list_done(oo_voice_list *l)
{
    if (l->users) --l->users;
    if (!l->users) oo_voice_list_clear(l);
}
