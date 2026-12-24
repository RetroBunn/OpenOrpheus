/*
 * utterance.c - an utterance's words on their way into positions. See
 * utterance.h. Decompiled from A3s.dll 3.06; integer arithmetic only.
 */
#include "synth/utterance.h"

#include <stddef.h>
#include <string.h>

#include "common/buffer.h"
#include "common/coverage.h"
#include "common/intops.h"
#include "engine/params.h"
#include "engine/sfx.h"
#include "engine/voicefile.h"
#include "platform.h"
#include "synth/fsynth.h"
#include "synth/prosody.h"
#include "synth/synth.h"
#include "synth/accents.h"
#include "synth/tones.h"
#include "synth/words.h"
#include "text/symbols.h"

/* A3s.dll 0x23413230: the next parameter change queued with the text, if
 * there is one: applied, with a sound (change 13) or a pause (change 4, a
 * silence for each 10 ms) queued. */
static uint8_t take_change(oo_synth *s)
{
    int32_t kv[2];

    OO_COVER("synth_take_change");
    if (!s->changes || !oo_list_get(s->changes, kv)) return 0;
    oo_params_set(s->aux, s->param_values, kv[0], kv[1]);
    if (kv[0] == 13) {
        OO_COVER("synth_take_change/sound");
        oo_sfx_queue(s->sfx, (int16_t)oo_add32(kv[1], 1));
        s->sfx_queued++;
    }
    if (kv[0] == 4 && kv[1] != 0) {
        int32_t n = oo_div_round(kv[1], 10);
        OO_COVER("synth_take_change/pause");
        while (n != 0) {
            n = oo_sub32(n, 1);
            oo_sfx_queue(s->sfx, 0);
            s->sfx_queued++;
        }
    }
    return 1;
}

/* A3s.dll 0x234142A0 */
uint8_t oo_synth_slot_events(oo_synth *s, oo_synth_slot *slot, void *unit_synth)
{
    uint32_t n = (uint16_t)slot->w10;
    uint16_t flags;

    OO_COVER("synth_slot_events");
    if (n == 0) return 0;
    do {
        --n;
        take_change(s);
    } while (n);
    flags = (uint16_t)slot->wE;
    if (flags & 0x10) {
        OO_COVER("synth_slot_events/voice");
        oo_synth_set_voice(s, s->param_values[12], s->param_values[7], !(flags & 0x400), !(flags & 0x800));
        oo_fs_reset((oo_fsynth *)unit_synth, s->flag61AB5);
        /* the original then calls an empty function with the voice (0x234014F0) */
    }
    if (flags & 0x20) {
        OO_COVER("synth_slot_events/mark");
        s->mark_value[s->f61AAC + 2] = s->param_values[14];
        s->mark_set[s->f61AAC + 2] = 1;
        s->marks++;
    }
    if (flags & 0x40) {
        OO_COVER("synth_slot_events/balance");
        s->balance[s->f61AAC + 2] = s->param_values[9];
        s->balance_set[s->f61AAC + 2] = 1;
        s->marks++;
    }
    slot->w10 = 0;
    slot->wE = 0;
    return 1;
}

/* A3s.dll 0x234131D0: the word cursors on the next word; 0 at the end. */
static uint8_t next_word(oo_synth *s)
{
    OO_COVER("synth_next_word");
    s->word_prev = s->word;
    s->word = s->word_next;
    if ((uint16_t)s->slots[s->word].w2 == 0xE7FF) return 0;
    do {
        s->word_next++;
    } while ((uint16_t)s->slots[s->word_next].w2 != 0xE7FF && !(s->slots[s->word_next].w4 & 0x5000));
    return (uint16_t)s->slots[s->word_next].w2 != 0xE7FF;
}

