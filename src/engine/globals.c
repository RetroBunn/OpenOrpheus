/* A standalone engine's state: one oo_engine_state, and the accessors of
 * src/engine/pending.h over it and the original's constants
 * (src/engine/data.c). */
#include "engine/globals.h"

#include <string.h>

#include "engine/data.h"
#include "engine/openorpheus.h"
#include "engine/pending.h"
#include "engine/state.h"

static oo_engine_state g;
static oo_product g_product; /* the original's defaults, with OpenOrpheus's version and build */

/* The original's state, then OpenOrpheus's own details in place of the
 * original's (src/engine/openorpheus.h): its version and build, and the
 * prompts that name the product. */
void oo_engine_load(void)
{
    oo_engine_state_construct(&g);
    oo_engine_state_attach(&g);
    oo_openorpheus_prompts(g.prompts);
    g_product = oo_data_search_block.default_product;
    memcpy(g_product.version, oo_openorpheus_version, sizeof oo_openorpheus_version);
    g_product.build = OO_OPENORPHEUS_BUILD;
}

/* OpenOrpheus's own version, not the original's 3.06 */
void oo_global_version(uint16_t *major, uint16_t *minor)
{
    *major = OO_OPENORPHEUS_MAJOR;
    *minor = OO_OPENORPHEUS_MINOR;
}

void oo_engine_unload(void)
{
    oo_engine_state_detach(&g);
    oo_engine_state_destruct(&g);
}

int32_t oo_global_rate(void) { return g.settings.rate; }
int32_t oo_global_sfx_volume(void) { return g.settings.sfx_volume; }
int32_t oo_global_speech_on(void) { return g.settings.speech_on; }
int32_t oo_global_join_rule(void) { return 0; } /* the original's (0x2346EA14) is never set */
struct oo_window *oo_global_window(void) { return &g.window; }
const oo_segment *oo_global_no_segment(void) { return &oo_data_search_block.no_segment; }
const uint16_t *oo_global_no_params(void) { return oo_data_search_block.no_params; }
const uint8_t *oo_global_no_candidate(void) { return oo_data_search_block.no_candidate; }
const int16_t *oo_global_default_params(void) { return oo_data_default_params; }
const oo_unit_record *oo_global_default_unit(void) { return &oo_data_search_block.default_unit; }
const oo_source *oo_global_default_source(void) { return &oo_data_default_source; }
const int16_t *oo_global_default_shape(void) { return oo_data_default_shape; }
const oo_track_rec *oo_global_track_defaults(void) { return &oo_data_track_defaults; }
const struct oo_product *oo_global_default_product(void) { return &g_product; }
struct oo_res_tables *oo_global_res_tables(void) { return &g.res_tables; }
struct oo_voice_entry *oo_global_voices(void) { return g.voice_list.entries; }
struct oo_cached_file *oo_global_voice_files(void) { return g.voice_files; }
struct oo_cached_file *oo_global_tts_files(void) { return g.tts_files; }
struct oo_cached_file *oo_global_exc_files(void) { return g.exc_files; }
void *oo_global_data_lock(void) { return g.data_lock; }
void **oo_global_data_lock_slot(void) { return &g.data_lock; }
struct oo_voice_list *oo_global_voice_list(void) { return &g.voice_list; }
struct oo_voice_list *oo_global_installed_voices(void) { return &g.installed_voices; }
struct oo_tree *oo_global_tree(void) { return &g.tree; }
const void *oo_global_vtable(int32_t cls) { return &g.method_tables[cls]; }
int32_t oo_global_language_count(void) { return g.language_list.count; }
int32_t oo_global_language_id(int32_t language) { return g.language_list.recs[language].id; }
const void *oo_global_languages(void) { return g.language_list.recs; }
struct oo_language_list *oo_global_language_list(void) { return &g.language_list; }
uint16_t *oo_global_install_folder(void) { return g.install_folder; }
uint16_t *oo_global_lexicon_folder(void) { return g.lexicon_folder; }
uint16_t *oo_global_tts_folder(void) { return g.tts_folder; }
uint16_t *oo_global_exc_folder(void) { return g.exc_folder; }
uint16_t *oo_global_settings_folder(void) { return g.settings_folder; }
const uint16_t *oo_global_folder(void) { return g.install_desc.folder; }
struct oo_channel **oo_global_channels(void) { return g.channels; }
uint32_t *oo_global_open_channels(void) { return &g.open_channels; }
uint32_t *oo_global_channel_limit(void) { return &g.channel_limit; }
uint8_t *oo_global_engine_running(void) { return &g.engine_running; }
struct oo_install_desc *oo_global_install_desc(void) { return &g.install_desc; }
void *oo_global_engine_lock(void) { return g.engine_lock; }
volatile int32_t *oo_global_engine_ready(void) { return &g.engine_ready; }
int32_t oo_global_install_status(void) { return ((volatile oo_install_desc *)&g.install_desc)->status; }
struct oo_settings *oo_global_settings(void) { return &g.settings; }
struct oo_settings *oo_global_settings_saved(void) { return &g.settings_saved; }
int32_t oo_global_tick_volume(void) { return oo_data_tick_volume; } /* only the original's licence code changes it */
uint8_t *oo_global_without_orpheus_dll(void) { return &g.without_orpheus_dll; }
struct oo_device_list *oo_global_devices(int32_t kind) { return &g.devices[kind ? 1 : 0]; }
uint8_t *oo_global_direct_sound(void) { return &g.direct_sound; }
uint8_t *oo_global_plays_8000(void) { return &g.plays_8000; }
uint8_t *oo_global_plays_16000(void) { return &g.plays_16000; }
uint8_t *oo_global_settings_loaded(void) { return &g.settings_loaded; }
oo_prompt *oo_global_prompts(void) { return g.prompts; }
uint16_t *oo_global_prompt_buffer(void) { return g.prompt_buffer; }
int32_t oo_global_prompt_language(void) { return 0; } /* the original's (0x23480014) is never set */
