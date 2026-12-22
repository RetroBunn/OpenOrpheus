/* accents.c - Swedish's and Norwegian's two word accents. See accents.h. */
#include "synth/accents.h"

#include <stddef.h>

#include "common/coverage.h"
#include "common/intops.h"

/* the slots there are, so that a walk ends whatever they hold */
#define SLOTS 504

static int main_stress(int32_t mark) { return mark == '1' || mark == 'A'; }

static int word_edge(const oo_synth_slot *e) { return (uint16_t)e->w2 == 0xE7FF || (e->w4 & 0xC000) != 0; }

const oo_accent_rec *oo_accent_choose(const uint8_t *tton, const oo_synth_slot *slots, int32_t at, int last)
{
    const oo_accent_rec *recs = (const oo_accent_rec *)(const void *)tton;
    int32_t k, start = at, here = at, stress = -1, two = -1, three = -1, end = -1, peak, place, strength, places;

    if (!recs || recs->mark != OO_ACCENTS) return NULL;
    OO_COVER("accent_choose");
    while (start > 0 && !word_edge(&slots[start - 1])) --start;
    /* each syllable starts with a mark's own slot (flag 0x1000) */
    while (here > start && !(slots[here].w4 & 0x1000)) --here;
    for (k = start; k < SLOTS && !word_edge(&slots[k]); ++k) {
        const int32_t mark = (uint16_t)slots[k].w12;
        if (!(slots[k].w4 & 0x1000)) continue;
        end = k;
        if (stress < 0) {
            if (main_stress(mark)) stress = k;
        } else if (mark == '3') {
            if (three < 0) three = k;
        } else if (mark == '2') {
            two = k; /* the last */
        }
    }
    peak = three >= 0 ? three : two;
    places = OO_ACCENT_PLACES;
    if (recs->count == 1) {
        OO_COVER("accent_choose/east");
        places = OO_ACCENT_EAST_PLACES;
        if (stress < 0 || here < stress) place = OO_ACCENT_EAST_WEAK;
        else if (here == end) {
            place = here == stress ? OO_ACCENT_EAST_ALONE : peak < 0 ? OO_ACCENT_EAST_END_ONE : OO_ACCENT_EAST_END_TWO;
        } else if (here == stress) place = peak < 0 ? OO_ACCENT_EAST_ONE : OO_ACCENT_EAST_TWO;
        else place = peak < 0 ? OO_ACCENT_EAST_LOW_ONE : OO_ACCENT_EAST_LOW_TWO;
    } else if (stress < 0 || here < stress) place = OO_ACCENT_WEAK;
    else if (here == stress) place = peak < 0 ? OO_ACCENT_ONE : OO_ACCENT_TWO;
    else if (here < peak) place = OO_ACCENT_BETWEEN;
    else if (here == peak) place = OO_ACCENT_PEAK;
    else place = OO_ACCENT_AFTER;
    strength = last ? 2 : stress >= 0 && (uint16_t)slots[stress].w12 == 'A' ? 1 : 0;
    recs += 1 + strength * places + place;
    return recs->mark == OO_ACCENTS ? recs : NULL;
}

/* From the first vowel (*from, ms) to the end of the last voiced sound (the
 * result), as the syllable's units are now: the pitch of the sounds after it
 * is not heard, so the contour ends there. A vowel too short for the movement
 * lets it go on through them, for SHORTEST ms in all. */
#define SHORTEST 150
static int32_t voiced_rhyme(const oo_synth_part *w, int32_t *from)
{
    int32_t ms = 0, u = 0, end = 0, start = -1, ph, j;
    for (ph = 0; ph < w->phonemes; ++ph) {
        const uint16_t flags = (uint16_t)w->ph_flags[ph];
        if (start < 0 && (flags & 0x800)) start = ms;
        for (j = 0; j < w->ph_units[ph]; ++j, ++u) {
            if (w->unit[u].unit != -1) ms = oo_add32(ms, w->unit[u].duration);
        }
        if (flags & 0x820) end = ms; /* a vowel, or a voiced consonant */
    }
    if (start < 0) start = 0; /* no vowel */
    if (end < oo_add32(start, SHORTEST)) end = oo_add32(start, SHORTEST);
    if (end > ms) end = ms;
    *from = start;
    return end;
}

void oo_accent_contour(oo_synth_part *w, const oo_synth_part *prev, const oo_accent_rec *rec, const int16_t *final)
{
    oo_contour *c = &w->contour;
    int32_t before, rhyme, n = rec->count, at = 0, k;

    OO_COVER("accent_contour");
    rhyme = voiced_rhyme(w, &before);
    rhyme = oo_sub32(rhyme, before);
    if (n < 1) n = 1;
    if (n > 5) n = 5;
    if (!prev) c->value0 = rec->cents[0];
    else c->value0 = prev->contour.count > 0 ? prev->contour.value[prev->contour.count - 1] : prev->contour.value0;
    c->kind = OO_ACCENTS;
    c->time0 = 0;
    c->no_clamp = 1;
    c->count = n;
    for (k = 0; k < n; ++k) {
        int32_t t = oo_add32(before, oo_div_round(oo_imul32(rhyme, rec->at[k]), 1000));
        if (t < at) t = at;
        c->value[k] = rec->cents[k];
        c->dur[k] = oo_sub32(t, at);
        at = t;
    }
    if (final) {
        OO_COVER("accent_contour/final");
        c->value[n - 1] = *final;
    }
    c->end_level = 1;
}
