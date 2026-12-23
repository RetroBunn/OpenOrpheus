/*
 * prosody.c - which unit, its parameters, the pitch and the level, before
 * each block. See prosody.h. Decompiled from A3s.dll 3.06; integer
 * arithmetic only.
 */
#include "synth/prosody.h"

#include <string.h>

#include "common/coverage.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "platform.h"

/* A3s.dll 0x23421C40 */
int32_t oo_mul_q14(int32_t a, int32_t b)
{
    int32_t ma = a < 0 ? oo_sub32(0, a) : a, mb = b < 0 ? oo_sub32(0, b) : b, q = 0x4000;
    int32_t sign = (a < 0) != (b < 0) ? -1 : 1;

    OO_COVER("mul_q14");
    if (ma > 0x4000) {
        do {
            if (!q) break;
            ma = oo_sar32(ma, 1);
            a = oo_sar32(a, 1);
            q >>= 1;
        } while (ma > 0x4000);
    }
    if (mb > 0x4000) {
        do {
            if (!q) {
                OO_COVER("mul_q14/out_of_bits");
                return (int32_t)((uint32_t)sign << 28);
            }
            mb = oo_sar32(mb, 1);
            b = oo_sar32(b, 1);
            q >>= 1;
        } while (mb > 0x4000);
    }
    if (!q) {
        OO_COVER("mul_q14/out_of_bits");
        return (int32_t)((uint32_t)sign << 28);
    }
    return oo_imul32(a, b) / q;
}

/* A3s.dll 0x2340C080: find the unit and offset at the seek time, and with
 * a join of 50 or more the blend between that unit and the next. */
static void units_seek(oo_synth *s)
{
    const oo_voice_header *v = s->voice;
    const oo_position *cur = s->cursor;
    const oo_unit_record *rec = v->units + cur->unit;
    int32_t sr = v->sample_rate, per_sample, t, pos, last, a;
    int blend = cur->join >= 50;

    OO_COVER("units_seek");
    /* the duration of a sample, in units of 10 ns */
    per_sample = sr ? oo_add32(oo_half_abs(sr), 100000000) / sr : 0;
    t = oo_mul_q14(oo_sub32(s->time_b, s->seek_t0), s->seek_rate); /* the original computes it twice */
    if (t < 0) t = 0;
    s->seek_time = oo_add32(s->seek_start, t);
    pos = per_sample ? oo_div_round(oo_imul32(s->seek_time, 100), per_sample) : 0;
    s->unit_pos = pos;

    s->unit_a = 0;
    last = cur->unit_count - 1;
    if (last > 0) {
        do {
            if (rec[s->unit_a].start > pos) break;
            s->unit_a++;
        } while (s->unit_a < last);
    }
    if (rec[s->unit_a].start > pos && s->unit_a > 0) s->unit_a--;
    a = s->unit_a;
    pos = oo_sub32(pos, rec[a].start);
    s->unit_pos = pos;

    if (blend) {
        uint16_t len = rec[a].length;
        int16_t w;
        OO_COVER("units_seek/blend");
        s->unit_b = a + 1;
        w = len ? (int16_t)oo_div_round(oo_imul32(pos, 100), len) : 0;
        if (w <= 0) {
            w = 0;
        } else if (w >= 100) {
            w = 100;
        }
        s->weight_b = (uint16_t)w;
        s->weight_a = (uint16_t)(100 - w);
        s->unit_pos = 0;
        s->unit_index = w < 50 ? a : a + 1;
    } else {
        int32_t end = rec[a].length - 1;
        s->unit_b = a;
        s->unit_index = a;
        s->weight_a = 100;
        s->weight_b = 0;
        s->unit_pos = pos < end ? pos : end;
    }
}

