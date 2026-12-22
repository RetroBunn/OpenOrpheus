/*
 * cursor.c - the synthesiser's cursor. See cursor.h.
 * Decompiled from A3s.dll 3.06; integer arithmetic only.
 */
#include "synth/cursor.h"

#include <stddef.h>
#include <string.h>

#include "audio/resample.h"
#include "common/coverage.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "synth/formant.h"
#include "synth/prosody.h"

/* A3s.dll 0x2340DB10: the lengths of a position's parts by percent, and
 * its duration to their sum. The original does not use `this`. */
static void scale_parts(oo_position *p, int32_t percent)
{
    int32_t k, sum = 0;

    OO_COVER("cursor_scale_parts");
    for (k = 0; k < p->parts; ++k) {
        int32_t v = oo_div_round(oo_imul32(p->part[10 + k], percent), 100);
        p->part[10 + k] = v;
        sum = oo_add32(sum, v);
    }
    p->ratio_den = (uint16_t)sum;
}

/* A3s.dll 0x2340EDB0: the position's join from its units' (OO_UP_JOIN, 50
 * or more counting): 50 for a position without one when more than 60% of
 * its units have it; none for one of 50, or of 100, when at most 10% do (50
 * instead for one of 100 whose class is flagged 0x850); otherwise as it
 * was. */
static uint16_t position_join(const oo_synth *s)
{
    const oo_position *p = s->cursor;
    const oo_unit_record *u = s->voice->units + p->unit;
    int32_t n = p->unit_count, joined = 0, k;
    uint16_t join = p->join;

    OO_COVER("cursor_position_join");
    for (k = 0; k < n; ++k)
        if (u[k].params[OO_UP_JOIN] >= 50) joined++;
    if (join == 0) {
        OO_COVER("cursor_position_join/none");
        return joined <= oo_div_round(oo_imul32(n, 60), 100) ? join : 50;
    }
    if (join == 50) {
        OO_COVER("cursor_position_join/50");
        if (joined <= oo_div_round(oo_imul32(n, 10), 100)) return 0;
    } else if (join == 100) {
        OO_COVER("cursor_position_join/100");
        if (joined <= oo_div_round(oo_imul32(n, 10), 100)) return (s->cursor->flags & 0x850) ? 50 : 0;
    }
    return join;
}

/* A3s.dll 0x2340F500: the position's join, its duration (f61B40) and the
 * end of its seek; a position of kind 6, or one this left without a join,
 * whose seek ends sooner than its duration has its parts shortened to it. */
static void position_timing(oo_synth *s)
{
    oo_position *p = s->cursor;
    uint16_t kind = p->kind, was = p->join;
    int32_t d, e;

    OO_COVER("cursor_position_timing");
    if (p->segment == (uint32_t)-1) return;
    p->join = position_join(s);
    p = s->cursor;
    d = oo_imul32(p->ratio_den, 1000);
    s->f61B40 = d;
    e = oo_imul32(p->seek_ms, 1000);
    s->seek_end = e;
    if ((kind == 6 || (p->join == 0 && was != 0)) && e < d) {
        OO_COVER("cursor_position_timing/shorten");
        scale_parts(p, d ? oo_div_round(oo_imul32(e, 100), d) : 0);
        s->f61B40 = s->seek_end;
    }
}

/* A3s.dll 0x2340BBC0: the stretch of the position's units that the seek
 * goes through (unit_stop1 to unit_stop2), where it is in the recording,
 * and the times it starts and ends in the time_b scale. The stretch is
 * chosen in the position's segment's units, then counted in the
 * position's own. */
