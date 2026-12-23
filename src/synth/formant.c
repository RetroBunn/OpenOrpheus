/*
 * formant.c - block mode 8, the parameters for each block, and the tracks
 * they come from. See formant.h.
 * Decompiled from A3s.dll 3.06; integer arithmetic only.
 */
#include "synth/formant.h"

#include <stddef.h>
#include <string.h>

#include "common/coverage.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "synth/fsynth.h"
#include "synth/prosody.h"

/* A3s.dll 0x234219C0 */
int32_t oo_ramp(int32_t v0, int32_t v1, int32_t t0, int32_t t, int32_t t1, uint8_t curved, uint8_t late)
{
    int32_t d = oo_sub32(v1, v0), span = oo_sub32(t1, t0), x = oo_sub32(t, t0), e;

    OO_COVER("ramp");
    if (d == 0 || x == 0) return v0;
    if (t == t1 || span <= 0) return v1;
    if (!curved) {
        OO_COVER("ramp/linear");
        return oo_add32(v0, oo_imul32(x, d) / span);
    }
    if (late) return oo_add32(v0, oo_imul32(oo_imul32(x, d) / span, x) / span);
    e = oo_imul32(x, d);
    return oo_add32(v0, oo_sub32(oo_add32(e, e) / span, oo_imul32(e / span, x) / span));
}

/* A3s.dll 0x23412540: move track k on at time t: when its attack is over,
 * to what follows; from a hold, to the release when it is due. */
static void track_state(oo_tracks *tr, int32_t t, int32_t k)
{
    if (tr->state[k] == 1) {
        if (t / 1000 >= tr->attack_ms[k]) {
            switch (tr->after[k]) {
            case 0: tr->state[k] = 1; break;
            case 1: tr->state[k] = 2; break;
            case 2: tr->state[k] = 3; break;
            default: break;
            }
        }
    } else if (tr->state[k] == 3) {
        if (t >= oo_sub32(tr->end, oo_imul32(tr->release_ms[k], 1000))) {
            OO_COVER("track_state/release_due");
            tr->state[k] = 2;
        }
    }
}

/* A3s.dll 0x23412A80: the 13 tracks' values at time t. */
static void tracks_update(oo_tracks *tr, int32_t t)
{
    int32_t k;

    OO_COVER("tracks_update");
    for (k = 0; k <= 12; ++k) {
        int16_t target = tr->target[k];
        track_state(tr, t, k);
        switch (tr->state[k]) {
        case 1: { /* attack: ease out from start to target */
            int32_t end = oo_imul32(tr->attack_ms[k], 1000);
            tr->out[k] = (int16_t)oo_ramp(tr->start[k], target, 0, t > end ? end : t, end, 1, 0);
            break;
        }
        case 2: { /* release: ease in from target to final */
            int32_t end = tr->end;
            tr->out[k] = (int16_t)oo_ramp(target, tr->final[k], oo_sub32(end, oo_imul32(tr->release_ms[k], 1000)),
                                       t > end ? end : t, end, 1, 1);
            break;
        }
        case 3:
            tr->out[k] = target;
            break;
        default:
            OO_COVER("tracks_update/other_state");
            break;
        }
        if (tr->out[k] < 0) tr->out[k] = 0;
    }
}

/* A3s.dll 0x2340EC70 */
uint8_t oo_formant_params(oo_synth *s)
{
    int16_t *words;
    int32_t pitch;

    OO_COVER("formant_params");
    memcpy(s->unit_params, oo_global_default_params(), sizeof s->unit_params);
    if (s->state61B2C == 2) {
        OO_COVER("formant_params/ended");
        return 0;
    }
    tracks_update(s->tracks, s->time_c);
    words = s->tracks->out;
    pitch = oo_pitch_at(&s->pitch, oo_div_round(s->time_a, 1000), s->contour, s->f61AB0, s->f61AA8, s->params);
    words[OO_UP_PITCH] = (int16_t)pitch;
    if (pitch <= 32)
        s->period_us = 10000;
    else
        s->period_us = pitch ? oo_add32(oo_half_abs(pitch), 1000000) / pitch : 0;
    s->last_block = (uint8_t)(s->tracks->next == -1 && oo_add32(s->period_us, s->time_c) >= s->end_time);
    s->first_block = (uint8_t)(s->tracks->prev == -1 && s->time_c == 0);
    memcpy(s->unit_params, words, sizeof s->unit_params);
    return 1;
}

