/* The engine's state as the original's runtime builds it when the engine is
 * loaded and lets go of it when it is unloaded. */
#include "engine/state.h"

#include <string.h>

#include "common/coverage.h"
#include "engine/data.h"
#include "platform.h"

void oo_engine_state_construct(oo_engine_state *st)
{
    int k;
    OO_COVER("engine_state_construct");
    oo_voice_list_init(&st->voice_list);       /* 0x234403A0 */
    oo_voice_list_init(&st->installed_voices); /* 0x234403C0 */
    oo_tree_construct(&st->tree);              /* 0x234403E0 */
    /* 0x23440400 builds nothing: it registers the install description's destructor */
    memset(st->language_list.recs, 0, sizeof st->language_list.recs); /* 0x23440410: an empty record each */
    st->language_list.count = 0;
    st->language_list.users = 0;
    for (k = 0; k < OO_CACHED_FILES; ++k) oo_cached_file_init(&st->voice_files[k]); /* 0x23440450 */
    for (k = 0; k < OO_CACHED_FILES; ++k) oo_cached_file_init(&st->tts_files[k]);   /* 0x23440480 */
    for (k = 0; k < OO_CACHED_FILES; ++k) oo_cached_file_init(&st->exc_files[k]);   /* 0x234404B0 */
    memcpy(st->prompts, oo_data_prompts, sizeof st->prompts); /* .data: the English texts */
}

/* A3s.dll 0x23405E20, attaching */
void oo_engine_state_attach(oo_engine_state *st)
{
    OO_COVER("engine_state_attach");
    if (!st->engine_lock) st->engine_lock = oo_plat_lock_new();
}

/* A3s.dll 0x23405E20, detaching */
void oo_engine_state_detach(oo_engine_state *st)
{
    OO_COVER("engine_state_detach");
    if (st->engine_lock) {
        oo_plat_lock_delete(st->engine_lock);
        st->engine_lock = NULL;
    }
}

void oo_engine_state_destruct(oo_engine_state *st)
{
    int k;
    OO_COVER("engine_state_destruct");
    for (k = OO_CACHED_FILES - 1; k >= 0; --k) oo_cached_file_end(&st->exc_files[k]);   /* 0x23440570 */
    for (k = OO_CACHED_FILES - 1; k >= 0; --k) oo_cached_file_end(&st->tts_files[k]);   /* 0x23440550 */
    for (k = OO_CACHED_FILES - 1; k >= 0; --k) oo_cached_file_end(&st->voice_files[k]); /* 0x23440590 */
    oo_language_list_release(&st->language_list); /* 0x23440540 */
    oo_plat_engine_kill_timer();                   /* 0x23440510: the install description's */
    if (st->install_desc.licence) {
        oo_plat_free(st->install_desc.licence);
        st->install_desc.licence = NULL;
    }
    /* 0x23440500: the tree's destructor does nothing */
    oo_voice_list_clear(&st->installed_voices); /* 0x234404F0 */
    oo_voice_list_clear(&st->voice_list);       /* 0x234404E0 */
}