/* A3s.dll 0x23413500: a word whose phrase ends at a '|' is in place 3. */
static void phrase_mark(const oo_synth *s, oo_synth_part *w)
{
    const oo_synth_slot *e = &s->slots[s->word];
    int32_t k = 1;

    OO_COVER("synth_phrase_mark");
    if (!(e->w4 & 0x8000)) {
        while (k < s->slot_count) {
            ++e;
            ++k;
            if (e->w4 & 0x8000) break;
        }
    }
    if (e->w12 == '|') {
        OO_COVER("synth_phrase_mark/bar");
        w->f04 = 3;
    }
}

/* A3s.dll 0x23413550: the word's place in its phrase (f04, f08) and its
 * stress mark. */
static void word_place(oo_synth *s)
{
    const oo_synth_slot *first = &s->slots[s->word], *after = &s->slots[s->word_next];
    oo_synth_part *w = s->parts[0];

    OO_COVER("synth_word_place");
    if (w->f04 == 1 || (first[-1].w4 & 0x8000)) {
        if (w->f04 != 4) {
            const oo_synth_slot *e = first;
            int32_t k = 1;
            if (!(e->w4 & 0xC000)) {
                while (k < s->slot_count) {
                    ++e;
                    ++k;
                    if (e->w4 & 0xC000) break;
                }
            }
            if (e->w4 & 0x8000) {
                while (k < s->slot_count) {
                    ++e;
                    ++k;
                    if (!(e->w4 & 0x8000)) break;
                }
            }
            if (s->slot_count == 0 || k == s->slot_count || (e->w4 & 0x4000)) w->f04 = 4;
        }
        switch (w->f04) {
        case 1:
            if (s->words > 0 && (first[-1].w4 & 0x8000)) {
                w->f04 = 2;
                phrase_mark(s, w);
            }
            break;
        case 2:
            phrase_mark(s, w);
            break;
        case 3:
            w->f04 = 2;
            break;
        default:
            break;
        }
    }
    if ((after[-1].w4 & 0x8000) || (after->w4 & 0x4000) || (uint16_t)after->w2 == 0xE7FF) {
        w->f08 = s->words == 0 || (uint16_t)first[-1].w4 == 0x8000 ? 4 : 3;
    } else {
        if ((uint16_t)first[-1].w4 == 0x8000) w->f08 = 1;
        if (first[-1].w4 & 0xFF0) w->f08 = 2;
    }
    switch ((uint16_t)first->w12) {
    case '1':
        w->stress = 1;
        break;
    case '2':
        w->stress = 2;
        break;
    case '3':
        w->stress = 3;
        break;
    case 'A':
        w->stress = 4;
        break;
    default:
        w->stress = 0;
        break;
    }
}

/* A3s.dll 0x23414390: the word's phonemes from the phoneme cursor to the
 * next slot flagged 0xD000: their events taken, and for each phoneme the
 * voice knows (its place in the language's phoneme table, DFPH, indexes
 * SPKR's first list) its units, with their durations by rule. The number
 * of phonemes. When the slot after the next is a boundary, the cursors
 * move on but the slots read stay where they were, as in the original. */
