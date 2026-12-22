/*
 * words.c - the words on their way into positions. See words.h.
 * Decompiled from A3s.dll 3.06; integer arithmetic only.
 */
#include "synth/words.h"

#include "common/coverage.h"
#include "common/intops.h"
#include "synth/formant.h"
#include "synth/synth.h"

/* A3s.dll 0x234114C0 */
int32_t oo_unit_duration(int32_t stress, int32_t f08, int32_t f04, uint8_t *lengthen, const oo_synth_slot *slot,
                         int32_t count, const int16_t *unit, const int16_t *pct)
{
    const uint16_t cur = (uint16_t)slot[0].w4;
    uint16_t prev = (uint16_t)slot[-1].w4, next = (uint16_t)slot[1].w4;
    const int strong = stress == 4 || stress == 1, weak = stress == 0;
    const int final = f08 == 3 || f08 == 4, phrase_end = f04 == 4 && final;
    int32_t inh, min, p = 100, f850, f800;

    OO_COVER("unit_duration");
    if (next & 0x1000) next = (uint16_t)slot[2].w4;
    if (prev & 0x1000) prev = count > 1 ? (uint16_t)slot[-2].w4 : 0x8000;
    inh = unit[1];
    min = unit[2];
    f850 = cur & 0x850;
    if (phrase_end) {
        if (f850 || *lengthen) {
            OO_COVER("unit_duration/phrase_end");
            p = oo_imul32(pct[2], 100) / 100;
            *lengthen = 1;
        }
    } else {
        *lengthen = 0;
        if (f850) p = oo_imul32(pct[3], 100) / 100;
    }
    if (!final && f850) p = oo_imul32(pct[4], p) / 100;
    if (f08 != 4 && f850) p = oo_imul32(pct[5], p) / 100;
    f800 = cur & 0x800;
    if (!f800 && !(prev & 0xC000)) p = oo_imul32(pct[6], p) / 100;
    if (!strong) {
        if (f850) p = oo_imul32(f08 == 2 ? pct[7] : pct[8], p) / 100;
        else p = oo_imul32((cur & 0x80) && (next & 0x800) ? pct[9] : pct[10], p) / 100;
    }
    if (f800) {
        if (stress == 4 && f04 != 4) p = oo_imul32(pct[11], p) / 100;
        if (phrase_end) {
            OO_COVER("unit_duration/f800_end");
            if ((next & 0x420) == 0x420) p = oo_imul32(pct[12], p) / 100;
            else if (next & 0x400) p = oo_imul32(pct[13], p) / 100;
            if ((next & 0x220) == 0x220) p = oo_imul32(pct[14], p) / 100;
            if ((next & 0x100) && weak) p = oo_imul32(pct[15], p) / 100;
            if ((next & 0x8000) && strong) p = oo_imul32(pct[16], p) / 100;
        } else {
            OO_COVER("unit_duration/f800");
            if ((next & 0x420) == 0x420) p = oo_imul32(pct[17], p) / 100;
            else if (next & 0x400) p = oo_imul32(pct[18], p) / 100;
            if ((next & 0x220) == 0x220) p = oo_imul32(pct[19], p) / 100;
            if ((next & 0x100) && !weak) p = oo_imul32(pct[20], p) / 100;
            if (final && strong) p = oo_imul32(pct[21], p) / 100;
        }
        if (next & 0x800) p = oo_imul32(pct[22], p) / 100;
        if (prev & 0x800) p = oo_imul32(pct[23], p) / 100;
    } else {
        if (next & 0x780) p = oo_imul32(pct[24], p) / 100;
        if (prev & 0x780) p = oo_imul32(pct[25], p) / 100;
    }
    if (weak) {
        OO_COVER("unit_duration/unstressed");
        inh = oo_imul32(inh, 90) / 100;
        min = oo_imul32(min, 40) / 100;
    }
    return oo_add32(oo_div_round(oo_imul32(oo_sub32(inh, min), p), 100), min);
}

/* A3s.dll 0x23410E50 */
void oo_word_fit(oo_synth_part *w, int32_t total, int32_t stretch, int32_t limit)
{
    const int32_t len = w->duration;
    int32_t f = 100, k;

    OO_COVER("word_fit");
    if (total < len) {
        OO_COVER("word_fit/early");
        w->contour.time0 = oo_sub32(len, total);
        return;
    }
    w->contour.time0 = 0;
    if (stretch) {
        int32_t by = 0, sum = 0;
        OO_COVER("word_fit/stretch");
        if (len != 0) by = oo_div_round(oo_imul32(total, 100), len);
        if (by > limit) by = limit;
        for (k = 0; k < w->units; ++k) {
            const int32_t d = oo_div_round(oo_imul32(w->unit[k].duration, by), 100);
            sum = oo_add32(sum, d);
            w->unit[k].duration = d;
        }
        w->duration = sum;
    }
    if (total > 0) f = oo_div_round(oo_imul32(w->duration, 100), total);
    for (k = 0; k < w->contour.count; ++k) {
        w->contour.dur[k] = oo_div_round(oo_imul32(w->contour.dur[k], f), 100);
        w->contour.value[k] = oo_div_round(oo_imul32(w->contour.value[k], f), 100);
    }
}

/* A3s.dll 0x23411A20: a level stepped by the sign of `dir`, kept to 0..2. */
static void level_step(int32_t *level, int32_t dir)
{
    int32_t v;

    OO_COVER("word_level_step");
    *level = oo_add32(*level, dir < 0 ? -1 : dir > 0 ? 1 : 0);
    v = *level;
    *level = v <= 0 ? 0 : v >= 2 ? 2 : v;
}

