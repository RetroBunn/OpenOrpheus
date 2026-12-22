/* Block modes 2 to 4: speech from units in the parametric encodings 3 and
 * 4 (src/synth/lpc.c), which no voice file has. As for synthesis from
 * analysis, the position, the parameters and the level go through the
 * synthesiser's histories; a unit's frames are decoded into the unit
 * buffer, at the voice's rate, and resampled to the output rate. */
#include "synth/parametric.h"

#include <string.h>

#include "audio/biquad.h"
#include "audio/resample.h"
#include "common/coverage.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "fp/x87.h"
#include "synth/formant.h"
#include "synth/prosody.h"
#include "synth/synth.h"
#include "synth/units.h"

/* gain percent, clipped */
static void scale_block(int16_t *block, int32_t count, int32_t gain)
{
    int32_t k;
    for (k = 0; k < count; ++k) {
        const int32_t v = oo_div_round(oo_imul32(gain, block[k]), 100);
        block[k] = (int16_t)(v >= 0x7FFF ? 0x7FFF : v <= -32768 ? -32768 : v);
    }
}

/* a pitch period at the voice's rate */
static int32_t voice_period(const oo_synth *s, int16_t pitch)
{
    if (!pitch) return 0;
    return oo_add32(s->voice->sample_rate, (pitch < 0 ? -pitch : pitch) >> 1) / pitch;
}

/* The decodes of mode 3 and 4: the frames of the units the block skipped
 * (from the one after the last decoded), excited but not synthesised,
 * then the block's own, synthesised, resampled into the block. */
static void decode_units(oo_synth *s, int16_t *block, int32_t *count, int16_t pitch, int32_t length, int from_data,
                         double weight)
{
    const oo_position *const c = s->cursor;
    const uint16_t join = (uint16_t)s->unit_params[OO_UP_JOIN];
    int32_t i, n2;

    if (c->unit == -1 || c->unit_count == 0 || s->no_units) return;
    OO_COVER("parametric/decode");
    i = oo_add32(s->prev_unit, 1);
    if (i < 0) i = 0;
    for (; i < s->unit_index; ++i)
        oo_unit_decode(&s->decoder, s->voice->encoding, from_data ? s->voice->data + oo_units_data_offset(s, i) : NULL,
                       s->unit_buf, from_data ? length : 0, 256, join, 0, 1, 0.0);
    {
        const uint8_t *const src = from_data ? s->voice->data + oo_units_data_offset(s, s->unit_index) : NULL;
        n2 = voice_period(s, pitch);
        oo_unit_decode(&s->decoder, s->voice->encoding, src, s->unit_buf, from_data ? length : 0, n2, join, 1,
                       s->prev_unit != s->unit_index, weight);
    }
    *count = oo_resample(s->unit_decim, s->unit_interp, s->unit_buf, block, n2, 0);
}

static void finish(oo_synth *s, int16_t *block, int32_t *count, int32_t pos, int32_t level)
{
    if (s->voice->flags & 2) {
        OO_COVER("parametric/filter");
        s->unit_filter.w2 = 0.0;
        s->unit_filter.w1 = 0.0;
        oo_biquad_run(&s->unit_filter, block, block, (int16_t)*count);
    }
    scale_block(block, *count, oo_units_gain(s, pos, block, level, *count));
}

/* A3s.dll 0x2340FF40: mode 3 (and, repeated, the warm-up of mode 2). */
void oo_parametric_block(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count, int32_t rate)
{
    int16_t params[15], now[15];
    const oo_position *c;
    const oo_unit_record *rec;
    uint32_t flags;
    int32_t pos, level, length;

    OO_COVER("parametric_block");
    memcpy(params, oo_global_default_params(), sizeof params);
    memset(block, 0, OO_OUT_CAPACITY * sizeof block[0]);
    memset(s->unit_buf, 0, sizeof s->unit_buf);
    oo_units_choose(s);
    oo_units_params(s);
    oo_units_level(s);
    pos = oo_history_push_int(s->hist[0], s->pos);
    memcpy(now, s->unit_params, sizeof now);
    oo_history_push_params(s->hist[2], params, now);
    level = oo_history_push_int(s->hist[1], s->level);
    *count = params[OO_UP_PITCH] ? oo_div_round(rate, params[OO_UP_PITCH]) : 0;
    /* the unit's length: the default unit's when the position has units (the test is the other way
     * round from the decode's below) */
    c = s->cursor;
    rec = c->unit == -1 || c->unit_count != 0 ? oo_global_default_unit()
                                               : s->voice->units + oo_add32(s->unit_index, c->unit);
    length = rec->length;
    flags = s->voice->flags;
    if (!(flags & 0x10) || !(flags & 0x80) || length <= 0 || s->method != 0) {
        OO_COVER("parametric_block/formant");
        oo_formant_synth(s, unit_synth, params, (flags >> 9) & 0xFFFFFF01u, block, count);
        scale_block(block, *count, oo_units_gain(s, pos, block, level, *count));
        return;
    }
    {
        /* the frequencies' smoothing (the new frame's share against the one
         * three frames back): 1/3, 2/3, 1, 1, 2/3, 1/3 for a position's units
         * 0 to 5, then 0 */
        x87_t w = x87_zero();
        if (s->unit_index < 6) {
            const int16_t k = (int16_t)(5 - (int16_t)(2 * (int16_t)s->unit_index));
            const int32_t h = k / 2;
            OO_COVER("parametric_block/weight");
            w = x87_sub(x87_one(), x87_mul(x87_from_i32(h < 0 ? -h : h), x87_from_f64(0.3333333333333333)));
        }
        decode_units(s, block, count, params[OO_UP_PITCH], length, 1, x87_to_f64(w));
    }
    finish(s, block, count, pos, level);
}

/* A3s.dll 0x234104F0: mode 4, the hand-over: no next unit, and each frame
 * the frame before. */
void oo_parametric_handover(oo_synth *s, int16_t *block, int32_t *count, int32_t rate)
{
    int16_t params[15], now[15];
    int32_t pos, level;

    OO_COVER("parametric_handover");
    memset(block, 0, OO_OUT_CAPACITY * sizeof block[0]);
    memset(s->unit_buf, 0, sizeof s->unit_buf);
    pos = oo_history_push_int(s->hist[0], s->pos);
    memcpy(now, s->unit_params, sizeof now);
    oo_history_push_params(s->hist[2], params, now);
    level = oo_history_push_int(s->hist[1], s->level);
    *count = params[OO_UP_PITCH] ? oo_div_round(rate, params[OO_UP_PITCH]) : 0;
    decode_units(s, block, count, params[OO_UP_PITCH], 0, 0, 0.0);
    finish(s, block, count, pos, level);
}