static int32_t word_phonemes(oo_synth *s, void *unit_synth)
{
    oo_synth_part *w = s->parts[0];
    const oo_synth_slot *prev, *cur, *next;
    int32_t count = 0, grow = 1, stress, f08, f04;

    OO_COVER("synth_word_phonemes");
    w->phonemes = 0;
    if (s->slot_count == 0) return 0;
    prev = &s->slots[s->phon_prev];
    cur = &s->slots[s->phon];
    next = &s->slots[s->phon_next];
    stress = w->stress;
    f08 = w->f08;
    f04 = w->f04;
    do {
        const oo_language_data *ld = (const oo_language_data *)s->lang_data;
        int32_t place = 1, ph;
        uint16_t f;

        if (cur->w4 & 0xD000) break;
        s->events |= oo_synth_slot_events(s, (oo_synth_slot *)cur, unit_synth);
        if ((uint16_t)prev->w4 != 0x1000) {
            const uint16_t g = (uint16_t)next->w4;
            place = g == 0x1000 || g == 0x4000 ? 3 : (g == 0x8000) + 2;
        }
        f = (uint16_t)cur->w4;
        if ((f & 0x800) && s->parts[0]->tone == 0) s->parts[0]->tone = f & 0xF;
        ph = oo_char_search((uint16_t)cur->w2, ld->chars[1].entries, ld->chars[1].count);
        if (ph < s->voice->spkr_count0) {
            const int16_t *list = s->voice->spkr0;
            const int16_t *tdur = (const int16_t *)(const void *)s->voice->tdur;
            int32_t unit = list[ph], k = 1, last, sum = 0, n = 0;

            OO_COVER("synth_word_phonemes/known");
            while ((uint16_t)list[ph + k] == 0xFFFF) k++;
            last = list[ph + k] - 1;
            w = s->parts[0];
            w->unit = (oo_part_unit *)oo_buffer_reserve(w->buf34, oo_add32(oo_add32(oo_sub32(w->units, unit), last), 1));
            if (unit != -1) {
                int32_t off = oo_imul32(unit, 6);
                for (;;) {
                    oo_part_unit *u;
                    int32_t d;
                    if (unit >= s->voice->spkr_count1 || unit > last) break;
                    w = s->parts[0];
                    u = &w->unit[w->units];
                    w->units++;
                    u->place = place;
                    u->unit = (int16_t)unit;
                    u->f08 = 0;
                    d = oo_unit_duration(stress, f08, f04, &s->lengthen, cur, s->phonemes,
                                         (const int16_t *)(const void *)((const uint8_t *)s->voice->spkr1 + off), tdur);
                    sum = oo_add32(sum, d);
                    n++;
                    off = oo_add32(off, 6);
                    unit++;
                    u->duration = (int16_t)d;
                    if (off == -6) break;
                }
            }
            w = s->parts[0];
            w->duration = oo_add32(w->duration, sum);
            grow++;
            w->ph_flags[count] = cur->w4;
            w->ph_ms[count] = (int16_t)sum;
            w->ph_units[count] = (int16_t)n;
            count++;
            if (count >= 20) {
                w->ph_flags = (int16_t *)oo_buffer_reserve(w->buf10, grow);
                w->ph_ms = (int16_t *)oo_buffer_reserve(w->buf18, grow);
                w->ph_units = (int32_t *)oo_buffer_reserve(w->buf20, grow);
            }
        }
        s->phon_prev = s->phon;
        s->phon = s->phon_next;
        if ((uint16_t)s->slots[s->phon].w2 != 0xE7FF) {
            s->phonemes++;
            s->phon_next++;
            if ((uint16_t)s->slots[s->phon_next].w2 != 0xE7FF) {
                prev = cur;
                cur = next;
                next = &s->slots[s->phon_next];
            }
        }
        s->slot_count--;
    } while (s->slot_count != 0);
    s->parts[0]->phonemes = count;
    return count;
}

/* A3s.dll 0x23413010 */
void oo_synth_pause(oo_synth *s, oo_position *p, int32_t ms)
{
    void *keep;
    int32_t n = 0, k;

    OO_COVER("synth_pause");
    if (ms < 0) return;
    keep = p->mem7C;
    oo_position_from_template(p, 32, 0x8000);
    p->mem7C = keep;
    p->parts = 1;
    p->part[0] = -1;
    if (ms > 0) n = oo_div_round(ms, 10);
    for (k = n; k > 0; --k) oo_sfx_queue(s->sfx, 0);
    p->sfx_pending = oo_add32(p->sfx_pending, n);
    p->ratio_num = 0;
    p->ratio_den = 0;
    p->place = 1;
    p->place2 = 1;
    p->part[10] = 0;
    if (n == 0) return;
    {
        /* its duration in ms as whole 10 ms of output samples */
        const int32_t rate = s->rate, per10 = oo_div_round(oo_imul32(rate, 10), 1000);
        const uint16_t d = (uint16_t)(rate ? oo_div_round(oo_imul32(oo_imul32(per10, n), 1000), rate) : 0);
        OO_COVER("synth_pause/silence");
        p->ratio_num = d;
        p->ratio_den = d;
    }
}