/* A3s.dll 0x2340DFC0: the voice settings. */
static void apply_shape(int16_t *p, const oo_shape *shape)
{
    int32_t keep = 100 - shape->shift;
    int i;
    p[12] = (int16_t)(oo_imul32(p[12], shape->level) / 100);
    p[14] = shape->source;
    for (i = 0; i < 4; ++i) p[i] = (int16_t)(oo_imul32(p[i], keep) / 100);
}

/* A3s.dll 0x2340E080 */
int32_t oo_formant_synth(oo_synth *s, void *unit_synth, int16_t *params, uint32_t flags, int16_t *block,
                         int32_t *count)
{
    const int32_t voicing = params[12];
    int32_t src = params[14], n;
    const oo_source *entry = NULL;

    OO_COVER("formant_synth");
    if (src >= 0 && s->voice && src < s->voice->source_count) entry = &s->voice->sources[src];
    apply_shape(params, &s->shape);
    /* OpenOrpheus's own: for oo_fs_band_mix, when the synthesis is not exact */
    ((oo_fsynth *)unit_synth)->breath_added = voicing - params[12];
    n = oo_fs_block((oo_fsynth *)unit_synth, params, entry, &s->first_block, &s->last_block, s->flag61AB5, 1, 0, 0,
                    (uint8_t)flags, block);
    *count = n;
    return n;
}

/* A3s.dll 0x2340F8C0 */
int32_t oo_formant_block(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count)
{
    OO_COVER("formant_block");
    memset(block, 0, OO_OUT_CAPACITY * sizeof block[0]);
    memset(s->unit_buf, 0, sizeof s->unit_buf);
    if (!oo_formant_params(s)) {
        *count = 0;
        return 0;
    }
    return oo_formant_synth(s, unit_synth, s->unit_params, 0, block, count);
}

/* OpenOrpheus's own (src/synth/ending.h) */
int32_t oo_formant_ending(oo_synth *s, void *unit_synth, int16_t *out)
{
    oo_fsynth *const fs = (oo_fsynth *)unit_synth;
    const int32_t src = s->unit_params[14];
    const oo_source *entry = src >= 0 && s->voice && src < s->voice->source_count ? &s->voice->sources[src] : NULL;
    int32_t n = 0;

    if (fs->mode != 2) { /* one more period as the last, and its ringing */
        uint8_t first = 0, last = 1;
        OO_COVER("formant_ending");
        n = oo_fs_block(fs, s->unit_params, entry, &first, &last, s->flag61AB5, 1, 0, 0, 0, out);
    }
    /* whatever it says next starts from silence */
    oo_fs_clear_filters(fs);
    fs->bq[0].w1 = fs->bq[0].w2 = 0.0;
    return n;
}

