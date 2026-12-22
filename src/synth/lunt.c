/*
 * lunt.c - which recorded segments speak an utterance's positions (see
 * lunt.h). Decompiled from A3s.dll 3.06.
 *
 * The rules have the text half's format (src/text/rules.c, docs/formats.md):
 * a left context, a target of n1 elements and a right context, then a
 * value. Here they run over the synthesiser's positions (204 bytes each)
 * rather than over symbols, with their own class tests: codes 0xE720 to
 * 0xE75E test a position's class flags (+0x04), and a code whose low byte
 * is a digit tests the low four bits of a vowel's flags (?).
 */
#include "synth/lunt.h"

#include <stddef.h>
#include <string.h>

#include "common/coverage.h"
#include "text/rules.h"

static uint32_t rd32le(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* ---- the class tests: each may move the position along by `step` ---- */

/* A3s.dll 0x23420A20: a digit d. Backwards, first back over the positions
 * before that are flagged 0x850 (not from one without flags); then 1 when
 * this one is flagged 0x850 with d in its low four bits. It does not move
 * on. */
static int16_t test_digit(uint16_t d, oo_position **pp, int16_t step)
{
    OO_COVER("lunt_digit");
    if ((*pp)->flags != 0 && step < 0 && ((*pp - 1)->flags & 0x850)) {
        do *pp -= 1;
        while ((*pp - 1)->flags & 0x850);
    }
    if (!((*pp)->flags & 0x850)) return 0;
    return (int16_t)(((*pp)->flags & 0xF) == (int32_t)d - 48);
}

/* A3s.dll 0x23420A80, 0x23420AB0 and 0x23420BF0: a run of positions
 * flagged `mask`, at least one. */
static int16_t test_run(oo_position **pp, int16_t step, uint16_t mask)
{
    if (!((*pp)->flags & mask)) return 0;
    do *pp += step;
    while ((*pp)->flags & mask);
    return 1;
}

/* A3s.dll 0x23420AE0: one position with a flag of 0x50 (in the low byte). */
static int16_t test_50(oo_position **pp, int16_t step)
{
    OO_COVER("lunt_class_50");
    if (!((uint8_t)(*pp)->flags & 0x50)) return 0;
    *pp += step;
    return 1;
}

/* A3s.dll 0x23420B10: one position flagged 0x780 without 0x40. */
static int16_t test_780(oo_position **pp, int16_t step)
{
    const uint16_t f = (*pp)->flags;
    OO_COVER("lunt_class_780");
    if (!(f & 0x780) || (f & 0x40)) return 0;
    *pp += step;
    return 1;
}

/* A3s.dll 0x23420B40: one position flagged 0x400. */
static int16_t test_400(oo_position **pp, int16_t step)
{
    OO_COVER("lunt_class_400");
    if (!((*pp)->flags & 0x400)) return 0;
    *pp += step;
    return 1;
}

/* A3s.dll 0x23420B70: one position flagged 0x780 and 0x20, without 0x40. */
static int16_t test_7a0(oo_position **pp, int16_t step)
{
    const uint16_t f = (*pp)->flags;
    OO_COVER("lunt_class_7a0");
    if (!(f & 0x780) || !(f & 0x20) || (f & 0x40)) return 0;
    *pp += step;
    return 1;
}

/* A3s.dll 0x23420BB0: any run of positions flagged 0x780, up to one with
 * 0x40; always 1. */
static int16_t test_780_run(oo_position **pp, int16_t step)
{
    OO_COVER("lunt_class_780_run");
    if ((*pp)->flags & 0x780) {
        while (!((uint8_t)(*pp)->flags & 0x40)) {
            *pp += step;
            if (!((*pp)->flags & 0x780)) break;
        }
    }
    return 1;
}

/* A3s.dll 0x23420CF0: a class code's test. */
static int16_t test_class(oo_position **pp, uint16_t code, int16_t step)
{
    OO_COVER("lunt_class");
    switch (code) {
    case 0xE720: OO_COVER("lunt_class_c000"); return test_run(pp, step, 0xC000);
    case 0xE721: return test_780(pp, step);
    case 0xE723: OO_COVER("lunt_class_800"); return test_run(pp, step, 0x800);
    case 0xE724: OO_COVER("lunt_class_850"); return test_run(pp, step, 0x850);
    case 0xE72E: return test_400(pp, step);
    case 0xE73A: return test_780_run(pp, step);
    case 0xE73C: return test_7a0(pp, step);
    case 0xE75E: return test_50(pp, step);
    default: break;
    }
    if ((uint16_t)((code & 0xFF) - 48) <= 9) return test_digit((uint16_t)(code & 0xFF), pp, step);
    return 0;
}

/* ---- finding a rule ---- */

/* A3s.dll 0x23420C20: the first rule for the position's phoneme, from the
 * table's index of one key (rule offsets into part[3]). */
static oo_rule_parts *first1(const oo_rule_table *t, const oo_position *p, oo_rule_parts *parts)
{
    int32_t k;
    uint32_t off;

    OO_COVER("lunt_first1");
    if (!t->keys1) return NULL;
    k = oo_key_search((const uint16_t *)(const void *)t->keys1, p->code, t->count1);
    if (k == t->count1) return NULL;
    off = rd32le(t->words1 + 4 * (ptrdiff_t)k);
    if (off == 0xFFFFFFFFu) return NULL;
    return oo_rule_split((const uint16_t *)(const void *)(t->part[3] + off), parts);
}

/* A3s.dll 0x23420C70: the first rule for the position's phoneme and the
 * next one's, from the index of two keys (a square of offsets into
 * part[4]). */
static oo_rule_parts *first2(const oo_rule_table *t, const oo_position *p, oo_rule_parts *parts)
{
    int32_t k1, k2;
    uint32_t off;

    OO_COVER("lunt_first2");
    if (!t->keys2) return NULL;
    k1 = oo_key_search((const uint16_t *)(const void *)t->keys2, p[0].code, t->count2);
    if (k1 == t->count2) return NULL;
    k2 = oo_key_search((const uint16_t *)(const void *)t->keys2, p[1].code, t->count2);
    if (k2 == t->count2) return NULL;
    off = rd32le(t->words2 + 4 * (ptrdiff_t)(k2 + k1 * t->count2));
    if (off == 0xFFFFFFFFu) return NULL;
    return oo_rule_split((const uint16_t *)(const void *)(t->part[4] + off), parts);
}

/* A3s.dll 0x23420E50: 1 when the rule matches at p: its target (n1
 * elements from `off` positions on), its left context (backwards from the
 * position before p), its right context (after the target). A position
 * that is a boundary fails it. The rule's pointers are left past what was
 * read. */
static int16_t try_rule(oo_position *p, oo_rule_parts *r, int16_t off)
{
    oo_position *c, *back, *ahead;
    int16_t m = 1;
    int32_t n;
    uint16_t e;

    OO_COVER("lunt_try");
    if (!p || !r) return 0;
    back = p - 1;
    ahead = p + (r->n1 + off);
    c = p + off;
    for (n = r->n1; n > 0; --n) { /* the target */
        if (c->code == 0xE7FF) return 0;
        e = *r->part1;
        if (e >= 0xE700 && e < 0xE800) {
            m = test_class(&c, e, 1);
        } else {
            m = (int16_t)(c->code == e);
            ++c;
        }
        r->part1 += 1;
        if (m != 1) return m;
    }
    if (m != 1) return m;
    while (*r->rule < 0xE800) { /* the left context, backwards */
        e = *r->rule;
        if (back->code == 0xE7FF) return 0;
        if (e >= 0xE700) {
            m = test_class(&back, e, -1);
        } else {
            m = (int16_t)(back->code == e);
            --back;
        }
        r->rule += 1;
        if (m != 1) return m;
    }
    if (m != 1) return m;
    while (*r->after1 < 0xE800) { /* the right context */
        if (ahead->code == 0xE7FF) return 0;
        e = *r->after1;
        if (e >= 0xE700 && e < 0xE800) {
            m = test_class(&ahead, e, 1);
        } else {
            m = (int16_t)(ahead->code == e);
            ++ahead;
        }
        r->after1 += 1;
        if (m != 1) return m;
    }
    return m;
}

/* A3s.dll 0x234209F0: what a matched rule gives: its value (0xFFFF
 * without one) and the positions it covers, n1 + n. */
static void rule_result(const oo_rule_parts *r, int16_t n, int16_t found[2])
{
    OO_COVER("lunt_result");
    found[1] = (int16_t)(n + (int16_t)r->n1);
    found[0] = r->n2 == 1 ? (int16_t)*r->part2 : (int16_t)-1;
}

/* A3s.dll 0x23421010 */
int16_t oo_lunt_find(const oo_voice_header *v, oo_position *p, int16_t found[2])
{
    const oo_rule_table *t = &v->lunt;
    oo_rule_parts parts2, parts1, *r;
    int16_t m = 0;

    OO_COVER("lunt_find");
    if (p->code == 0xE7FF) return 0;
    for (r = first2(t, p, &parts2); r; r = oo_rule_split(r->after2, r)) {
        m = try_rule(p, r, 2);
        if (m) break;
    }
    if (m == 1) {
        OO_COVER("lunt_find/two");
        found[1] = (int16_t)(r->n1 + 2);
        found[0] = r->n2 == 1 ? (int16_t)*r->part2 : (int16_t)-1;
        return m;
    }
    if (m) return m;
    for (r = first1(t, p, &parts1); r; r = oo_rule_split(r->after2, r)) {
        m = try_rule(p, r, 1);
        if (m) break;
    }
    if (m == 1) {
        rule_result(r, 1, found);
        return m;
    }
    if (m) return m;
    OO_COVER("lunt_find/none");
    found[1] = 1;
    found[0] = -1;
    return 0;
}

/* ---- the segments ---- */

/* A3s.dll 0x23413920 */
void oo_synth_choose_segments(oo_synth *s)
{
    /* what a position without a segment takes at +0x88: join 0, 100, 0,
     * six of 0x1000, 50, kind 2 */
    static const uint16_t k_default[12] = {0, 100, 0, 0x1000, 0x1000, 0x1000, 0x1000, 0x1000, 0x1000, 50, 2, 0};
    oo_position *p = &s->positions[2];

    OO_COVER("synth_choose_segments");
    while (p->code != 0xE7FF) {
        int16_t found[2];
        if (oo_lunt_find(s->voice, p, found)) {
            const uint8_t *lcnd = s->voice->lcnd;
            const int32_t e = (int32_t)rd32le(lcnd + 4 * (ptrdiff_t)(uint16_t)found[0]);
            if (rd32le(lcnd + 4 * (ptrdiff_t)e) != 0) {
                const uint8_t *rec = s->voice->uhdr + 8 * (ptrdiff_t)(int32_t)rd32le(lcnd + 4 * (ptrdiff_t)e + 4);
                const int32_t first = (int32_t)rd32le(rec + 4);
                int32_t k;
                OO_COVER("synth_choose_segments/segments");
                for (k = 0; k < (int16_t)(rec[0] | rec[1] << 8); ++k) {
                    const oo_segment *seg = (const oo_segment *)(const void *)((const uint8_t *)s->voice->segments +
                                                                               56 * (ptrdiff_t)(first + k));
                    memcpy((uint8_t *)&p[k] + offsetof(oo_position, join), seg->params, sizeof seg->params);
                }
                p += (uint16_t)found[1];
                continue;
            }
        }
        memcpy((uint8_t *)p + offsetof(oo_position, join), k_default, sizeof k_default);
        ++p;
    }
}