/* A3s.dll 0x2340C370 */
int32_t oo_units_choose(oo_synth *s)
{
    const oo_position *cur = s->cursor;
    int32_t count = cur->unit_count;
    uint16_t kind = cur->kind;
    int keep_in = kind == 1 || kind == 2 || kind == 7;

    OO_COVER("units_choose");
    s->unit_pos = 0;
    switch ((uint32_t)s->unit_state) {
    case 0: { /* the position starts */
        int32_t last = oo_sub32(s->unit_stop1, 1);
        OO_COVER("units_choose/start");
        if (last < 0) last = 0;
        s->prev_unit = -1;
        s->unit_index = 0;
        s->unit_a = 0;
        s->unit_b = 0;
        s->weight_a = 100;
        s->weight_b = 0;
        s->seek_time = 0;
        s->unit_last = last;
        s->unit_state = last <= 0 ? 3 : 1;
        break;
    }
    case 1: /* step to the next unit */
        OO_COVER("units_choose/step");
        s->unit_a = oo_add32(s->unit_a, 1);
        s->unit_b = oo_add32(s->unit_b, 1);
        s->prev_unit = s->unit_index;
        s->unit_index = oo_add32(s->unit_index, 1);
        s->unit_pos = 0;
        if (s->unit_index >= count - 1)
            s->unit_state = 2;
        else if (s->unit_index >= s->unit_last)
            s->unit_state = 3;
        break;
    case 2: /* hold */
        OO_COVER("units_choose/hold");
        s->prev_unit = s->unit_index;
        break;
    case 3:
        OO_COVER("units_choose/seek_start");
        s->seek_time = s->seek_start;
        s->unit_state = 4;
        /* fall through */
    case 4: /* follow the seek time */
        OO_COVER("units_choose/seek");
        s->prev_unit = s->unit_index;
        units_seek(s);
        if (s->seek_time >= s->seek_end) {
            s->unit_state = 2;
            s->unit_last = count - 1;
            s->no_units = 0;
        } else if (s->seek_time >= s->seek_until) {
            s->unit_state = 1;
            s->unit_last = count - 1;
            s->no_units = 0;
        }
        break;
    case 6: { /* the unit for the time within the position */
        int32_t d = s->f61B40, i;
        OO_COVER("units_choose/by_time");
        s->prev_unit = s->unit_index;
        i = d ? oo_div_round(oo_imul32(s->time_b, count - 1), d) : 0;
        s->unit_index = i;
        if (keep_in) {
            s->no_units = 0;
            if (s->prev_unit < s->unit_stop1 && i > s->unit_stop1) s->unit_index = s->unit_stop1;
            if (s->prev_unit < s->unit_stop2 && s->unit_index > s->unit_stop2) s->unit_index = s->unit_stop2;
        }
        break;
    }
    default: /* 5 and others: step */
        OO_COVER("units_choose/other");
        s->prev_unit = s->unit_index;
        s->unit_index = oo_add32(s->unit_index, 1);
        break;
    }
    if (count > 0 && s->unit_b >= count) { /* past the last unit: stay on it */
        OO_COVER("units_choose/past_end");
        s->weight_b = 0;
        s->unit_a = count - 1;
        s->unit_index = count - 1;
        s->unit_b = count - 1;
        s->weight_a = 100;
        return count - 1;
    }
    return s->unit_index;
}

/* A3s.dll 0x23422410: a unit's 15 parameter words. */
static void unit_params_of(int16_t dst[15], const oo_unit_record *rec)
{
    int i;
    for (i = 0; i < 15; ++i) dst[i] = rec->params[i];
}

/* A3s.dll 0x23421D70: a = (a * wa + b * wb + 50) / 100, word by word. */
static void blend_params(int16_t *a, const int16_t *b, int32_t na, int32_t nb, int16_t wa, int16_t wb)
{
    int32_t n = na < nb ? na : nb, i;
    for (i = 0; i < n; ++i) a[i] = (int16_t)(oo_add32(oo_add32(b[i] * wb, a[i] * wa), 50) / 100);
}

/* A3s.dll 0x23421CD0 */
static void copy_params(const int16_t *src, int16_t *dst, int32_t n)
{
    int32_t i;
    for (i = 0; i < n; ++i) dst[i] = src[i];
}