/* A3s.dll 0x23413160 */
uint8_t oo_synth_pause_for_ending(oo_synth *s, oo_position *p, int32_t ms)
{
    OO_COVER("synth_pause_for_ending");
    if (s->pitch.ending == 3) {
        const int32_t half = oo_imul32(ms, 50) / 100;
        OO_COVER("synth_pause_for_ending/half");
        oo_synth_pause(s, p, half);
        return half != 0;
    }
    if (s->pitch.ending == 5) {
        OO_COVER("synth_pause_for_ending/short");
        oo_synth_pause(s, p, 10);
        return 1;
    }
    oo_synth_pause(s, p, ms);
    return ms != 0;
}

/* Not the original's: the pause at a phrase's end (parameter 6, its ms at the
 * normal speed, 100) at another speed, when the original's synthesis is not
 * asked for (oo_plat_exact_synthesis). The original's lasts as long at every
 * speed, so that fast speech stops at each comma as long as slow speech does.
 * Here it takes the share of its length that the speech around it takes, as
 * measured with seven voices of six languages (docs/standalone.md): faster, a
 * sound of 50 ms's share in oo_ms_at_speed; slower, 23% as it was and the rest
 * as the speed. At least `least` ms (20 for a phrase, as a comma's half needs
 * 10), and no longer than the parameter's own 2000 ms. */
static int32_t phrase_pause_at_speed(int32_t ms, int32_t speed, int32_t least)
{
    int32_t t;
    if (speed == 100 || speed <= 0 || ms <= 0) return ms;
    if (speed > 100) {
        OO_COVER("phrase_pause_at_speed/faster");
        t = ms * 8500 / ((speed - 100) * 50 + 8500);
        if (t < least) t = ms < least ? ms : least;
        return t;
    }
    OO_COVER("phrase_pause_at_speed/slower");
    t = ms * (23 * speed + 7700) / (100 * speed);
    return t > 2000 ? 2000 : t;
}

/* The pause after a word: the program's (parameter 5) or, when it asks for none
 * and the original's synthesis is not asked for, the voice's own, which is
 * OpenOrpheus's: Orpheus 1's Mike stopped for 60 ms between his words. It
 * follows the speed as a phrase's pause does, and is left out where its position
 * could keep the utterance's last slots out of the 500 there is room for. */
static int32_t word_pause(const oo_synth *s)
{
    const int32_t asked = (int16_t)s->param_values[5], own = s->voice->word_pause;
    if (asked != 0 || own <= 0 || oo_plat_exact_synthesis()) return asked;
    if (oo_add32(s->f61AAC, s->slot_count) >= 498) {
        OO_COVER("word_pause/no_room");
        return 0;
    }
    OO_COVER("word_pause/voice");
    return phrase_pause_at_speed(own, s->param_values[0], 10);
}

/* A3s.dll 0x23414F70 */
int16_t oo_synth_skip_slots(oo_synth *s, void *unit_synth)
{
    const oo_synth_slot *e = &s->slots[s->phon];
    int32_t count = 0;

    OO_COVER("synth_skip_slots");
    if (s->slot_count != 0) {
        do {
            uint8_t more = 0;
            if (!(e->w4 & 0xB000)) break;
            s->events |= oo_synth_slot_events(s, (oo_synth_slot *)e, unit_synth);
            s->phon_prev = s->phon;
            s->phon = s->phon_next;
            if ((uint16_t)s->slots[s->phon].w2 != 0xE7FF) {
                s->phonemes++;
                s->phon_next++;
                more = (uint16_t)s->slots[s->phon_next].w2 != 0xE7FF;
            }
            e = &s->slots[s->phon];
            if (more) count++;
            s->slot_count--;
        } while (s->slot_count != 0);
    }
    s->word_next = s->phon - 1;
    next_word(s);
    return (int16_t)count;
}

