/*
 * classes.c - the text classes' virtual methods (other than the reset,
 * src/text/symbols.c) and the class tests they run on symbols. See
 * symbols.h. Decompiled from A3s.dll 3.06.
 *
 * A class test looks at the symbol under a cursor and moves the cursor
 * `step` symbols on (back when negative) past what it accepts. The
 * original passes the step as a 32-bit argument and the tests use its low
 * 16 bits; the results are 16-bit values the callers widen.
 */
#include "text/symbols.h"

#include <stddef.h>
#include <string.h>

#include "common/buffer.h"
#include "common/coverage.h"
#include "engine/pending.h"
#include "engine/voicefile.h"
#include "text/rules.h"

#define STEP(step) ((int16_t)(step))

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The object's class, from its method table (src/text/symbols.h). */
static int32_t class_of(const oo_symbol *s)
{
    int32_t k;
    for (k = OO_CLASS_TEXTS; k <= OO_CLASS_PROSODY; ++k)
        if (s->vtable == oo_global_vtable(k)) return k;
    return OO_CLASS_ISYMBOL;
}

/* ---- the classes' own tests ---- */

/* A3s.dll 0x23418590: blank or 0x0001; the letter becomes the next one's f0C. */
static int32_t texts_blank(oo_symbol *s, oo_sym **c, int32_t step)
{
    int32_t r = 0;
    if ((*c)->flags & 0x201) {
        r = 1;
        *c += STEP(step);
    }
    s->letter = (*c)->f0C;
    return r;
}

/* A3s.dll 0x234185D0, 0x23418600, 0x234187F0, 0x23418630, and PHONEME's 0x23419160
 * (0x400) and 0x23419100 (0x50): one symbol with a flag. */
static int32_t one_with(oo_sym **c, int32_t step, uint16_t flag)
{
    if (!((*c)->flags & flag)) return 0;
    *c += STEP(step);
    return 1;
}

/* A3s.dll 0x23418820: one or more symbols with flag 0x40. */
static int32_t texts_run40(oo_sym **c, int32_t step)
{
    if (!((*c)->flags & 0x40)) return 0;
    do *c += STEP(step);
    while ((*c)->flags & 0x40);
    return 1;
}

/* A3s.dll 0x23418660: a digit, the test failing on a '0' (it moves on anyway). */
static int32_t texts_digit_not0(oo_sym **c, int32_t step)
{
    const oo_sym *was = *c;
    if (!(was->flags & 0x100)) return 0;
    *c += STEP(step);
    return was->code2 != '0';
}

/* A3s.dll 0x234186C0, 0x234187B0, 0x23418A00: any number of symbols with a flag. */
static int32_t any_with(oo_sym **c, int32_t step, uint16_t flag)
{
    while ((*c)->flags & flag) *c += STEP(step);
    return 1;
}

/* A3s.dll 0x23418740: two digits and a third; -1 at a boundary. */
static int32_t texts_three_digits(oo_sym **c, int32_t step)
{
    if (!((*c)->flags & 0x100)) return 0;
    *c += STEP(step);
    if ((*c)->code2 == 0xE7FF) return -1;
    if (!((*c)->flags & 0x100)) return 0;
    *c += STEP(step);
    if ((*c)->code2 == 0xE7FF) return -1;
    return one_with(c, step, 0x100) != 0;
}

/* A3s.dll 0x234186F0 (0x100) and 0x23418540 (0x80): to the last of a run
 * of symbols with a flag. */
static int32_t to_last_with(oo_sym **c, int32_t step, uint16_t flag)
{
    const oo_sym *start = *c;
    while ((*c)->flags & flag) *c += STEP(step);
    if (*c != start) *c -= STEP(step);
    return 1;
}

/* A3s.dll 0x23418A40 (end) and 0x234189B0 (not end): a space, a boundary
 * or a clause end. */
static int32_t grammar_end(oo_sym **c, int32_t step, int want)
{
    const uint16_t ch = (*c)->code2;
    const int end = ch == 32 || ch == 0xE7FF || oo_is_clause_end(ch);
    if (end != want) return 0;
    *c += STEP(step);
    return 1;
}

/* A3s.dll 0x23419210: flags 0xC000, the letter becoming the next one's f0C. */
static int32_t phoneme_c000(oo_symbol *s, oo_sym **c, int32_t step)
{
    int32_t r = 0;
    if ((*c)->flags & 0xC000) {
        r = 1;
        do *c += STEP(step);
        while ((*c)->flags & 0xC000);
    }
    s->letter = (*c)->f0C;
    return r;
}

