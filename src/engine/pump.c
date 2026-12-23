/*
 * pump.c - the per-tick work of a channel. See pump.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "engine/pump.h"

#include <string.h>

#include "audio/tone.h"
#include "common/coverage.h"
#include "engine/block.h"
#include "engine/doubled.h"
#include "engine/output.h"
#include "engine/pending.h"
#include "engine/sfx.h"
#include "platform.h"
#include "synth/fsynth.h"
#include "synth/compact.h"
#include "synth/cursor.h"
#include "synth/ending.h"
#include "synth/lunt.h"
#include "synth/select.h"
#include "synth/utterance.h"
#include "synth/synth.h"
#include "synth/units.h"
#include "text/symbols.h"

/* A3s.dll 0x234015C0 */
void oo_channel_clear_block(oo_channel *ch)
{
    OO_COVER("channel_clear_block");
    memset(ch->block, 0, sizeof ch->block);
    ch->block_count = 0;
}

/* A3s.dll 0x23407730 */
int oo_channel_pump(oo_channel *ch)
{
    OO_COVER("channel_pump");
    oo_synth *s = ch->synth;

    oo_channel_deliver(ch);

    /* a block the output buffer refused last time */
    if (ch->out_full) ch->out_full = (uint8_t)(oo_channel_emit(ch, ch->block, ch->block_count) == 0);

    if (!ch->synthesizing) {
        if (ch->mute == 0) {
            /* idle: start the next utterance, if there is one */
            ch->synthesizing = oo_synth_next_utterance(s, ch->units);
            if (!ch->synthesizing || ch->mute != 0) {
                ch->capacity = 172;
                return 0;
            }
            oo_synth_build_positions(s, ch->fsynth);
            oo_synth_choose_segments(s);
            oo_synth_split_positions(s);
            oo_synth_select_units(s);
            oo_synth_levels(s); /* through 0x2340DE30, a jump to it */
            oo_compact_new_utterance(s); /* OpenOrpheus's own: a compact voice's tracks are made again */
            oo_channel_clear_block(ch);
            oo_units_start(s);
            oo_ending_start(s); /* OpenOrpheus's own */
            oo_synth_start(s);
            oo_fs_reset(ch->fsynth, s->flag61AB5);
            oo_channel_queue_events(ch, s);
            oo_channel_select_mode(ch, s);
        }
    }

    if (ch->synthesizing) {
        while (!ch->out_full && ch->mute == 0) {
            oo_channel_synth_block(ch, s, &ch->block_count);
            oo_tone_set(&ch->tone, s->params[10], s->params[11], oo_engine_rate());
            oo_tone_run(&ch->tone, ch->block, (int16_t)ch->block_count);
            ch->out_full = (uint8_t)(oo_channel_emit(ch, ch->block, ch->block_count) == 0);
            if (!ch->synthesizing) break;
        }
    }

    if (ch->mute == 0) oo_channel_deliver(ch);

    if (!ch->synthesizing && ch->block_count == 0) {
        /* the utterance is over */
        oo_synth_clear_positions(s);
        s->state61B2C = 2;
        s->pending = 0;
        oo_sfx_clear(ch->sfx18);
    }
    return ch->synthesizing;
}

/* A3s.dll 0x23401630 */
int oo_channel_update_status(oo_channel *ch)
{
    OO_COVER("channel_update_status");
    if (ch->input->pending != 0 || ch->input->held_count != 0 || ch->text->pending != 0 || ch->units->busy != 0 ||
        oo_synth_has_work(ch->synth))
        ch->busy = 1;
    else
        ch->busy = 0;

    if (ch->audio_method == 0) oo_plat_device_status(ch->device_status);

    ch->device_hold = 0;
    ch->padded = 0;
    if (ch->device_state == 2)
        ch->padded = (uint8_t)((ch->device_status[0] >> 4) & 1);
    else
        ch->device_hold = (uint8_t)((ch->device_status[0] >> 4) & 1);

    ch->talking = (ch->device_hold || ch->busy) ? 1 : 0;
    ch->last_mark = ch->device_status[2];
    return ch->talking;
}

/* A3s.dll 0x23401F60 */
int oo_channel_tick(oo_channel *ch, int32_t volume_scale)
{
    OO_COVER("channel_tick");
    ch->volume_scale = volume_scale;
    oo_text_queue_pump(ch->text, ch->units);
    oo_channel_pump(ch);
    return oo_channel_update_status(ch);
}