/* A3s.dll 0x23412400 */
oo_tracks *oo_tracks_init(oo_tracks *t)
{
    static const int16_t ms[15] = {20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 0, 0, 0};
    static const int16_t value[15] = {250, 500, 1500, 2500, 0, 0, 0, 0, 0, 0, 0, 0, 0, 100, 0};
    const oo_track_rec *defaults = oo_global_track_defaults();
    int k;

    OO_COVER("tracks_init");
    t->next = -1;
    t->cur = -1;
    t->prev = -1;
    t->next_end = 20000;
    t->end = 20000;
    t->rec[2] = defaults;
    t->rec[1] = defaults;
    t->rec[0] = defaults;
    for (k = 0; k < 13; ++k) {
        t->after[k] = 0;
        t->state[k] = 1;
    }
    memcpy(t->hold_ms, ms, sizeof ms);
    memcpy(t->release_ms, ms, sizeof ms);
    memcpy(t->attack_ms, ms, sizeof ms);
    memcpy(t->out, value, sizeof value);
    memcpy(t->final, value, sizeof value);
    memcpy(t->target, value, sizeof value);
    memcpy(t->start, value, sizeof value);
    return t;
}

/* A3s.dll 0x234124E0 */
void oo_tracks_shift(oo_tracks *t, int32_t unit, const oo_voice_header *v, int32_t end)
{
    OO_COVER("tracks_shift");
    t->rec[0] = t->rec[1];
    t->prev = t->cur;
    t->rec[1] = t->rec[2];
    t->end = t->next_end;
    t->cur = t->next;
    t->rec[2] = oo_global_track_defaults();
    t->next = -1;
    t->next_end = end;
    if (unit != -1) {
        OO_COVER("tracks_shift/unit");
        t->next = unit;
        t->rec[2] = v->spkr2 + v->spkr1[(ptrdiff_t)unit * 3];
    }
}

/* A3s.dll 0x234125D0 */
uint8_t oo_tracks_shift_end(oo_tracks *t)
{
    OO_COVER("tracks_shift_end");
    if (t->cur == -1 && t->next == -1) {
        OO_COVER("tracks_shift_end/none_left");
        return 1;
    }
    t->prev = t->cur;
    t->cur = t->next;
    t->next = -1;
    t->rec[0] = t->rec[1];
    t->rec[1] = t->rec[2];
    t->rec[2] = oo_global_track_defaults();
    t->end = t->next_end;
    t->next_end = 20000;
    return 0;
}

/* A3s.dll 0x23421A60: the slope from a to b over t0 to t1, in 32nds a
 * millisecond; 0 over no time. */
static int32_t track_slope(int32_t a, int32_t b, int32_t t0, int32_t t1)
{
    int32_t span = oo_sub32(t1, t0);
    OO_COVER("track_slope");
    if (span <= 0) return 0;
    return oo_imul32(oo_sub32(b, a), 32) / span;
}

/* A3s.dll 0x23421BD0 */
int32_t oo_ms_at_speed(int32_t ms, int32_t speed)
{
    OO_COVER("ms_at_speed");
    if (speed == 100) return ms;
    if (speed >= 100) {
        OO_COVER("ms_at_speed/faster");
        return oo_imul32(ms, 8500) / oo_add32(oo_imul32(oo_sub32(speed, 100), ms), 8500);
    }
    if (speed == 0) {
        OO_COVER("ms_at_speed/zero");
        return 0;
    }
    return oo_div_round(oo_imul32(ms, 100), speed);
}