/* A3s.dll 0x23419130 (0x780, not 0x40), 0x23419190 (0x780 and 0x20, not 0x40). */
static int32_t phoneme_780(oo_sym **c, int32_t step, uint16_t with)
{
    const uint16_t f = (*c)->flags;
    if (!(f & 0x780) || (with && !(f & with)) || (f & 0x40)) return 0;
    *c += STEP(step);
    return 1;
}

/* A3s.dll 0x23419080 (0x800), 0x234190C0 (0x850): one or more. */
static int32_t run_with(oo_sym **c, int32_t step, uint16_t flag)
{
    if (!((*c)->flags & flag)) return 0;
    do *c += STEP(step);
    while ((*c)->flags & flag);
    return 1;
}

/* A3s.dll 0x234191D0: a run of 0x780 that stops at 0x40. */
static int32_t phoneme_run780(oo_sym **c, int32_t step)
{
    if ((*c)->flags & 0x780) {
        do {
            if ((*c)->flags & 0x40) break;
            *c += STEP(step);
        } while ((*c)->flags & 0x780);
    }
    return 1;
}

/* A3s.dll 0x23419010: a digit's class (flags 0x850, the digit in the low
 * four bits); going back, first to the start of such a run, a symbol at a
 * time whatever the step. */
static int32_t phoneme_digit(uint32_t code, oo_sym **c, int32_t step)
{
    const int32_t digit = (int32_t)(code & 0xFF);
    uint16_t f;
    if ((*c)->flags != 0 && STEP(step) < 0 && ((*c - 1)->flags & 0x850)) {
        do *c -= 1;
        while ((*c - 1)->flags & 0x850);
    }
    f = (*c)->flags;
    if (!(f & 0x850)) return 0;
    return (f & 0xF) == digit - '0';
}

/* A3s.dll 0x23419250: symbols without flags, up to a boundary. */
static int32_t prosody_none(oo_sym **c, int32_t step)
{
    int32_t r = 0;
    if ((*c)->flags == 0) {
        do {
            if ((*c)->code2 == 0xE7FF) break;
            *c += STEP(step);
            r = 1;
        } while ((*c)->flags == 0);
    }
    return r;
}

/* ---- the classes defined in the rule table ---- */

/* A3s.dll 0x2341A850: the strings of the class `code` in the rule table's
 * first index (a key each, and an offset into what follows), or NULL. The
 * count is kept in 16 bits. */
static const uint16_t *class_strings(const oo_rule_table *t, uint32_t code)
{
    int16_t k = 0;
    if (t->count0 > 0) {
        while (rd16(t->keys0 + 2 * k) != (uint16_t)code) {
            k = (int16_t)(k + 1);
            if (k >= t->count0) break;
        }
    }
    if (k >= t->count0) return NULL;
    return (const uint16_t *)(const void *)(t->after0 + rd32(t->words0 + 4 * k));
}

/* A3s.dll 0x23419300: 1 when one of a class's strings (after a first word,
 * each ending in 0, the list in an empty one) matches at the cursor,
 * which then moves past it. Backwards, a string is matched from its last
 * character. */
static int32_t class_match(oo_sym **c, int32_t step, const uint16_t *list)
{
    const uint16_t *s = list + 1, *p;
    int32_t r;
    p = STEP(step) == 1 ? s : oo_wcs_last(s);
    for (;;) {
        r = oo_sym_match(*c, p, STEP(step));
        if (r) break;
        s = oo_wcs_after(s);
        p = STEP(step) == 1 ? s : oo_wcs_last(s);
        if (*s == 0) return r;
    }
    if (r == 1) {
        size_t n = 0;
        while (s[n]) ++n;
        *c += (int32_t)n * STEP(step);
    }
    return r;
}

/* The end of every class's match: a class of the rule table. */
static int32_t by_rules(const oo_symbol *s, oo_sym **c, uint32_t code, int32_t step)
{
    const uint16_t *list = class_strings(s->rules, code);
    if (!list) return 0;
    OO_COVER("symbol_match/rules");
    return (int16_t)class_match(c, step, list);
}

/* ---- virtual method 1: does the symbol under the cursor belong to a class ---- */

