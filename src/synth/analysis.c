/* Synthesis from analysis: block modes 5 and 6 (and the hand-over, mode 7).
 * The natural voices' units are not played: their analysis (the 15 formant
 * parameters each unit's ANLY record gives, blended as for mode 1) drives
 * the formant synthesiser, a pitch period at a time. The parameters, the
 * position and the level go through the synthesiser's histories, so the
 * block heard is the one chosen three blocks before. This is the path the
 * original left unfinished (Orpheus 4.01 was to complete it); it is kept as
 * it is. */
#include "synth/analysis.h"

#include <string.h>

#include "audio/biquad.h"
#include "common/coverage.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "synth/formant.h"
#include "synth/prosody.h"
#include "synth/synth.h"
#include "synth/units.h"

/* A3s.dll 0x23410870 and 0x23410AE0 (without the step to the next unit). */
static void analysis_block(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count, int32_t rate, int step)
{
    int16_t params[15], now[15];
    int32_t pos, level, gain, k;

    memcpy(params, oo_global_default_params(), sizeof params);
    memset(block, 0, OO_OUT_CAPACITY * sizeof block[0]);
    memset(s->unit_buf, 0, sizeof s->unit_buf);
    if (step) {
        oo_units_choose(s);
        oo_units_params(s);
        oo_units_level(s);
    }
    pos = oo_history_push_int(s->hist[0], s->pos);
    memcpy(now, s->unit_params, sizeof now);
    oo_history_push_params(s->hist[2], params, now);
    level = oo_history_push_int(s->hist[1], s->level);
    /* the block is a pitch period at the output rate */
    *count = params[OO_UP_PITCH] ? oo_div_round(rate, params[OO_UP_PITCH]) : 0;
    oo_formant_synth(s, unit_synth, params, ((uint32_t)s->voice->flags >> 9) & 0xFFFFFF01u, block, count);
    if (s->voice->flags & 2) {
        OO_COVER("analysis_block/filter");
        s->unit_filter.w2 = 0.0;
        s->unit_filter.w1 = 0.0;
        oo_biquad_run(&s->unit_filter, block, block, (int16_t)*count);
    }
    gain = oo_units_gain(s, pos, block, level, *count);
    for (k = 0; k < *count; ++k) {
        const int32_t v = oo_div_round(oo_imul32(gain, block[k]), 100);
        block[k] = (int16_t)(v >= 0x7FFF ? 0x7FFF : v <= -32768 ? -32768 : v);
    }
}

/* A3s.dll 0x23410870 */
void oo_analysis_block(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count, int32_t rate)
{
    OO_COVER("analysis_block");
    analysis_block(s, unit_synth, block, count, rate, 1);
}

/* A3s.dll 0x23410AE0 */
void oo_analysis_handover(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count, int32_t rate)
{
    OO_COVER("analysis_handover");
    analysis_block(s, unit_synth, block, count, rate, 0);
}