/* A3s.dll 0x23414740 */
void oo_synth_read_word(oo_synth *s, void *unit_synth)
{
    const oo_tone_targets *targets = NULL; /* OpenOrpheus's own records (synth/tones.h) */
    const oo_accent_rec *accent = NULL;    /* and those of synth/accents.h */

    OO_COVER("synth_read_word");
    word_place(s);
    accent = oo_accent_choose(s->voice->tton, s->slots, s->word, s->parts[0]->f04 == 4);
    if (accent) {
        if (s->parts[0]->stress == 3) s->parts[0]->stress = 0; /* accent 2's mark: a weak syllable's lengths */
        else if ((uint16_t)s->slots[s->word].w12 == '4') s->parts[0]->stress = 2; /* a '(' in accent 1's words */
    }
    if (word_phonemes(s, unit_synth)) {
        oo_synth_part *w = s->parts[0];
        const uint8_t *rec;
        if (accent) {
            rec = NULL;
        } else if (w->tone) {
            OO_COVER("synth_read_word/tone");
            rec = s->voice->tton + (ptrdiff_t)w->tone * 44;
            if (*(const int16_t *)(const void *)rec == OO_TONE_TARGETS) {
                targets = (const oo_tone_targets *)(const void *)rec;
            }
        } else {
            rec = s->voice->tstr + (ptrdiff_t)w->stress * 44;
        }
        if (rec && !targets) {
            oo_word_contour(w, (const oo_pitch_info *)(const void *)s->voice->tpit, &s->pitch,
                            (const int16_t *)(const void *)rec);
        }
    }
    oo_word_at_speed(s->parts[0], s->param_values[0]);
    if (targets) oo_tone_contour(s->parts[0], s->words ? s->parts[1] : NULL, targets);
    if (accent && s->parts[0]->phonemes) {
        const oo_synth_part *w = s->parts[0];
        const oo_pitch_info *tune = (const oo_pitch_info *)(const void *)s->voice->tpit + s->pitch.tune;
        const int ends = w->f04 == 4 && (w->f08 == 3 || w->f08 == 4);
        oo_accent_contour(s->parts[0], s->words ? s->parts[1] : NULL, accent, ends ? &tune->final : NULL);
    }
    next_word(s);
    s->words++;
}

/* A3s.dll 0x2340D820 (__cdecl): n words copied. */
static void copy_words(int32_t *dst, const int32_t *src, int16_t n)
{
    int32_t k;
    for (k = 0; k < n; ++k) dst[k] = src[k];
}

/* The channel's parameters as they are now, into a position's own array
 * (allocated the first time, 0x50 bytes). */
static void keep_params(oo_synth *s, oo_position *p)
{
    if (!p->mem7C) p->mem7C = oo_plat_new(0x50);
    copy_words((int32_t *)p->mem7C, s->param_values, 20);
}

/* the contour of a pause position: level, no points (its time0 kept) */
static void pause_contour(oo_contour *c)
{
    int32_t k;
    c->kind = -1;
    c->value0 = 0;
    c->no_clamp = 0;
    c->count = 0;
    c->level = 1;
    c->end_level = 1;
    for (k = 0; k < 5; ++k) {
        c->dur[k] = 0;
        c->value[k] = 0;
    }
}

/* A3s.dll 0x23413710: each position's pitch at its middle, through the
 * utterance's contours, from the pitch's range over its duration; a pause
 * or boundary keeps the pitch before it. Stops when no time is left. */
