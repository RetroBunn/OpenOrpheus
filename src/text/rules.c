/*
 * rules.c - the text half's rule interpreter. See rules.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "text/rules.h"

#include <stddef.h>

#include "common/buffer.h"
#include "common/coverage.h"
#include "engine/params.h"
#include "engine/voicefile.h"
#include "text/symbols.h"

/* A3s.dll 0x23420970 */
oo_rule_parts *oo_rule_split(const uint16_t *rule, oo_rule_parts *p)
{
    const uint16_t *c = rule;

    OO_COVER("rule_split");
    if (*rule == 0xE7FF) return NULL;
    p->rule = rule;
    while (*c < 0xE800) ++c;
    p->n1 = (int32_t)*c - 0xE800;
    ++c;
    p->part1 = c;
    p->after1 = c + p->n1;
    for (c = p->after1; *c < 0xE800; ++c) {}
    p->n2 = (int32_t)*c - 0xE800;
    ++c;
    p->part2 = c;
    p->after2 = c + p->n2;
    return p;
}

/* A3s.dll 0x23421960. The halving stops after as many steps as n + 1
 * takes to halve to 0, whether or not the bounds have crossed. */
int32_t oo_key_search(const uint16_t *keys, uint16_t key, int32_t n)
{
    int32_t lo = 0, hi, steps, mid;

    OO_COVER("key_search");
    if (n <= 0) return n;
    steps = (int32_t)((uint32_t)n * 2 + 2) / 2;
    hi = n - 1;
    while (steps != 0) {
        mid = (int32_t)((uint32_t)hi + (uint32_t)lo) / 2;
        if (key > keys[mid]) {
            lo = mid + 1;
        } else if (key == keys[mid]) {
            return mid;
        } else {
            hi = mid - 1;
        }
        steps /= 2;
    }
    return n;
}

/* A3s.dll 0x23421B70 */
int32_t oo_sym_match(const oo_sym *sym, const uint16_t *str, int32_t step)
{
    int16_t match = 1;

    OO_COVER("sym_match");
    while (*str && match == 1) {
        const uint16_t c = *str;
        if (c == 32 ? !(sym->flags & 0x80) : sym->code2 == c) {
            str += step;
            sym += step;
        } else {
            match = 0;
        }
    }
    return match;
}

/* A3s.dll 0x23417D60 */
uint8_t oo_is_clause_end(uint16_t c)
{
    OO_COVER("is_clause_end");
    switch (c) {
    case 10:
    case 13:
    case 33:
    case 44:
    case 46:
    case 58:
    case 59:
    case 63: return 1;
    default: return 0;
    }
}

/* A3s.dll 0x23421A80 */
const uint16_t *oo_wcs_last(const uint16_t *s)
{
    OO_COVER("wcs_last");
    while (*s++) {}
    return s - 2;
}

/* A3s.dll 0x23421AA0 */
const uint16_t *oo_wcs_after(const uint16_t *s)
{
    OO_COVER("wcs_after");
    while (*s++) {}
    return s;
}

/* ---- the interpreter ---- */