/* the value of a level: the pitch's low, middle or high */
static int32_t level_value(const oo_pitch *pt, int32_t level)
{
    if (level == 0) return -pt->down;
    return level == 2 ? pt->up : 0;
}

/* A3s.dll 0x23411D10 */
void oo_word_contour(oo_synth_part *w, const oo_pitch_info *tunes, const oo_pitch *pt, const int16_t *rec)
{
    oo_contour *c = &w->contour;
    int32_t level, sum = 0, n, k;

    OO_COVER("word_contour");
    c->no_clamp = 0;
    c->count = 0;
    c->dur[0] = 0;
    c->value[0] = 0;
    c->time0 = 0;
    c->kind = rec[2];
    if (rec[2] != -1) {
        c->level = rec[2];
        if (c->level == 0) c->value0 = -pt->down;
        else if (c->level == 1) c->value0 = 0;
        else if (c->level == 2) c->value0 = pt->up;
    }
    level = c->level;

    if (w->tone == 0 && w->f04 == 4 && (w->f08 == 3 || w->f08 == 4)) {
        /* the last word of a phrase, without a tone: one point, the tune's */
        const oo_pitch_info *tune = tunes + pt->tune;
        const int32_t d = w->duration;
        int32_t v;
        OO_COVER("word_contour/final");
        c->no_clamp = 1;
        c->count = 1;
        if (d == 0) {
            c->end_level = level;
            return;
        }
        v = tune->final;
        if (level == 0) {
            if (pt->ending == 1) v += tune->range;
        } else if (level == 2) {
            if (pt->ending != 1 && pt->ending != 3 && pt->ending != 5) v += -(tune->range / 2);
        }
        if (pt->ending == 3 || pt->ending == 5) {
            c->time0 = d / 2;
            c->dur[0] = d / 2;
        } else {
            c->time0 = 0;
            c->dur[0] = d;
        }
        c->value[0] = v;
        level_step(&level, v);
        c->end_level = level;
        return;
    }

    /* the points of the record's row for the starting level: each a rate
     * in cents a millisecond, taking the time it needs to reach the next
     * level at that rate, or for 0 an equal share of the word */
    c->no_clamp = 0;
    if (level >= 3) c->level = 2;
    if (c->level < 0) c->level = 0;
    level = c->level;
    n = rec[6 * level + 4];
    c->count = n;
    if (n == 0) {
        c->end_level = level;
        return;
    }
    if (n > 0) {
        k = 0;
        do {
            const int32_t cents = oo_imul32(rec[6 * c->level + 5 + k], 1000);
            int32_t d = c->count ? oo_div_round(w->duration, c->count) : 0;
            if (cents > 0) {
                if (level == 1) d = (int16_t)(oo_imul32(pt->up, 1000) / oo_abs32(cents));
                else if (level == 0) d = (int16_t)(oo_imul32(pt->down, 1000) / oo_abs32(cents));
            } else if (cents < 0) {
                if (level == 2) d = (int16_t)(oo_imul32(pt->up, 1000) / oo_abs32(cents));
                else if (level == 1) d = (int16_t)(oo_imul32(pt->down, 1000) / oo_abs32(cents));
            }
            level += cents < 0 ? -1 : cents > 0 ? 1 : 0;
            if (level <= 0) level = 0;
            else if (level >= 2) level = 2;
            sum = oo_add32(sum, d);
            c->dur[k] = d;
            c->value[k] = level_value(pt, level);
            ++k;
        } while (k < c->count);
    }
    oo_word_fit(w, sum, rec[0], rec[1]);
    c->end_level = level;
}

/* A3s.dll 0x23412010 */
void oo_word_at_speed(oo_synth_part *w, int32_t speed)
{
    int32_t sum = 0, u = 0, ph, j, points = 0, f = 100, k;

    OO_COVER("word_at_speed");
    for (ph = 0; ph < w->phonemes; ++ph) {
        const uint16_t flags = (uint16_t)w->ph_flags[ph];
        for (j = 0; j < w->ph_units[ph]; ++j, ++u) {
            if (w->unit[u].unit != -1) {
                int32_t d = w->unit[u].duration;
                if (speed > 100 || flags != 0x200) d = oo_ms_at_speed(d, speed);
                sum = oo_add32(sum, d);
                w->unit[u].duration = d;
            }
        }
    }
    for (k = 0; k < w->contour.count; ++k) points = oo_add32(points, w->contour.dur[k]);
    if (sum > 0) f = w->duration ? oo_div_round(oo_imul32(sum, 100), w->duration) : 0;
    w->duration = sum;
    if (f <= 100) {
        oo_word_fit(w, points, 0, 100);
        return;
    }
    OO_COVER("word_at_speed/longer");
    w->contour.time0 = oo_div_round(oo_imul32(w->contour.time0, f), 100);
    for (k = 0; k < w->contour.count; ++k) w->contour.dur[k] = oo_div_round(oo_imul32(w->contour.dur[k], f), 100);
}

/* A3s.dll 0x23410E00 */
void oo_word_follow(oo_synth_part *w, const oo_synth_part *prev)
{
    OO_COVER("word_follow");
    oo_synth_part_reset(w);
    w->contour.level = prev->contour.end_level;
    if (prev->contour.count != 0) {
        w->contour.value0 = prev->contour.value[prev->contour.count - 1];
    } else {
        OO_COVER("word_follow/no_points");
        w->contour.value0 = prev->contour.value0;
    }
    w->contour.no_clamp = 0;
    w->f04 = prev->f04;
    w->f08 = prev->f08;
}