/* A3s.dll 0x2340E290 */
int32_t oo_units_params(oo_synth *s)
{
    int32_t pitch;

    OO_COVER("units_params");
    memcpy(s->unit_params, oo_global_default_params(), sizeof s->unit_params);
    if (s->state61B2C != 2 && s->cursor->unit != -1) {
        const oo_unit_record *units = s->voice->units + s->cursor->unit;
        const oo_unit_record *a = oo_global_default_unit(), *c = a, *b = a;
        if (!s->no_units) {
            a = units + s->unit_a;
            c = units + s->unit_index;
            b = units + s->unit_b;
        }
        if (s->unit_a == s->unit_b) {
            unit_params_of(s->unit_params, c);
        } else {
            int16_t pa[15], pb[15];
            OO_COVER("units_params/blend");
            memcpy(pa, oo_global_default_params(), sizeof pa);
            memcpy(pb, oo_global_default_params(), sizeof pb);
            unit_params_of(pa, a);
            unit_params_of(pb, b);
            blend_params(pa, pb, 15, 15, (int16_t)s->weight_a, (int16_t)s->weight_b);
            copy_params(pa, s->unit_params, 15);
        }
    }

    pitch = oo_pitch_at(&s->pitch, oo_div_round(s->time_a, 1000), s->contour, s->f61AB0, s->f61AA8, s->params);
    s->unit_params[OO_UP_PITCH] = (int16_t)pitch;
    if (pitch <= 32) {
        OO_COVER("units_params/floor");
        s->period_us = 10000;
        return pitch; /* what the original leaves in eax here */
    }
    s->period_us = pitch ? oo_add32(oo_half_abs(pitch), 1000000) / pitch : 0;
    return s->period_us;
}

/* A3s.dll 0x23411A60: the contour's value at t (ms), linear between its points. */
static int32_t contour_at(const oo_contour *c, int32_t t)
{
    int32_t t0 = c->time0, v = c->value0, d, slope, k = 0;

    OO_COVER("contour_at");
    if (!c->count || t < t0) return v;
    d = c->dur[0] < 1 ? 1 : c->dur[0];
    slope = oo_imul32(oo_sub32(c->value[0], v), 1000) / d;
    {
        int32_t end = t0;
        for (k = 0; k < c->count;) {
            end = oo_add32(end, c->dur[k]);
            if (end >= t) break;
            v = c->value[k];
            ++k;
            t0 = end;
        }
    }
    if (k == 0) return oo_add32(oo_imul32(oo_sub32(t, t0), slope) / 1000, v);
    if (k >= c->count) {
        OO_COVER("contour_at/after");
        return v;
    }
    d = c->dur[k] < 1 ? 1 : c->dur[k];
    slope = oo_imul32(oo_sub32(c->value[k], c->value[k - 1]), 1000) / d;
    return oo_add32(oo_imul32(slope, oo_sub32(t, t0)) / 1000, v);
}

/* A3s.dll 0x23411210: percent for `cents`, 2^(cents/1200) * 100, from the
 * table and whole octaves; below 0, its inverse. */
static int32_t pitch_ratio(const oo_pitch *p, int32_t cents)
{
    int neg = cents < 0;
    int32_t c = neg ? oo_sub32(0, cents) : cents, mul = 100, r;

    OO_COVER("pitch_ratio");
    if (c >= 1200) {
        uint32_t oct = (uint32_t)c / 1200u;
        OO_COVER("pitch_ratio/octaves");
        c -= (int32_t)(oct * 1200u);
        do {
            mul = oo_add32(mul, mul);
        } while (--oct);
    }
    r = oo_div_round(oo_imul32(p->ratio[c], mul), 100);
    if (neg) {
        OO_COVER("pitch_ratio/down");
        return r ? oo_add32(oo_half_abs(r), 10000) / r : 0;
    }
    return r;
}