static void positions_pitch(oo_synth *s)
{
    oo_position *p = &s->positions[2];
    int32_t left = s->f61AA8, prev = 100, k, j;

    OO_COVER("synth_positions_pitch");
    s->contour = s->contours;
    s->params = p->mem7C ? (int32_t *)p->mem7C : s->param_values;
    oo_pitch_range(&s->pitch, left);
    for (k = 0; k < s->f61AAC; ++k, ++p) {
        int32_t half, t, pitch;
        if (left == 0) break;
        half = (p->ratio_num + 1) / 2;
        memcpy(&p->pitch, &p->w06, 16); /* the second half of the record from the first */
        if (p->flags & 0xC000) {
            OO_COVER("synth_positions_pitch/pause");
            p->w06 = (uint16_t)prev;
            p->pitch = (uint16_t)prev;
            continue;
        }
        p->ratio_den = 0;
        for (j = 0; j < p->parts; ++j) p->ratio_den = (uint16_t)(p->ratio_den + (uint16_t)p->part[10 + j]);
        t = (p->ratio_den + 1) / 2;
        if (p->mem7C) s->params = (int32_t *)p->mem7C;
        left = oo_sub32(left, half);
        if (left <= 0) left = 0;
        pitch = oo_pitch_at(&s->pitch, t, s->contour, left, s->f61AA8, s->params);
        p->w06 = (uint16_t)pitch;
        p->pitch = (uint16_t)pitch;
        prev = p->w06;
        if (p[1].place == 1) s->contour++;
    }
}

/* A3s.dll 0x23412F80: after the last position a pause, then a boundary. */
static void end_positions(oo_synth *s)
{
    oo_position *p = &s->positions[s->f61AAC + 2];

    OO_COVER("synth_end_positions");
    if (p[0].mem7C) oo_plat_free(p[0].mem7C);
    oo_position_from_template(&p[0], 32, 0x8000);
    if (p[1].mem7C) oo_plat_free(p[1].mem7C);
    oo_position_from_template(&p[1], 0xE7FF, 0);
}

/* a pause position at *pp for the silences and sounds queued, with a level
 * contour at *cc; both move on */
static void queued_pause(oo_synth *s, oo_position **pp, oo_contour **cc)
{
    oo_synth_pause(s, *pp, 0);
    (*pp)->sfx_pending = oo_add32((*pp)->sfx_pending, (int16_t)s->sfx_queued);
    pause_contour(*cc);
    ++*pp;
    ++*cc;
    s->f61AAC++;
}