/* A3s.dll 0x23412610 */
void oo_tracks_plan(oo_tracks *t, int32_t period_us, int32_t speed)
{
    const oo_track_rec *prev = t->rec[0], *cur = t->rec[1], *next = t->rec[2];
    const int16_t *in_ms, *in_value, *in_base, *in_percent, *out_ms, *out_value, *out_base, *out_percent;
    int32_t period_ms, slope_in = 0, cross = 0, k;

    OO_COVER("tracks_plan");
    if (t->end <= period_us) t->end = period_us;
    period_ms = period_us / 1000;
    /* the boundary with the unit before: the higher rank decides it (the
     * current unit on a tie), and with the unit after (here too) */
    if (prev->rank > cur->rank) {
        OO_COVER("tracks_plan/prev_decides");
        in_ms = prev->other_ms;
        in_value = cur->target;
        in_base = prev->base;
        in_percent = prev->percent;
    } else {
        in_value = prev->target;
        in_base = cur->base;
        in_ms = cur->own_ms;
        in_percent = cur->percent;
    }
    if (next->rank > cur->rank) {
        OO_COVER("tracks_plan/next_decides");
        out_ms = next->other_ms;
        out_base = next->base;
        out_percent = next->percent;
        out_value = cur->target;
    } else {
        out_ms = cur->own_ms;
        out_base = cur->base;
        out_percent = cur->percent;
        out_value = next->target;
    }
    for (k = 0; k < 13; ++k) {
        int32_t attack = in_ms[k], release = out_ms[k], hold, start, final, target, slope_out, how;

        t->state[k] = 1;
        /* the moves at the speech rate, to a whole number of periods when
         * that shortens them */
        if (attack > 0) {
            int32_t d = oo_sub32(oo_ms_at_speed((int16_t)oo_add32(period_ms, attack), speed), period_ms);
            if (d < attack) attack = oo_imul32(oo_add32(period_ms / 2, d) / period_ms, period_ms);
        }
        if (release > 0) {
            int32_t d = oo_sub32(oo_ms_at_speed((int16_t)oo_add32(period_ms, release), speed), period_ms);
            if (d < release) release = oo_imul32(oo_add32(period_ms / 2, d) / period_ms, period_ms);
        }
        hold = oo_sub32(oo_sub32(t->end / 1000, release), attack);
        t->start[k] = (int16_t)oo_add32(in_base[k], in_value[k] * in_percent[k] / 100);
        t->final[k] = (int16_t)oo_add32(out_base[k], out_value[k] * out_percent[k] / 100);
        t->target[k] = t->rec[1]->target[k];
        start = t->start[k];
        final = t->final[k];
        target = t->rec[1]->target[k];

        /* 3: attack, hold and release; 2: no hold, the two moves meet at
         * `cross` ms; 1: no room for both */
        if (hold > 0) {
            how = 3;
        } else {
            hold = 0;
            how = 2;
            if (attack <= 0 || release <= 0) {
                how = 1;
            } else {
                slope_in = track_slope(start, target, 0, attack);
                slope_out = track_slope(target, final, 0, release);
                if (slope_in == slope_out) {
                    how = 1;
                } else {
                    cross = oo_sub32(oo_imul32(oo_sub32(final, start), 32), oo_imul32(t->end, slope_out) / 1000) /
                            oo_sub32(slope_in, slope_out);
                    if (cross <= 0 || oo_imul32(cross, 1000) >= t->end) how = 1;
                }
            }
        }
        switch (how) {
        case 1:
            OO_COVER("tracks_plan/no_room");
            t->after[k] = 0;
            if (attack > 0 && release > 0) {
                t->target[k] = (int16_t)final;
                attack = t->end / 1000;
                release = 0;
            } else if (release == 0) {
                OO_COVER("tracks_plan/no_release");
                slope_in = track_slope(start, target, 0, attack);
                t->target[k] = (int16_t)oo_add32(t->start[k], oo_sar32(oo_imul32(t->end, slope_in) / 1000, 5));
                attack = t->end / 1000;
            } else {
                OO_COVER("tracks_plan/release_only");
                t->target[k] = (int16_t)target;
                attack = 0;
                release = t->end / 1000;
            }
            break;
        case 2:
            OO_COVER("tracks_plan/meet");
            t->after[k] = 1;
            attack = cross;
            t->target[k] = (int16_t)oo_add32(t->start[k], oo_sar32(oo_imul32(cross, slope_in), 5));
            release = oo_sub32(t->end / 1000, cross);
            break;
        default:
            OO_COVER("tracks_plan/hold");
            t->after[k] = 2;
            t->target[k] = t->rec[1]->target[k];
            break;
        }
        t->attack_ms[k] = (int16_t)attack;
        t->release_ms[k] = (int16_t)release;
        t->hold_ms[k] = (int16_t)hold;
    }
}