/* A3s.dll 0x23412200 */
int32_t oo_pitch_at(oo_pitch *p, int32_t t_ms, const oo_contour *c, int32_t time_left, int32_t f61AA8,
                    const int32_t *params)
{
    int32_t base = params[1], scale = oo_add32(params[17], params[17]), span = oo_add32(f61AA8, f61AA8);
    int32_t range, mid, high, low, x, hz;

    OO_COVER("pitch_at");
    /* the range shrinks as time_left runs down */
    range = oo_imul32(p->info->range / 2, oo_add32(time_left, f61AA8));
    p->up = span ? oo_div_round(range, span) : 0;
    p->down = span ? oo_div_round(range, span) : 0;
    /* the middle declines with time_left */
    mid = oo_div_round(oo_sub32(0, oo_imul32(p->declination, time_left)), 1000);
    mid = oo_sub32(mid, p->center / 2);
    low = oo_sub32(mid, p->down);
    high = oo_add32(p->up, mid);
    p->mid = mid;
    p->high = high;
    p->low = low;
    p->contour_value = contour_at(c, t_ms);
    x = oo_add32(mid, p->contour_value);
    if (!c->no_clamp) {
        if ((x > low ? x : low) >= high) {
            OO_COVER("pitch_at/high");
            x = high;
        } else if (x <= low) {
            OO_COVER("pitch_at/low");
            x = low;
        }
    }
    hz = oo_imul32(pitch_ratio(p, oo_div_round(oo_imul32(x, scale), 100)), base) / 100;
    if (hz < 32) {
        OO_COVER("pitch_at/floor");
        return 32;
    }
    if (hz > 640) {
        OO_COVER("pitch_at/ceiling");
        return 640;
    }
    return hz;
}

/* A3s.dll 0x2340E490 */
int32_t oo_units_level(oo_synth *s)
{
    const oo_position *rec = &s->positions[s->pos];
    int32_t t = s->time_b, start = rec->start;

    OO_COVER("units_level");
    s->level = rec->level;
    if (t < start) {
        if (s->pos >= 2) { /* coming from the previous position's level */
            const oo_position *prev = rec - 1;
            int32_t gap = oo_sub32(oo_imul32(prev->ratio_den, 1000), prev->start), span, slope;
            OO_COVER("units_level/from_previous");
            if (gap < 0) gap = 0;
            span = oo_add32(start, gap);
            slope = span ? oo_div_round(oo_imul32(oo_sub32(rec->level, prev->level), 10000), span) : 0;
            s->level = oo_add32(prev->level, oo_div_round(oo_imul32(oo_add32(gap, s->time_b), slope), 10000));
        }
    } else if (t > start) {
        if (s->pos < oo_add32(s->f61AAC, 2)) { /* going to the next position's level */
            const oo_position *next = rec + 1;
            int32_t gap = oo_sub32(oo_imul32(rec->ratio_den, 1000), start), span, slope;
            OO_COVER("units_level/to_next");
            if (gap < 0) gap = 0;
            span = oo_add32(next->start, gap);
            slope = span ? oo_div_round(oo_imul32(oo_sub32(next->level, rec->level), 10000), span) : 0;
            s->level = oo_add32(rec->level, oo_div_round(oo_imul32(oo_sub32(s->time_b, start), slope), 10000));
        }
    } else {
        /* exactly at the start: the level as it is, even negative; the
         * original returns the position it read first */
        OO_COVER("units_level/at_start");
        return s->pos;
    }
    if (s->level < 0) s->level = 0;
    return s->level;
}

/* ---- the sentence state ---- */

/* A3s.dll 0x23410FE0 */
void oo_pitch_reset(oo_pitch *p)
{
    OO_COVER("pitch_reset");
    p->down = 0;
    p->up = 0;
    p->low = 0;
    p->mid = 0;
    p->high = 0;
    p->center = 0;
    p->declination = 0;
    p->contour_value = 0;
    p->question = 3;
    p->ending = 0;
    p->tune = 0;
    p->prev_ending = 0;
    p->info = NULL;
}

/* 3.06 resets the pitch's state before every utterance (0x23412E00 calls the
 * reset above), so an utterance never knows how the one before it ended: the
 * rules for a phrase that follows a comma or a line break (the low start in
 * oo_pitch_tune, the halved fall in oo_pitch_range) never apply, and a question
 * word before a comma is forgotten ("Where are you going, Tom?" rises on Tom).
 * Orpheus 3.03 has the same rules and resets the state only when a channel
 * opens or is muted (its reset is 0x23416F20, its next utterance 0x23418D40),
 * so there a sentence goes on after its commas. So does OpenOrpheus's, when the
 * synthesis is not exact. One thing is not 3.03's: a question word whose text
 * ended with no question mark ("What is new") is forgotten with that text, or
 * a "Save the file?" sent after it would fall like an answer. */