/* A3s.dll 0x23419BA0 */
int32_t oo_texts_match(oo_symbol *s, oo_sym **c, uint32_t code, int32_t step)
{
    int32_t r;

    OO_COVER("texts_match");
    switch ((uint16_t)code) {
    case 0xE720: r = (int16_t)texts_blank(s, c, step); break;
    case 0xE721: r = (int16_t)one_with(c, step, 0x04); break;
    case 0xE723: r = (int16_t)texts_run40(c, step); break;
    case 0xE724: r = (int16_t)texts_digit_not0(c, step); break;
    case 0xE72A: r = (int16_t)any_with(c, step, 0x100); break;
    case 0xE72B: r = (int16_t)one_with(c, step, 0x20); break;
    case 0xE72E: r = (int16_t)one_with(c, step, 0x08); break;
    case 0xE72F: { /* the next symbol's kind, spelled out? (parameter 2's bits) */
        uint16_t f;
        uint32_t spell;
        if (!s->params) return by_rules(s, c, code, step);
        OO_COVER("texts_match/spelling");
        f = (*c)[1].flags;
        spell = (uint32_t)s->params[2];
        r = 0;
        if (f & 0x80) r = (int32_t)(spell & 1);
        if (f & 0x100) r = (int32_t)(spell >> 1 & 1);
        if (f & 1) r = (int32_t)(spell >> 3 & 1);
        if (f == 0 || (f & 0x200)) r = (int32_t)(spell >> 2 & 1);
        if (f & 0x8000) r |= (int32_t)(spell >> 4 & 1);
        break;
    }
    case 0xE73A: r = (int16_t)any_with(c, step, 0x04); break;
    case 0xE73C:
        r = (int16_t)texts_three_digits(c, step);
        if (r == -1) return by_rules(s, c, code, step);
        break;
    case 0xE73F: r = (int16_t)one_with(c, step, 0x100); break;
    case 0xE75E: r = (int16_t)to_last_with(c, step, 0x100); break;
    case 0xE77E: r = (int16_t)to_last_with(c, step, 0x80); break;
    default: r = (uint16_t)(s->letter | 0x20) == (uint16_t)((code & 0xFF & 0xDF) | 0x20); break;
    }
    if (r) return r;
    return by_rules(s, c, code, step);
}

/* A3s.dll 0x2341A0D0 */
int32_t oo_grammar_match(oo_symbol *s, oo_sym **c, uint32_t code, int32_t step)
{
    int32_t r;

    OO_COVER("grammar_match");
    switch ((uint16_t)code) {
    case 0xE720: r = (int16_t)grammar_end(c, step, 1); break;
    case 0xE723: r = (int16_t)grammar_end(c, step, 0); break;
    case 0xE73A: r = (int16_t)any_with(c, step, 0x02); break;
    default: r = 0; break;
    }
    if (r) return r;
    return by_rules(s, c, code, step);
}

/* A3s.dll 0x2341A280 */
int32_t oo_phoneme_match(oo_symbol *s, oo_sym **c, uint32_t code, int32_t step)
{
    int32_t r;

    OO_COVER("phoneme_match");
    switch ((uint16_t)code) {
    case 0xE720: r = (int16_t)phoneme_c000(s, c, step); break;
    case 0xE721: r = (int16_t)phoneme_780(c, step, 0); break;
    case 0xE723: r = (int16_t)run_with(c, step, 0x800); break;
    case 0xE724: r = (int16_t)run_with(c, step, 0x850); break;
    case 0xE72E: r = (int16_t)one_with(c, step, 0x400); break;
    case 0xE73A: r = (int16_t)phoneme_run780(c, step); break;
    case 0xE73C: r = (int16_t)phoneme_780(c, step, 0x20); break;
    case 0xE75E: r = (int16_t)one_with(c, step, 0x50); break;
    default:
        if ((code & 0xFF) >= '0' && (code & 0xFF) <= '9') {
            OO_COVER("phoneme_match/digit");
            r = (int16_t)phoneme_digit(code, c, step);
        } else {
            r = (uint16_t)(s->letter | 0x20) == (uint16_t)(code | 0x20);
        }
        break;
    }
    if (r) return r;
    return by_rules(s, c, code, step);
}

/* A3s.dll 0x2341A4E0 */
int32_t oo_prosody_match(oo_symbol *s, oo_sym **c, uint32_t code, int32_t step)
{
    int32_t r;

    OO_COVER("prosody_match");
    switch ((uint16_t)code) {
    case 0xE720: r = (int16_t)prosody_none(c, step); break;
    case 0xE723:
        r = 0;
        if ((*c)->flags == 2) {
            *c += STEP(step);
            r = 1;
        }
        break;
    default: r = s->letter == (uint16_t)(code & 0xFF); break;
    }
    if (r) return r;
    return by_rules(s, c, code, step);
}