static void seek_setup(oo_synth *s)
{
    const oo_position *p = s->cursor;
    const oo_voice_header *v = s->voice;
    const oo_segment *seg = v->segments + p->segment;
    const oo_unit_record *su = v->units + seg->unit, *pu;
    const oo_segment *before = p->segment != 0 ? seg - 1 : oo_global_no_segment();
    int32_t per_sample, n = seg->unit_count, off, stop2, start, until, len, dur, half, r;
    uint8_t low_join, first_half;

    OO_COVER("cursor_seek_setup");
    per_sample = v->sample_rate ? oo_add32(oo_half_abs(v->sample_rate), 100000000) / v->sample_rate : 0;
    s->seek_end = oo_imul32(p->seek_ms, 1000);
    s->no_units = 0;
    low_join = p->join < 50;
    s->seg_after_space = before->code == 32;
    s->pos_after_space = s->positions[s->pos - 1].code == 32; /* the cursor's position is s->pos, 2 or more */
    switch (p->kind) {
    case 1:
    case 2:
    case 7:
        if (v->flags & 0x100) {
            /* two positions to a phoneme: the first half's stretch ends
             * a unit short of the segment's end, the second has none */
            OO_COVER("cursor_seek_setup/halves");
            first_half = s->first_half;
            if (first_half) {
                s->unit_stop2 = n - 1;
                s->unit_stop1 = s->seg_after_space != s->pos_after_space;
                if (low_join) s->no_units = 1;
                if (s->pos_after_space) {
                    s->no_units = 1;
                    s->first_half = first_half == 0;
                    break;
                }
            } else {
                s->unit_stop2 = n;
                s->unit_stop1 = n;
            }
            s->first_half = first_half == 0;
        } else {
            /* up to the biggest rise in level in the first 80% of the
             * segment's units, from the first with a level */
            int32_t rise = 0, k;
            OO_COVER("cursor_seek_setup/rise");
            stop2 = oo_div_round(n * 4, 5);
            s->unit_stop2 = stop2;
            if (stop2 > 1) {
                k = 1;
                do {
                    int32_t d = su[k].peak - su[k - 1].peak;
                    if (d > rise) {
                        rise = d;
                        s->unit_stop2 = k;
                    }
                    ++k;
                } while (k < stop2);
            }
            stop2 = s->unit_stop2;
            s->unit_stop1 = s->seg_after_space != s->pos_after_space;
            if (s->unit_stop1 < stop2) {
                do {
                    if (su[s->unit_stop1].peak == 0) break;
                    s->unit_stop1++;
                } while (s->unit_stop1 < s->unit_stop2);
            }
            if (s->unit_stop1 == stop2) {
                OO_COVER("cursor_seek_setup/no_level");
                s->unit_stop1 = s->seg_after_space != s->pos_after_space;
                s->unit_stop2 = s->unit_stop1 + 2 >= stop2 ? stop2 : s->unit_stop1 + 2;
            }
        }
        break;
    default:
        s->first_half = 1;
        s->unit_stop2 = n - 1;
        s->unit_stop1 = s->seg_after_space != s->pos_after_space;
        break;
    }

    /* from the segment's units to the position's */
    off = oo_sub32(seg->unit, p->unit);
    r = oo_add32(s->unit_stop1, off);
    s->unit_stop1 = r < 0 ? 0 : r;
    r = oo_add32(off, s->unit_stop2);
    s->unit_stop2 = r < 0 ? 0 : r;
    if (s->unit_stop1 >= p->unit_count) s->unit_stop1 = p->unit_count;
    if (s->unit_stop2 >= p->unit_count) s->unit_stop2 = p->unit_count;

    /* the stretch's ends in the recording, in microseconds */
    pu = v->units + p->unit;
    start = pu[s->unit_stop1].length + pu[s->unit_stop1].start;
    s->seek_start = start;
    until = pu[s->unit_stop2].length + pu[s->unit_stop2].start;
    s->seek_until = until;
    s->seek_span = oo_div_round(oo_imul32(until - start, per_sample), 100);
    s->seek_start = oo_div_round(oo_imul32(start, per_sample), 100);
    s->seek_until = oo_div_round(oo_imul32(s->seek_until, per_sample), 100);

    /* the segment's duration over the position's (Q14) scales them */
    len = seg->w1C;
    dur = p->w06;
    while (len > 0x8000) {
        len >>= 1;
        dur >>= 1;
    }
    if (dur == 0) dur = 1;
    half = len > 0 && dur > 0 ? dur >> 1 : -(dur >> 1);
    s->seek_scale = oo_add32(oo_imul32(len, 0x4000), half) / dur;
    s->seek_t0 = oo_mul_q14(s->seek_start, s->seek_scale);
    s->seek_t1 = oo_sub32(s->f61B40, oo_mul_q14(oo_sub32(s->seek_end, s->seek_until), s->seek_scale));
    s->seek_dt = oo_sub32(s->seek_t1, s->seek_t0);
}