static uint32_t rd32le(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* A3s.dll 0x23418260: the parameter changes a TEXTS source carries on the
 * symbol at its read cursor (f10 of them, queued in its list), and for
 * TEXTS and PHONEME destinations, bits of the symbol's f0E cleared. */
void oo_rules_param_changes(oo_symbol *src, const oo_symbol *dst)
{
    uint16_t n;

    OO_COVER("rules_param_changes");
    if (dst->kind == 3 || !src->list || !src->params) return;
    for (n = src->cur->f10; n; --n) oo_params_apply_list(src->list, src->aux, src->params, 0);
    if (src->kind == 0 && dst->kind == 0) src->cur->f0E &= 0xFCFE;
    if (src->kind == 0 && dst->kind == 1) src->cur->f0E &= 0xFFFB;
}

/* A3s.dll 0x23418040: the runs among `count` symbols: from a symbol with
 * a flag of `mask`, its flagged symbols and the unflagged ones after
 * them, up to the next flagged one or a boundary. In buf18's data as
 * (start, length) pairs, ended by (0, 0). */
void oo_rules_runs(oo_symbol *s, const oo_sym *syms, uint32_t mask, uint32_t count)
{
    const uint16_t m = (uint16_t)mask;
    int32_t *runs;
    uint32_t i = 0, n = 0, start;

    OO_COVER("rules_runs");
    if (count != 0) {
        while (syms[i].code2 != 0xE7FF && !(syms[i].flags & m))
            if (++i >= count) goto end;
        while (i < count) {
            if (syms[i].code2 == 0xE7FF) break;
            runs = (int32_t *)oo_buffer_reserve(s->buf18, (int32_t)(n + 1));
            s->data18 = runs;
            runs[2 * n] = (int32_t)i;
            start = i;
            if (syms[i].code2 != 0xE7FF) {
                while (syms[i].flags & m) {
                    ++i;
                    if (syms[i].code2 == 0xE7FF) break;
                }
            }
            while (syms[i].code2 != 0xE7FF && !(syms[i].flags & m)) ++i;
            /* never holds: the loops above stop at a boundary or after an unflagged symbol */
            if ((syms[i - 1].flags & m) && syms[i].code2 != 0xE7FF) continue;
            ((int32_t *)s->data18)[2 * n + 1] = (int16_t)(i - start);
            ++n;
        }
    }
end:
    runs = (int32_t *)oo_buffer_reserve(s->buf18, (int32_t)(n + 1));
    s->data18 = runs;
    runs[2 * n] = 0;
    ((int32_t *)s->data18)[2 * n + 1] = 0;
}

/* A3s.dll 0x2341A7D0: the first rule for the symbol at the cursor and the
 * next one, from the table's third index (a key for each symbol, then a
 * square of rule offsets into part[4]); NULL when there is none. */
static oo_rule_parts *first2(const oo_rule_table *t, const oo_sym *c, oo_rule_parts *p, int32_t which)
{
    int32_t k1, k2;
    uint32_t off;

    OO_COVER("rules_first2");
    if (!(which & 2) || !t->keys2) return NULL;
    k1 = oo_key_search((const uint16_t *)(const void *)t->keys2, c[0].code2, t->count2);
    if (k1 == t->count2) return NULL;
    k2 = oo_key_search((const uint16_t *)(const void *)t->keys2, c[1].code2, t->count2);
    if (k2 == t->count2) return NULL;
    off = rd32le(t->words2 + 4 * (ptrdiff_t)(k2 + k1 * t->count2));
    if (off == 0xFFFFFFFFu) return NULL;
    return oo_rule_split((const uint16_t *)(const void *)(t->part[4] + off), p);
}

/* A3s.dll 0x2341A8A0: one element of a rule forwards: a class code (from
 * 0xE700) through the class test, else a literal that must not carry a
 * flag of `mask` in f0E. */
static int32_t match_forward(oo_symbol *s, oo_sym **c, const uint16_t **r, int32_t mask)
{
    const oo_sym *sym = *c;
    uint16_t code;
    int32_t m;

    OO_COVER("rules_match_forward");
    if (sym->code2 == 0xE7FF) return 0;
    code = **r;
    if (code >= 0xE700 && code < 0xE800) {
        m = oo_symbol_match(s, c, code, 1);
        *r += 1;
        return m;
    }
    m = sym->code2 == code;
    if ((int32_t)(int16_t)mask & sym->f0E) m = 0;
    *c += 1;
    *r += 1;
    return m;
}

/* A3s.dll 0x2341A910: one element of a rule's left context, backwards. */
static int32_t match_back(oo_symbol *s, oo_sym **c, const uint16_t **r)
{
    const oo_sym *sym = *c;
    uint16_t code;
    int32_t m;

    OO_COVER("rules_match_back");
    if (sym->code2 == 0xE7FF) return 0;
    code = **r;
    if (code >= 0xE700 && code < 0xE800) {
        m = oo_symbol_match(s, c, code, -1);
        *r += 1;
        return m;
    }
    *c -= 1;
    *r += 1;
    return sym->code2 == code;
}

/* A3s.dll 0x2341AA50: 1 when a rule matches at the source's read cursor:
 * its target (after the `off` symbols that found it), its left context
 * (backwards from the symbol before), its right context; the target's
 * symbols must have no flag of `flags` in f0E. 0 while skimming skips. */
int32_t oo_rules_try(oo_symbol *src, oo_symbol *dst, oo_rule_parts *p, int32_t off, int32_t flags)
{
    int32_t r = 1, n;
    oo_sym *c;

    OO_COVER("rules_try");
    if (!dst || !p || oo_symbol_skim(src, 0)) return 0;
    n = p->n1;
    src->letter = src->cur->f0C;
    c = src->cur + (int16_t)off;
    while (n-- > 0) {
        r = (uint16_t)match_forward(src, &c, &p->part1, flags);
        if (r != 1) break;
    }
    src->letter = src->cur->f0C;
    c = src->cur - 1;
    if (r == 1) {
        while (*p->rule < 0xE800) {
            r = (uint16_t)match_back(src, &c, &p->rule);
            if (r != 1) break;
        }
    }
    c = src->cur + (p->n1 + (int16_t)off);
    src->letter = src->cur->f0C;
    if (r == 1) {
        while (*p->after1 < 0xE800) {
            r = (uint16_t)match_forward(src, &c, &p->after1, 0);
            if (r != 1) break;
        }
    }
    if (r == 1) {
        const oo_sym *t = src->cur;
        for (n = (int16_t)off; n > 0; --n, ++t)
            if (t->f0E & (uint32_t)(int32_t)(int16_t)flags) return 0;
    }
    return (int16_t)r;
}

/* Gather what a source symbol carries into the destination. */
static void gather(oo_symbol *dst, const oo_sym *s)
{
    dst->acc_flags |= s->f0E;
    dst->acc_count = (uint16_t)(dst->acc_count + s->f10);
    dst->space = s->f12;
    dst->voice_key = s->voice_key;
}

/* A3s.dll 0x2341A570: a matched rule's replacement (its n2 characters)
 * written to the destination, each taking f0C from the source symbol at
 * its share of the target and what the source symbols up to there carry;
 * then the source's cursor past the target. */
void oo_rules_apply(oo_symbol *dst, oo_symbol *src, const oo_rule_parts *p, int32_t off)
{
    const int32_t total = (int16_t)off + p->n1, n2 = p->n2;
    const uint16_t *rp;
    const oo_sym *s0;
    int32_t last = -1, k, acc, left;

    OO_COVER("rules_apply");
    if (!oo_symbol_room(dst, n2)) return;
    s0 = src->cur;
    rp = p->part2;
    if (n2 == 0 && total > 0) {
        OO_COVER("rules_apply/delete");
        for (k = 0; k < total; ++k) gather(dst, &s0[k]);
    }
    if (n2 > 0) {
        acc = 0;
        for (left = n2; left; --left) {
            const oo_char_table *t = (const oo_char_table *)*dst->lang700 + dst->kind;
            oo_sym_from_char(dst->end, *rp++, t);
            if (n2 == 1) {
                k = total - 1;
            } else {
                k = acc / (n2 - 1);
                if (k > total - 1) k = total - 1;
            }
            if (k < 0) k = 0;
            dst->end->f0C = s0[k].f0C;
            for (; last < k; ++last) gather(dst, &s0[last + 1]);
            acc += total - 1;
            dst->end->f0E = dst->acc_flags;
            dst->end->f10 = dst->acc_count;
            dst->end->f12 = dst->space;
            dst->end->voice_key = dst->voice_key;
            dst->acc_count = 0;
            dst->acc_flags = 0;
            dst->pending += 1;
            dst->end += 1;
        }
    }
    src->cur += 1;
    for (k = total; k > 1; --k) {
        oo_rules_param_changes(src, dst);
        src->cur += 1;
    }
}

/* A3s.dll 0x2341ABA0: run the source's rule table over `count` of its
 * symbols into the destination: for each, the rules found by it and the
 * next symbol, then by it alone (as parameter 2 and the flags allow);
 * a symbol no rule takes is copied. Returns the last rule's result, -1
 * when one stopped it. */
int32_t oo_rules_run(oo_symbol *src, oo_symbol *dst, uint32_t count, int32_t flags)
{
    const oo_sym *start = src->cur;
    oo_rule_parts p2, p1, *rule;
    int32_t r = 0, which;
    uint32_t used;

    OO_COVER("rules_run");
    do {
        if (count == 0 || src->cur->code2 == 0xE7FF) break;
        src->letter = src->cur->f0C;
        r = 0;
        oo_rules_param_changes(src, dst);
        which = 3;
        if (src->params && src->kind == 0) {
            const int p15 = src->params[15] == 1, p16 = src->params[16] == 1;
            const int32_t spell = src->params[2];
            OO_COVER("rules_run/spelling");
            if ((spell & 1) && (flags & 4)) which = 1;
            if (spell != 0 && (flags & 1)) which = 0;
            if (!p15 && (flags & 0x100)) which = 0;
            if (!p16 && (flags & 0x200)) which = 0;
        }
        for (rule = first2(src->rules, src->cur, &p2, which); rule; rule = oo_rule_split(rule->after2, rule)) {
            r = (uint16_t)oo_rules_try(src, dst, rule, 2, flags);
            if (r) break;
        }
        if ((int16_t)r == 1) {
            oo_rules_apply(dst, src, rule, 2);
            used = (uint32_t)rule->n1 + 2;
        } else if ((int16_t)r == 0) {
            const oo_rule_table *t = src->rules;
            rule = NULL;
            if ((which & 1) && t->keys1) {
                const int32_t k = oo_key_search((const uint16_t *)(const void *)t->keys1, src->cur->code2, t->count1);
                if (k != t->count1) {
                    const uint32_t off = rd32le(t->words1 + 4 * (ptrdiff_t)k);
                    if (off != 0xFFFFFFFFu)
                        rule = oo_rule_split((const uint16_t *)(const void *)(t->part[3] + off), &p1);
                }
            }
            for (; rule; rule = oo_rule_split(rule->after2, rule)) {
                r = (uint16_t)oo_rules_try(src, dst, rule, 1, flags);
                if (r) break;
            }
            if ((int16_t)r == 1) {
                oo_rules_apply(dst, src, rule, 1);
                used = (uint32_t)rule->n1 + 1;
            } else if ((int16_t)r == 0) {
                oo_symbol_take(dst, src);
                count -= 1;
                continue;
            } else {
                continue;
            }
        } else {
            continue;
        }
        if (used > count) used = count;
        count -= used;
    } while ((uint16_t)r != 0xFFFF);
    {
        const int32_t back = (int32_t)(start - src->cur);
        src->pending += back;
        if (src->pending == 0) oo_rules_param_changes(src, dst);
    }
    return (int16_t)r;
}

/* ---- the stages ---- */

/* A3s.dll 0x23418310: the source's rules over all its symbols into the
 * destination, which is then ended with a space and a boundary carrying
 * the source's f0E and f10 at its cursor. */
void oo_rules_stage(oo_symbol *src, oo_symbol *dst, int32_t flags)
{
    OO_COVER("rules_stage");
    oo_rules_run(src, dst, (uint32_t)src->pending, flags);
    oo_symbol_terminate(dst, src->cur->f0E, src->cur->f10);
}

/* A3s.dll 0x23418350: the first stage, over `count` symbols; the end
 * carries the cursor's f0E and f10 only when the source is all used. */
void oo_rules_stage_input(oo_symbol *src, oo_symbol *dst, uint32_t count, int32_t flags)
{
    OO_COVER("rules_stage_input");
    oo_rules_run(src, dst, count, flags);
    if (src->pending == 0) oo_symbol_terminate(dst, src->cur->f0E, src->cur->f10);
    else oo_symbol_terminate(dst, 0, 0);
}

/* Whether a Chinese character and a Latin letter (a consonant or a vowel)
 * are side by side. */
static int scripts_meet(const oo_sym *a, const oo_sym *b)
{
    const uint16_t f = a->flags, g = b->flags;
    if (((f ^ g) & OO_TEXT_IDEOGRAPH) == 0 || !(f & g & 0x80)) return 0;
    return ((f & OO_TEXT_IDEOGRAPH ? g : f) & 0x44) != 0;
}

/* OpenOrpheus's own, not in the original: Chinese is written without
 * spaces, around its Latin words too, and the rules for those look for a
 * word's ends (Windows in a row of characters was read as "windoss", and
 * without its stress). The symbols not read yet, with a blank where the
 * two scripts meet. */
void oo_rules_part_scripts(oo_symbol *s)
{
    int32_t i, more = 0;
    oo_sym *from, *to, *first;

    for (i = 1; i < s->pending; ++i) more += scripts_meet(s->cur + i - 1, s->cur + i);
    if (!more || !oo_symbol_room(s, more)) return;
    OO_COVER("rules_part_scripts");
    first = s->cur;
    from = s->end + 1; /* the boundary, after the blank that ends the symbols */
    to = from + more;
    s->end += more;
    s->pending += more;
    for (;; --from) {
        *to-- = *from;
        if (from == first) break;
        if (from <= first + (s->pending - more) - 1 && scripts_meet(from - 1, from)) {
            const oo_char_table *t = (const oo_char_table *)*s->lang700 + s->kind;
            *to = *from;
            oo_sym_from_char(to, 32, t);
            to->f0C = 0;
            to->f0E = 0;
            to->f10 = 0;
            to->f12 = 32;
            --to;
        }
    }
}

static const uint8_t k_word_default = '-'; /* A3s.dll 0x23444D88 */

/* A3s.dll 0x23419DE0: GRAMMAR's words. The source's runs of letters and
 * digits (flags 0x180) from f58 each give the destination one symbol: the
 * rules', or a '-' (carrying the word's first symbol's f0E, f10 and voice)
 * when there is none and the destination is not ahead. Then a newline
 * with the destination's held parameter changes, a space and a boundary. */
void oo_rules_words(oo_symbol *src, oo_symbol *dst, int32_t flags)
{
    oo_sym *const cur0 = src->cur, *const base = src->f58;
    const int32_t pend0 = src->pending;
    const int32_t n = (int32_t)(cur0 - base) + pend0;
    const int32_t *runs;
    int32_t w, len;
    uint8_t newline = 10;
    oo_sym *e;

    OO_COVER("rules_words");
    src->pending = n;
    src->cur = base;
    oo_rules_runs(src, base, 0x180, (uint32_t)n);
    runs = (const int32_t *)src->data18;
    for (w = 0; (len = runs[2 * w + 1]) != 0; ++w) {
        const int32_t at = (int32_t)(dst->end - dst->syms) - 2;
        uint16_t f0E, f10;
        uint32_t key;
        int32_t r;
        src->cur = base + runs[2 * w];
        f0E = src->cur->f0E;
        key = src->cur->voice_key;
        f10 = src->cur->f10;
        r = (uint16_t)oo_rules_run(src, dst, (uint32_t)len, flags);
        runs = (const int32_t *)src->data18;
        if (r == 0xFFFF) continue;
        if (r != 0) {
            dst->f5C = dst->end;
        } else if (oo_symbol_room(dst, 1)) {
            if (dst->f5C > dst->end) {
                dst->end += 1;
                dst->pending += 1;
            } else {
                OO_COVER("rules_words/default");
                oo_symbol_add_chars(dst, &k_word_default, key, 0, f0E, f10, 1);
                dst->f5C = dst->end;
            }
        }
        dst->end = dst->syms + at + 3;
    }
    oo_symbol_room(dst, 3);
    oo_symbol_add_chars(dst, &newline, dst->voice_key, 0, dst->held_flags, dst->held_count, 1);
    dst->held_count = 0;
    dst->held_flags = 0;
    e = dst->end;
    e->code = 32;
    e->code2 = 32;
    e->flags = 0;
    e->f0C = 0;
    e->f0E = 0;
    e->f12 = 32;
    e->f10 = 0;
    oo_sym_boundary(e + 1);
    src->f58 = src->cur;
    src->cur = cur0;
    src->pending = pend0;
}

/* A3s.dll 0x23418870: the word classes GRAMMAR found (this stage's
 * symbols) written into the words' f0C in `words` (from its f5C); a
 * symbol without flags in between gives its character to the f0C of a
 * symbol before it whose flags are exactly 0x200. */
void oo_rules_word_classes(oo_symbol *s, oo_symbol *words)
{
    oo_sym *const p = words->f5C, *const cur0 = s->cur;
    const int32_t *run;
    oo_sym *e = p;
    uint32_t k;

    OO_COVER("rules_word_classes");
    s->cur = s->f58;
    oo_rules_runs(words, p, 0x180, (uint32_t)((int32_t)(words->end - words->f5C) + words->pending));
    run = (const int32_t *)words->data18;
    for (k = 0; k < (uint32_t)s->pending; ++k) {
        if (s->cur->flags == 0) {
            while (s->cur->code2 != 0xE7FF) {
                if ((e - 1)->flags == 0x200) (e - 1)->f0C = s->cur->code2;
                s->cur += 1;
                if (s->cur->flags != 0) break;
            }
        }
        if (s->cur->flags != 0) {
            const uint16_t ch = s->cur->code2;
            uint32_t j;
            e = p + run[0];
            for (j = 0; j < (uint32_t)run[1]; ++j, ++e) e->f0C = ch;
            s->cur += 1;
            run += 2;
        }
    }
    e->f0C = 0xE7FF;
    words->f5C = e;
    s->f58 = s->cur;
    s->cur = cur0;
}

static const uint8_t k_mark_space = ' ', k_mark_bar = '|', k_mark_one = '1', k_mark_u = 'u', k_mark_s = 'S',
                     k_mark_three = '3', k_mark_two = '2'; /* A3s.dll 0x23444D8C to 0x23444DA4 */

/* A3s.dll 0x23418BC0: PHONEME's symbols to PROSODY's characters: a space
 * (or a '|' for one whose f0C says so), the brackets, '*', '+' and '-' as
 * 2, 3, S, 1 and u, and other symbols with flag 0x4000 as themselves. */
void oo_rules_marks(oo_symbol *src, oo_symbol *dst)
{
    oo_sym *const cur0 = src->cur;
    int32_t n = src->pending;

    OO_COVER("rules_marks");
    if (!oo_symbol_room(dst, n)) return;
    for (; n; --n) {
        const oo_sym *s = src->cur;
        const uint8_t *text;
        uint32_t c32;
        uint8_t c8;
        int32_t f0C;
        if (s->code2 == 0xE7FF) break;
        c32 = s->code2;
        f0C = s->f0C;
        switch (s->code2) {
        case ' ':
            if (s->f0C == '|') {
                text = &k_mark_bar;
                f0C = '|';
            } else {
                text = &k_mark_space;
            }
            break;
        case '(': text = &k_mark_two; break;
        case ')': text = &k_mark_three; break;
        case '*': text = &k_mark_s; break;
        case '+': text = &k_mark_one; break;
        case '-': text = &k_mark_u; break;
        default:
            text = NULL;
            if (s->flags & 0x4000) {
                c8 = (uint8_t)c32; /* the code's low byte, as the original passes it */
                text = &c8;
            }
            break;
        }
        if (text) oo_symbol_add_chars(dst, text, s->voice_key, f0C, s->f0E, s->f10, 1);
        src->cur += 1;
    }
    oo_symbol_terminate(dst, 0, 0);
    src->cur = cur0;
}

/* A3s.dll 0x23418D40: PROSODY's marks onto PHONEME's symbols (from p,
 * n of them): a symbol with flags exactly 0x1000 takes the next mark as
 * a character ('1' and 'A' as '+', '2' as '(', '3' as ')', 'u' as '-',
 * another as '*'), one with exactly 0x8000 the mark after a phrase; each
 * keeps the last mark in f12. */
void oo_rules_stress(oo_sym *p, const oo_sym *q, uint32_t n, int32_t m)
{
    uint16_t mark = 32;
    int fresh = 1;

    OO_COVER("rules_stress");
    for (; n; ++p) {
        uint16_t code = p->code2;
        --n;
        if (code == 0xE7FF) return;
        if (p->flags == 0x1000) {
            OO_COVER("rules_stress/mark");
            while (q->flags == 0) {
                if (m-- == 0) break;
                q += 1;
            }
            mark = q->code2;
            q += 1;
            switch (mark) {
            case '1':
            case 'A': code = '+'; break;
            case '2': code = '('; break;
            case '4': code = '('; break; /* OpenOrpheus's: Norwegian's (synth/accents.h); no original rule gives it */
            case '3': code = ')'; break;
            case 'u': code = '-'; break;
            default: code = '*'; break;
            }
            fresh = 0;
        } else if (p->flags == 0x8000) {
            if (!fresh) {
                if (q->flags == 0) {
                    mark = q->code2;
                    q += 1;
                    m -= 1;
                } else {
                    mark = 32;
                }
                fresh = 1;
            }
        } else {
            fresh = 0;
        }
        p->f12 = mark;
        p->code2 = code;
    }
}

/* A3s.dll 0x2341A260 */
void oo_rules_stress_from(oo_symbol *s, const oo_symbol *prosody)
{
    OO_COVER("rules_stress_from");
    oo_rules_stress(s->f58, prosody->cur, (uint32_t)s->pending, prosody->pending);
}