void oo_pitch_next(oo_pitch *p)
{
    if (oo_plat_exact_synthesis()) oo_pitch_reset(p);
}

void oo_pitch_text_end(oo_pitch *p)
{
    if (oo_plat_exact_synthesis()) return;
    OO_COVER("pitch_text_end");
    p->question = 3;
}

void oo_pitch_forget(oo_pitch *p)
{
    if (!oo_plat_exact_synthesis()) oo_pitch_reset(p);
}

oo_pitch_memory oo_pitch_remember(const oo_pitch *p)
{
    oo_pitch_memory m;
    m.question = p->question;
    m.ending = p->ending;
    m.tune = p->tune;
    m.prev_ending = p->prev_ending;
    return m;
}

void oo_pitch_recall(oo_pitch *p, const oo_pitch_memory *m)
{
    if (oo_plat_exact_synthesis()) return;
    OO_COVER("pitch_recall");
    p->question = m->question;
    p->ending = m->ending;
    p->tune = m->tune;
    p->prev_ending = m->prev_ending;
}

/* A3s.dll 0x23411040 */
int32_t oo_pitch_question(oo_pitch *p, uint8_t marked, const oo_sym *last)
{
    OO_COVER("pitch_question");
    if (p->question != 3) return p->question;
    if (marked) {
        p->question = 2;
        return p->question;
    }
    switch (last->code2) {
    case '!':
    case '.': p->question = 0; break;
    case '?': p->question = 1; break;
    default: break;
    }
    return p->question;
}

/* A3s.dll 0x234110A0 */
int32_t oo_pitch_ending(oo_pitch *p, const oo_sym *last)
{
    OO_COVER("pitch_ending");
    switch (last->code2) {
    case 10: p->ending = 5; break;
    case '!':
        p->ending = 2;
        p->question = 3;
        break;
    case '.':
        p->ending = 0;
        p->question = 3;
        break;
    case ':': p->ending = 0; break;
    case '?':
        p->ending = p->question == 2 ? 4 : 1;
        p->question = 3;
        break;
    default: p->ending = 3; break;
    }
    p->tune = p->ending;
    if (p->ending == 5) p->tune = 3;
    if (p->ending == 4) p->tune = 0;
    return p->ending;
}

/* A3s.dll 0x234112C0 */
void oo_pitch_tune(oo_pitch *p, const oo_pitch_info *tunes, oo_synth_part *w)
{
    const oo_pitch_info *t = tunes + p->tune;
    int32_t level = 0;

    OO_COVER("pitch_tune");
    p->info = t;
    p->up = t->range / 2;
    p->down = t->range / 2;
    if (p->prev_ending != 3 && p->prev_ending != 5) {
        switch ((uint32_t)p->ending) {
        case 0:
        case 3:
        case 5:
            level = 1;
            break;
        case 2:
            level = 2;
            break;
        default:
            break;
        }
    }
    if (level == 0) p->contour_value = -p->down;
    else if (level == 2) p->contour_value = p->up;
    else p->contour_value = 0;
    w->contour.level = level;
    w->contour.end_level = level;
    w->contour.value0 = p->contour_value;
}

/* A3s.dll 0x23411380 */
void oo_pitch_range(oo_pitch *p, int32_t total)
{
    const oo_pitch_info *t = p->info;
    int32_t center;

    OO_COVER("pitch_range");
    if (total > 5000) {
        OO_COVER("pitch_range/long");
        p->declination = (int16_t)(total ? oo_div_round(oo_imul32(t->fall_long, 1000), total) : 0);
        center = -t->fall_long;
    } else {
        const int32_t n = oo_add32(total, 1500);
        p->declination = (int16_t)(n ? oo_div_round(oo_imul32(t->fall_short, 1000), n) : 0);
        center = oo_imul32(p->declination, total) / -1000;
    }
    p->center = center;
    p->up = t->range / 2;
    p->down = t->range / 2;
    if (p->prev_ending == 3 || p->prev_ending == 5) {
        OO_COVER("pitch_range/halved");
        p->center /= 2;
        p->declination /= 2;
    }
    p->mid = p->center / 4;
    p->high = oo_add32(p->up, p->mid);
    p->low = oo_sub32(p->mid, p->down);
}