int32_t oo_symbol_match(oo_symbol *s, oo_sym **c, uint32_t code, int32_t step)
{
    switch (class_of(s)) {
    case OO_CLASS_TEXTS: return oo_texts_match(s, c, code, step);
    case OO_CLASS_GRAMMAR: return oo_grammar_match(s, c, code, step);
    case OO_CLASS_PHONEME: return oo_phoneme_match(s, c, code, step);
    default: return oo_prosody_match(s, c, code, step);
    }
}

/* ---- virtual method 0: no flags at the read cursor ---- */

/* A3s.dll 0x2341A240, every class's. */
int32_t oo_symbol_at_flagless(oo_symbol *s)
{
    OO_COVER("symbol_at_flagless");
    return s->cur->flags == 0;
}

/* ---- virtual method 3: skimming ---- */

/* The skim levels' limits (A3s.dll 0x2345197C): two rows of nine, by
 * parameter 3. */
static const uint16_t k_skim_limits[18] = {0, 1, 8, 16, 24, 32, 40, 48, 56, 0, 2, 12, 20, 28, 36, 44, 52, 60};
static uint16_t g_skim_count; /* A3s.dll 0x2347D70C, the engine's, for every channel */

/* A3s.dll 0x2341A970: whether the word with the letter's class is read
 * when skimming (parameters 3 and 19), from its class flags' high byte
 * in DFGR. */
uint8_t oo_texts_skim(oo_symbol *s, int32_t which)
{
    const oo_char_table *t;
    int32_t k, level;
    uint16_t f, weight, limit;

    OO_COVER("texts_skim");
    if ((uint16_t)((uint32_t)s->rules->f00 >> 16) != 1 || !s->params) return 0;
    t = &((const oo_language_data *)*s->lang)->chars[3];
    k = oo_char_search(s->letter, t->entries, t->count);
    f = rd16(t->entries + 6 * (ptrdiff_t)k + 4);
    weight = (uint16_t)(f >> 8);
    if (s->params[19] == -1) return 1;
    if (s->params[19] == 1) return 0;
    level = s->params[3];
    if (weight == 0) return (uint8_t)(level != 0 && (f & 2));
    OO_COVER("texts_skim/weight");
    limit = k_skim_limits[9 * STEP(which) + level];
    if (STEP(which) == 0) return weight <= limit;
    g_skim_count = (uint16_t)(g_skim_count + weight);
    if (g_skim_count <= limit) return 1;
    g_skim_count = 0;
    return 0;
}

/* A3s.dll 0x2341AA40: the other classes'. */
uint8_t oo_isymbol_skim(oo_symbol *s, int32_t which)
{
    (void)s;
    (void)which;
    OO_COVER("isymbol_skim");
    return 0;
}

uint8_t oo_symbol_skim(oo_symbol *s, int32_t which)
{
    return class_of(s) == OO_CLASS_TEXTS ? oo_texts_skim(s, which) : oo_isymbol_skim(s, which);
}

/* ---- virtual method 4: room for n more symbols ---- */

/* When the array cannot grow: a fresh one of 256, and two resets. */
static uint8_t room_failed(oo_symbol *s)
{
    OO_COVER("symbol_room/failed");
    oo_buffer_free(s->buf14);
    s->syms = (oo_sym *)oo_buffer_reserve(s->buf14, 256);
    s->data18 = oo_buffer_reserve(s->buf18, 256);
    if (s->syms) {
        oo_symbol_reset(s);
        if (s->syms) oo_symbol_reset(s);
    }
    return 0;
}

/* A3s.dll 0x234183C0 (TEXTS and GRAMMAR) and 0x23418AB0 (PHONEME, the
 * same): the cursors kept as places in the array. */
uint8_t oo_texts_room(oo_symbol *s, int32_t n)
{
    const ptrdiff_t end = s->end - s->syms, cur = s->cur - s->syms, a = s->f58 - s->syms, b = s->f5C - s->syms;
    oo_sym *p;

    OO_COVER("texts_room");
    s->reserved += n;
    p = (oo_sym *)oo_buffer_reserve(s->buf14, s->reserved + 5);
    s->syms = p;
    if (!p) return room_failed(s);
    s->cur = p + cur;
    s->end = p + end;
    s->f58 = p + a;
    s->f5C = p + b;
    return 1;
}

uint8_t oo_phoneme_room(oo_symbol *s, int32_t n)
{
    OO_COVER("phoneme_room");
    return oo_texts_room(s, n);
}