/* A3s.dll 0x2340C2C0: the seek's rate (Q14), the recording's span over the
 * time it has; with no time, the seek's end over the position's duration,
 * and the units go by time unless the stretch is empty at their end. */
static void seek_rate_setup(oo_synth *s)
{
    int32_t d = s->seek_dt, x;

    OO_COVER("cursor_seek_rate");
    if (d > 0) {
        x = s->seek_span;
        s->by_time = 0;
    } else {
        int32_t n = s->cursor->unit_count;
        OO_COVER("cursor_seek_rate/no_time");
        if (s->unit_stop1 != n || s->unit_stop2 != n) s->by_time = 1;
        x = s->seek_end;
        d = s->f61B40;
    }
    while (x > 0x8000) {
        x >>= 1;
        d = oo_sar32(d, 1);
    }
    if (d == 0) d = 1;
    if (x > 0 && d > 0)
        s->seek_rate = oo_add32(oo_imul32(x, 0x4000), oo_sar32(d, 1)) / d;
    else
        s->seek_rate = oo_sub32(oo_imul32(x, 0x4000), oo_sar32(d, 1)) / d;
}

/* A3s.dll 0x2340F380: every item of a history of unit parameters set to
 * the same 15 words (the original takes them by value). */
static void history_fill(oo_history *h, const int16_t values[15])
{
    int16_t v[15];
    int32_t k;

    OO_COVER("cursor_history_fill");
    memcpy(v, values, sizeof v);
    if (!h->data) return;
    for (k = 0; k < h->count; ++k) memcpy((uint8_t *)h->data + (size_t)k * sizeof v, v, sizeof v);
}

/* A3s.dll 0x2340FA30 */
void oo_synth_start(oo_synth *s)
{
    oo_position *p;
    int32_t *params;
    int32_t k;

    OO_COVER("synth_start");
    oo_tracks_init(s->tracks);
    s->pos = 2;
    s->next_pos = 3;
    p = &s->positions[2];
    s->cursor = p;
    params = (int32_t *)p->mem7C;
    if (!params) params = s->param_values;
    s->params = params;
    s->f61AB0 = s->f61AA8;
    s->unit_index = 0;
    s->prev_unit = -1;
    s->f61B40 = oo_imul32(p->ratio_den, 1000);
    s->seek_end = oo_imul32(p->seek_ms, 1000);
    s->contour = s->contours;
    s->time_b = 0;
    s->time_b_prev = 0;
    s->samples_a = 0;
    s->time_a = 0;
    s->samples_b = 0;
    s->fBF9A = 0;
    s->part = 0;
    s->samples_c = 0;
    s->time_c = 0;
    s->overrun = 0;
    s->period_us = 10000;
    s->end_time = oo_imul32(p->part[10], 1000);
    s->seek_time = 0;
    s->time_b = 0; /* the original clears these two twice */
    s->time_b_prev = 0;
    s->by_time = 0;
    s->unit_state = 0;
    s->f11708 = 0;
    position_timing(s);
    if (s->cursor->segment != (uint32_t)-1) {
        OO_COVER("synth_start/segment");
        seek_setup(s);
        seek_rate_setup(s);
        s->unit_state = s->by_time ? 6 : 0;
    }

    /* the tracks on the first unit, and the next (the position's second,
     * or the next position's first) */
    oo_tracks_shift(s->tracks, s->cursor->part[0], s->voice, s->end_time);
    p = s->cursor;
    if (p->parts > 1) {
        s->next_part = 1;
        oo_tracks_shift(s->tracks, p->part[1], s->voice, oo_imul32(p->part[11], 1000));
    } else {
        OO_COVER("synth_start/one_part");
        s->next_part = 0;
        oo_tracks_shift(s->tracks, s->positions[3].part[0], s->voice, oo_imul32(s->positions[3].part[10], 1000));
    }
    oo_tracks_plan(s->tracks, s->period_us, s->params[0]);
    s->state61B2C = 0;

    oo_resample_setup(s->unit_decim, s->unit_interp, s->voice->sample_rate, s->rate);
    s->dc_filter.w2 = 0.0;
    s->dc_filter.w1 = 0.0;
    s->unit_filter.w2 = 0.0;
    s->unit_filter.w1 = 0.0;
    for (k = 0; k < 2; ++k) {
        oo_history *h = s->hist[k];
        int32_t i;
        if (!h->data) continue;
        for (i = 0; i < h->count; ++i) ((int32_t *)h->data)[i] = 0;
    }
    history_fill(s->hist[2], oo_global_default_params());
}