/* A3s.dll 0x23415050 */
void oo_synth_build_positions(oo_synth *s, void *unit_synth)
{
    oo_position *p = &s->positions[2];
    oo_contour *c = s->contours;
    oo_synth_slot *slot = &s->slots[2];

    OO_COVER("synth_build_positions");
    oo_position_from_template(&s->positions[0], 0xE7FF, 0);
    oo_position_from_template(&s->positions[1], 32, 0x8000);
    oo_synth_part_reset(s->parts[0]);
    oo_synth_part_reset(s->parts[1]);
    s->word_prev = 1;
    s->phon_prev = 1;
    s->word = 2;
    s->phon = 2;
    s->word_next = 3;
    s->phon_next = 3;
    s->marks = 0;
    s->sfx_queued = 0;
    s->events = 0;
    oo_synth_slot_events(s, slot, unit_synth);
    s->params = s->param_values;
    keep_params(s, p);
    if (s->sfx_queued != 0) {
        OO_COVER("synth_build_positions/first_pause");
        queued_pause(s, &p, &c);
    }
    oo_pitch_tune(&s->pitch, (const oo_pitch_info *)(const void *)s->voice->tpit, s->parts[1]);

    while (s->slot_count != 0 && s->f61AAC < 500) {
        oo_synth_part *w, *t;
        int32_t ph, u;

        s->marks = 0;
        s->sfx_queued = 0;
        s->events = 0;
        oo_word_follow(s->parts[0], s->parts[1]);
        oo_synth_skip_slots(s, unit_synth);
        slot = &s->slots[s->phon];
        if (slot->w4 & 0x4000) {
            /* the end of the utterance: its marks and changes, and a pause
             * for an utterance with no positions */
            OO_COVER("synth_build_positions/end");
            p->f80 = (int16_t)s->marks;
            if (s->events) keep_params(s, p);
            if (s->f61AAC == 0) {
                void *keep = p->mem7C;
                OO_COVER("synth_build_positions/empty");
                oo_position_from_template(p, 32, 0x8000);
                p->mem7C = keep;
                s->f61AAC++;
                ++p;
            }
            break;
        }
        oo_synth_read_word(s, unit_synth);
        if (s->sfx_queued != 0) {
            OO_COVER("synth_build_positions/pause");
            queued_pause(s, &p, &c);
        }
        w = s->parts[0];
        memcpy(c, &w->contour, sizeof *c);
        ++c;
        p->f80 = (int16_t)s->marks;
        if (s->events) keep_params(s, p);

        /* a position for each of the word's phonemes */
        for (ph = 0, u = 0; ph < s->parts[0]->phonemes; ++ph, ++slot) {
            int32_t j, place;
            if (slot->w4 & 0x1000) continue;
            w = s->parts[0];
            p->f00 = (uint16_t)slot->w0;
            p->code = (uint16_t)slot->w2;
            p->flags = (uint16_t)slot->w4;
            p->parts = w->ph_units[ph];
            place = w->unit[u].place;
            for (j = 0; j < p->parts; ++j, ++u) {
                p->part[j] = s->parts[0]->unit[u].unit;
                p->part[10 + j] = (int16_t)s->parts[0]->unit[u].duration;
            }
            w = s->parts[0];
            p->ratio_num = (uint16_t)w->ph_ms[ph];
            p->stress = (uint16_t)w->stress;
            p->tone = (uint16_t)w->tone;
            p->place = (uint16_t)place;
            p->word_f08 = (uint16_t)w->f08;
            p->word_f04 = (uint16_t)w->f04;
            s->f61AA8 = oo_add32(s->f61AA8, p->ratio_num);
            ++p;
            s->f61AAC++;
        }

        /* a pause after the word (parameter 5, or the voice's own) */
        if ((uint16_t)slot->w4 == 0x8000) {
            const int32_t ms = word_pause(s);
            OO_COVER("synth_build_positions/after_pause");
            if (slot->w10 != 0) keep_params(s, p);
            if (ms != 0) {
                oo_synth_pause(s, p, ms);
                pause_contour(c);
                ++p;
                ++c;
                s->f61AAC++;
            }
        }
        t = s->parts[1];
        s->parts[1] = s->parts[0];
        s->parts[0] = t;
    }

    /* the last slot's events, the silences queued, and the pause at the end
     * (parameter 6) */
    s->events |= oo_synth_slot_events(s, slot, unit_synth);
    if (slot->w10 != 0) keep_params(s, p);
    if (s->sfx_queued != 0) {
        OO_COVER("synth_build_positions/last_pause");
        oo_synth_pause(s, p, 0);
        p->sfx_pending = oo_add32(p->sfx_pending, (int16_t)s->sfx_queued);
        pause_contour(c);
        ++p;
        s->f61AAC++;
    }
    if ((int16_t)s->param_values[6] != 0 && s->pending != 0) {
        int32_t ms = (int16_t)s->param_values[6];
        OO_COVER("synth_build_positions/end_pause");
        if (!oo_plat_exact_synthesis()) ms = phrase_pause_at_speed(ms, s->param_values[0], 20); /* OpenOrpheus's own */
        if (oo_synth_pause_for_ending(s, p, ms)) s->f61AAC++;
    }
    if (s->pitch.ending == 1 || s->pitch.ending == 4) { /* a question: OpenOrpheus's own (synth/tones.h) */
        const oo_tone_question *q = (const oo_tone_question *)(const void *)s->voice->tton;
        if (q && q->mark == OO_TONE_QUESTION) {
            oo_tone_raise(s->contours, (int32_t)(c - s->contours), q, s->pitch.ending == 1 ? 100 : q->asked);
        } else if (q && q->mark == OO_TONE_LAST && s->pitch.ending == 1) {
            oo_tone_raise_last(s->contours, (int32_t)(c - s->contours), (const oo_tone_last *)(const void *)q);
        }
    }
    positions_pitch(s);
    end_positions(s);
}