/* A3s.dll 0x23417F80: ISYMBOL's, which PROSODY keeps (no f58 and f5C). */
uint8_t oo_isymbol_room(oo_symbol *s, int32_t n)
{
    const ptrdiff_t end = s->end - s->syms, cur = s->cur - s->syms;
    oo_sym *p;

    OO_COVER("isymbol_room");
    s->reserved += n;
    p = (oo_sym *)oo_buffer_reserve(s->buf14, s->reserved + 5);
    s->syms = p;
    if (!p) return room_failed(s);
    s->cur = p + cur;
    s->end = p + end;
    return 1;
}

uint8_t oo_symbol_room(oo_symbol *s, int32_t n)
{
    switch (class_of(s)) {
    case OO_CLASS_TEXTS:
    case OO_CLASS_GRAMMAR: return oo_texts_room(s, n);
    case OO_CLASS_PHONEME: return oo_phoneme_room(s, n);
    default: return oo_isymbol_room(s, n);
    }
}

/* ---- virtual method 6: symbols from characters ---- */

/* A3s.dll 0x23419290: the place of a character in a character table
 * (6-byte entries, sorted), by halving; the count when it is not there.
 * The place is returned in 16 bits. */
int32_t oo_char_search(uint16_t c, const uint8_t *entries, uint32_t count)
{
    int32_t lo = 0, hi, steps, mid;

    OO_COVER("char_search");
    if (count == 0) return 0;
    steps = (int32_t)(count * 2 + 2) / 2;
    hi = (int32_t)count - 1;
    while (steps != 0) {
        uint16_t v;
        mid = (int32_t)((uint32_t)hi + (uint32_t)lo) / 2;
        v = rd16(entries + 6 * (ptrdiff_t)mid);
        if (c > v) {
            lo = mid + 1;
        } else if (c == v) {
            return (uint16_t)mid;
        } else {
            hi = mid - 1;
        }
        steps /= 2;
    }
    return (int32_t)count;
}

/* A3s.dll 0x23419660 */
void oo_sym_from_char(oo_sym *s, uint16_t c, const oo_char_table *t)
{
    int32_t k;

    OO_COVER("sym_from_char");
    if (c == 10) {
        OO_COVER("sym_from_char/newline");
        s->code = 10;
        s->code2 = 10;
        s->f12 = 10;
        s->flags = t->f00 == 0 ? 0x8200 : t->f00 == 1 ? 0x4000 : 0;
        return;
    }
    k = oo_char_search(c, t->entries, t->count);
    s->code = c;
    if (k >= (int32_t)t->count) {
        const uint32_t n = t->count;
        const uint8_t *e = t->entries;
        OO_COVER("sym_from_char/unknown");
        s->code2 = 32;
        k = oo_char_search(32, e, n);
        s->flags = k == (int32_t)n ? 0 : rd16(e + 6 * (ptrdiff_t)k + 4);
    } else {
        s->code2 = rd16(t->entries + 6 * (ptrdiff_t)k + 2);
        s->flags = rd16(t->entries + 6 * (ptrdiff_t)k + 4);
    }
}

/* A3s.dll 0x2341A730, every class's: `count` characters (16 bits) as
 * symbols, through the class's own character table (chars[kind]). */
int32_t oo_isymbol_add_chars(oo_symbol *s, const uint8_t *chars, uint32_t key, int32_t f0C, int32_t f0E, int32_t f10,
                             uint32_t count)
{
    uint16_t n = (uint16_t)count;

    OO_COVER("isymbol_add_chars");
    if (n == 0) return 0;
    do {
        const oo_char_table *t = (const oo_char_table *)*s->lang700 + s->kind;
        oo_sym_from_char(s->end, *chars++, t);
        s->end->f0C = (uint16_t)f0C;
        s->end->f0E = (uint16_t)f0E;
        s->end->voice_key = key;
        s->end->f12 = 0;
        s->end->f10 = (uint16_t)f10;
        s->end += 1;
        s->pending += 1;
    } while (--n);
    return 1;
}

int32_t oo_symbol_add_chars(oo_symbol *s, const uint8_t *chars, uint32_t key, int32_t f0C, int32_t f0E, int32_t f10,
                            uint32_t count)
{
    return oo_isymbol_add_chars(s, chars, key, f0C, f0E, f10, count);
}

/* ---- virtual method 5: a space and a boundary after the symbols ---- */