/* A3s.dll 0x2340FCA0 */
uint8_t oo_synth_step(oo_synth *s)
{
    uint8_t moved = 0;
    oo_position *p;

    OO_COVER("synth_step");
    if (s->unit_state != 2 && s->time_c < s->end_time) return 0;
    s->overrun = oo_add32(s->overrun, oo_sub32(s->time_c, s->end_time));
    s->samples_c = 0;
    s->time_c = 0;
    if (s->state61B2C == 1) {
        /* past the last position: the utterance ends after this */
        OO_COVER("synth_step/past_end");
        s->pos++;
        s->next_pos++;
        s->end_time = 20000;
        s->cursor = &s->positions[s->pos];
        if (oo_tracks_shift_end(s->tracks)) s->state61B2C = 2;
        moved = 1;
    } else if (s->state61B2C == 0) {
        s->part++;
        p = s->cursor;
        if (s->part >= p->parts) {
            /* the position's last unit is over: its duration as spoken,
             * then the next position */
            int32_t rate = s->rate;
            OO_COVER("synth_step/next_position");
            p->ratio_den = (uint16_t)(rate ? oo_div_round(oo_imul32(s->samples_b, 1000), rate) : 0);
            s->pos++;
            s->next_pos++;
            s->part = 0;
            s->cursor = &s->positions[s->pos];
            position_timing(s);
            p = s->cursor;
            s->time_b = 0;
            s->time_b_prev = 0;
            s->samples_b = 0;
            s->unit_index = 0;
            s->prev_unit = -1;
            moved = 1;
            if (p->mem7C) s->params = (int32_t *)p->mem7C;
            if (p->place == 1) {
                OO_COVER("synth_step/next_contour");
                s->contour++;
                s->samples_a = 0;
                s->time_a = 0;
            }
            if (p->segment != (uint32_t)-1 && p->unit != -1) {
                seek_setup(s);
                seek_rate_setup(s);
            }
            s->unit_state = s->by_time ? 6 : 0;
        }
        p = s->cursor;
        s->end_time = oo_imul32(p->part[10 + s->part], 1000);
        s->next_part = s->part + 1;
        if (s->next_part >= p->parts) {
            /* the unit after is the next position's first, if any */
            const int32_t last = s->f61AAC + 2;
            s->next_part = 0;
            if (s->pos >= last) {
                OO_COVER("synth_step/ended");
                oo_tracks_shift_end(s->tracks);
                s->state61B2C = 2;
                moved = 0;
                goto plan;
            }
            if (s->next_pos >= last) {
                OO_COVER("synth_step/last_position");
                oo_tracks_shift_end(s->tracks);
                s->state61B2C = 1;
                moved = 1;
                goto plan;
            }
            p = &s->positions[s->next_pos];
        }
        oo_tracks_shift(s->tracks, p->part[s->next_part], s->voice, oo_imul32(p->part[10 + s->next_part], 1000));
    } else {
        OO_COVER("synth_step/after_end");
    }
plan:
    oo_tracks_plan(s->tracks, s->period_us, s->params[0]);
    return moved;
}
