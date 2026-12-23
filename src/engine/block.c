/*
 * block.c - synthesising one block. See block.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "engine/block.h"

#include "audio/resample.h"
#include "common/coverage.h"
#include "common/intops.h"
#include "engine/doubled.h"
#include "engine/pending.h"
#include "engine/pump.h"
#include "engine/sfx.h"
#include "synth/analysis.h"
#include "synth/compact.h"
#include "synth/cursor.h"
#include "synth/ending.h"
#include "synth/formant.h"
#include "synth/parametric.h"
#include "synth/timing.h"
#include "synth/units.h"

/* A3s.dll 0x23407460 */
void oo_channel_synth_block(oo_channel *ch, oo_synth *s, int32_t *count)
{
    int32_t rate = oo_engine_rate(); /* the settings' rate but at 44100 Hz (src/engine/doubled.h) */
    int32_t got = 0, was;

    if ((s->f61AAC == 0 || s->state61B2C == 2) && ch->mode != 0) {
        *count = oo_ending_rest(s, ch->block); /* OpenOrpheus's own: none in the exact mode */
        if (*count > 0) return;
        OO_COVER("synth_block/idle");
        *count = 0;
        ch->synthesizing = 0;
        return;
    }

    was = ch->mode;
    switch ((uint32_t)ch->mode) {
    case 0: { /* sound effect */
        const int16_t *src;
        int32_t i;
        OO_COVER("synth_block/0_sfx");
        src = oo_sfx_next(ch->sfx, &got, 30406950 / rate);
        if (!src) {
            /* an effect the voice was asked for and the engine does not have: the
             * original plays its last block again, a stutter */
            if (s->ending.on) *count = 0;
            break;
        }
        for (i = 0; i < got; ++i)
            ch->sfx_buf[i] = (int16_t)(oo_imul32(src[i], oo_global_sfx_volume()) / 100);
        *count = oo_resample(ch->sfx_decim, ch->sfx_interp, ch->sfx_buf, ch->block, got, 0);
        break;
    }
    case 1: /* speech units, recorded */
        OO_COVER("synth_block/1_units");
        if (ch->active_mode == 0) {
            oo_channel_clear_block(ch);
            oo_units_start(s);
        }
        ch->active_mode = 1;
        oo_units_block(s, ch->fsynth, ch->block, count, rate);
        oo_synth_advance(s, *count);
        break;
    case 2: /* speech units, parametric: warm-up */
        OO_COVER("synth_block/2_parametric_warmup");
        oo_channel_clear_block(ch);
        ch->active_mode = 2;
        while (ch->warmup > 0) {
            oo_parametric_block(s, ch->fsynth, ch->block, count, rate);
            ch->warmup = (int16_t)(ch->warmup - 1);
        }
        ch->mode = 3;
        /* fall through */
    case 3: /* speech units, parametric */
        OO_COVER("synth_block/3_parametric");
        ch->active_mode = 3;
        oo_parametric_block(s, ch->fsynth, ch->block, count, rate);
        oo_synth_advance(s, *count);
        break;
    case 4: /* hand-over from mode 3 */
        OO_COVER("synth_block/4_handover");
        ch->countdown = (int16_t)(ch->countdown - 1);
        ch->active_mode = 4;
        oo_parametric_handover(s, ch->block, count, rate);
        oo_synth_advance(s, *count);
        break;
    case 5: /* synthesis from analysis: warm-up */
        OO_COVER("synth_block/5_analysis_warmup");
        oo_channel_clear_block(ch);
        ch->active_mode = 5;
        while (ch->warmup > 0) {
            oo_analysis_block(s, ch->fsynth, ch->block, count, rate);
            oo_synth_advance(s, *count);
            ch->warmup = (int16_t)(ch->warmup - 1);
        }
        ch->mode = 6;
        /* fall through */
    case 6: /* synthesis from analysis */
        OO_COVER("synth_block/6_analysis");
        ch->active_mode = 6;
        oo_analysis_block(s, ch->fsynth, ch->block, count, rate);
        oo_synth_advance(s, *count);
        break;
    case 7: /* hand-over from mode 6 */
        OO_COVER("synth_block/7_handover");
        ch->countdown = (int16_t)(ch->countdown - 1);
        ch->active_mode = 7;
        oo_analysis_handover(s, ch->fsynth, ch->block, count, rate);
        oo_synth_advance(s, *count);
        break;
    case 8: /* synthesis by rule */
        OO_COVER("synth_block/8_rule");
        ch->active_mode = 8;
        oo_formant_block(s, ch->fsynth, ch->block, count);
        oo_synth_advance(s, *count);
        break;
    case 9: { /* a compact voice (OpenOrpheus's own, src/synth/compact.c) */
        const uint8_t first = (uint8_t)(ch->active_mode != 9);
        OO_COVER("synth_block/9_compact");
        ch->active_mode = 9;
        oo_compact_block(s, ch->block, count, first);
        oo_synth_advance(s, *count);
        break;
    }
    default:
        break;
    }
    oo_ending_add(s, ch->block, *count); /* OpenOrpheus's own, as the next: how speech ends */
    oo_channel_after_block(ch, s);
    if (was != 0 && (ch->mode == 0 || s->state61B2C == 2)) oo_ending_take(s, ch->fsynth, was);
}