/* A3s.dll 0x23417F10, every class's: the space is written but not
 * counted, and the next write goes over it. */
void oo_isymbol_terminate(oo_symbol *s, int32_t f0E, int32_t f10)
{
    const uint8_t space = 32;
    oo_sym *old;

    OO_COVER("isymbol_terminate");
    oo_symbol_add_chars(s, &space, s->voice_key, 0, f0E, f10, 1);
    if (s->pending) s->pending -= 1;
    old = s->end;
    s->end = old - 1;
    oo_sym_boundary(old);
}

void oo_symbol_terminate(oo_symbol *s, int32_t f0E, int32_t f10) { oo_isymbol_terminate(s, f0E, f10); }

/* ---- virtual method 7: take a symbol from the stage before ---- */

/* A3s.dll 0x234181A0: n symbols from another object's read cursor to this
 * one's write cursor, the second code as the first too. */
void oo_symbol_copy(oo_symbol *s, oo_symbol *from, int32_t n)
{
    OO_COVER("symbol_copy");
    for (; n; --n) {
        const oo_sym *f = from->cur;
        oo_sym *t = s->end;
        t->code = f->code2;
        t->code2 = f->code2;
        t->flags = f->flags;
        t->f0C = f->f0C;
        t->f12 = f->f12;
        t->f0E = f->f0E;
        t->voice_key = f->voice_key;
        t->f10 = f->f10;
        s->end += 1;
        from->cur += 1;
        s->pending += 1;
    }
}

/* A3s.dll 0x23419630: TEXTS's and PROSODY's. */
void oo_isymbol_take(oo_symbol *s, oo_symbol *from)
{
    OO_COVER("isymbol_take");
    if (oo_symbol_room(s, 1)) oo_symbol_copy(s, from, 1);
}

/* A3s.dll 0x23418970: from a TEXTS stage (kind 0) the symbol is skipped. */
void oo_grammar_take(oo_symbol *s, oo_symbol *from)
{
    OO_COVER("grammar_take");
    if (from->kind == 0) {
        from->cur += 1;
        return;
    }
    if (oo_symbol_room(s, 1)) oo_symbol_copy(s, from, 1);
}

/* A write of a newline (code 10, flags 0x4000) or phrase end (0, 0x8000)
 * carrying what was gathered from TEXTS. */
static void phoneme_mark(oo_symbol *s, const oo_sym *at, uint16_t code, uint16_t flags)
{
    oo_sym *t = s->end;
    t->code = code;
    t->code2 = code;
    t->flags = flags;
    t->f0C = at->f0C;
    t->f12 = at->f12;
    t->f0E = s->acc_flags;
    t->voice_key = s->voice_key;
    t->f10 = s->acc_count;
    s->end += 1;
    s->pending += 1;
}

/* A3s.dll 0x23418EA0: from TEXTS, the symbols' flags and counts are
 * gathered and written out at a newline, or at a symbol with no second
 * code. */
void oo_phoneme_take(oo_symbol *s, oo_symbol *from)
{
    const oo_sym *at;

    OO_COVER("phoneme_take");
    if (from->kind != 0) {
        if (oo_symbol_room(s, 1)) oo_symbol_copy(s, from, 1);
        return;
    }
    OO_COVER("phoneme_take/texts");
    s->acc_flags |= from->cur->f0E;
    s->acc_count = (uint16_t)(s->acc_count + from->cur->f10);
    s->voice_key = from->cur->voice_key;
    at = from->cur;
    if (at->code2 == 10) {
        OO_COVER("phoneme_take/newline");
        if (oo_symbol_room(s, 1)) phoneme_mark(s, at, 10, 0x4000);
        s->acc_count = 0;
        s->acc_flags = 0;
    }
    if (s->acc_count != 0) {
        at = from->cur;
        if (at->code2 == 0) {
            OO_COVER("phoneme_take/end");
            if (oo_symbol_room(s, 1)) {
                phoneme_mark(s, at, 0, 0x8000);
                s->acc_count = 0;
                s->acc_flags = 0;
                from->cur += 1;
                return;
            }
            s->acc_count = 0;
            s->acc_flags = 0;
        }
    }
    from->cur += 1;
}

void oo_symbol_take(oo_symbol *s, oo_symbol *from)
{
    switch (class_of(s)) {
    case OO_CLASS_GRAMMAR: oo_grammar_take(s, from); break;
    case OO_CLASS_PHONEME: oo_phoneme_take(s, from); break;
    default: oo_isymbol_take(s, from); break;
    }
}