/* A3s.dll 0x23407340 */
void oo_channel_after_block(oo_channel *ch, oo_synth *s)
{
    OO_COVER("after_block");
    oo_position *cur = s->cursor;

    switch ((uint32_t)ch->mode) {
    case 0:
        if (ch->sfx->pos != 0) return; /* still inside an effect */
        if (cur->sfx_pending > 0) cur->sfx_pending--;
        if (cur->sfx_pending != 0) return;
        oo_channel_select_mode(ch, s);
        ch->active_mode = 0;
        if (s->state61B2C == 1) s->state61B2C = 2;
        return;
    case 9: /* a compact voice: the step waits until its period is all handed out */
        if (s->compact.held_count > 0) return;
        /* fall through */
    case 1:
    case 3:
    case 6:
    case 8:
        if (oo_synth_step(s)) { /* at another position */
            oo_channel_queue_events(ch, s);
            oo_channel_select_mode(ch, s);
        }
        return;
    case 2:
        ch->mode = 3;
        return;
    case 4:
    case 7:
        if (ch->countdown == 0) ch->mode = ch->next_mode;
        return;
    case 5:
        ch->mode = 6;
        return;
    default:
        return;
    }
}

/* A3s.dll 0x23407030 */
void oo_channel_select_mode(oo_channel *ch, oo_synth *s)
{
    OO_COVER("select_mode");
    oo_position *cur = s->cursor;
    int32_t prev;

    switch (s->method) {
    case 0: /* speech units: by recording encoding */
        switch (s->voice->encoding) {
        case 1:
        case 2:
            ch->mode = 1;
            break;
        case OO_COMPACT_ENCODING: /* a compact voice: OpenOrpheus's mode 9 (src/synth/compact.c) */
            OO_COVER("select_mode/compact");
            ch->mode = 9;
            break;
        case 3:
        case 4:
            prev = ch->active_mode;
            if (prev == 4) {
                ch->mode = ch->next_mode;
            } else if (prev != 3 && prev != 2) {
                ch->mode = 2;
                ch->warmup = 3;
            }
            break;
        default:
            ch->mode = 8;
            break;
        }
        break;
    case 1: /* synthesis from analysis */
        prev = ch->active_mode;
        if (prev == 7) {
            ch->mode = ch->next_mode;
        } else if (prev != 6 && prev != 5) {
            ch->mode = 5;
            ch->warmup = 3;
        }
        break;
    default: /* synthesis by rule */
        ch->mode = 8;
        break;
    }

    if (cur->sfx_pending == 0) return;
    /* a sound effect is waiting: hand over to it */
    ch->active_mode = ch->mode;
    if (ch->mode == 3) {
        ch->countdown = 3;
        ch->next_mode = 0;
        ch->mode = 4;
    } else if (ch->mode == 6) {
        ch->countdown = 3;
        ch->next_mode = 0;
        ch->mode = 7;
    } else {
        ch->mode = 0;
    }
}

/*
 * Write pending_marks[pending_count] as the original does. The original
 * never checks the index before writing: with two events already pending
 * the record goes past the end of the array, over pending_count itself
 * (+0x2278) and the first output samples (+0x227C). Reproduced exactly,
 * without writing outside the C objects.
 */
static void put_event(oo_channel *ch, int32_t type, int32_t value)
{
    int32_t n = ch->pending_count;
    if (n >= 0 && n < 2) {
        ch->pending_marks[n].type = type;
        ch->pending_marks[n].value = value;
        ch->pending_marks[n].unk08 = 0;
    } else if (n == 2) {
        ch->pending_count = type;
        ch->out[0] = (int16_t)(uint16_t)((uint32_t)value & 0xFFFFu);
        ch->out[1] = (int16_t)(uint16_t)((uint32_t)value >> 16);
        ch->out[2] = 0;
        ch->out[3] = 0;
    }
    if (ch->pending_count < 2) ch->pending_count++;
}

/* A3s.dll 0x23406F70 */
void oo_channel_queue_events(oo_channel *ch, oo_synth *s)
{
    OO_COVER("queue_events");
    if (s->mark_set[s->pos]) put_event(ch, 2, s->mark_value[s->pos]);

    if (s->balance_set[s->pos]) {
        /* balance -100..100 as left/right volumes in percent */
        int32_t v = s->balance[s->pos];
        int32_t left = 100, right = 100;
        if (v > 0) left = 100 - v;
        if (v < 0) right = v + 100;
        put_event(ch, 1, oo_add32((int32_t)((uint32_t)left << 16), right));
    }
}
