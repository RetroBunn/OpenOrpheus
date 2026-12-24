/*
 * rules.h - the text half's rule interpreter: what reads the language's
 * rule tables (the .tts file's ST.. chunks and the user's .exc file) and
 * matches them against the text objects' symbols. So far its helpers.
 * Decompiled from A3s.dll 3.06.
 *
 * A rule is a string of 16-bit characters with two counted parts: the
 * characters before a marker of 0xE800 + n, then n characters, then more
 * characters before a second marker and its n characters. Characters
 * from 0xE800 up are markers; 0xE7FF ends a list of rules.
 */
#ifndef OO_TEXT_RULES_H
#define OO_TEXT_RULES_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A rule split at its markers (28 bytes on x86, filled in by the
 * original's callers on their stack). */
typedef struct oo_rule_parts {
    const uint16_t *rule;   /* +0x00  where it starts */
    int32_t n1;             /* +0x04  the first marker's count */
    const uint16_t *part1;  /* +0x08  its characters */
    const uint16_t *after1; /* +0x0C  what follows them */
    int32_t n2;             /* +0x10  the second marker's count */
    const uint16_t *part2;  /* +0x14  its characters */
    const uint16_t *after2; /* +0x18  what follows them: the next rule */
} oo_rule_parts;

/* Split a rule; NULL at the end of a list (0xE7FF), else p.
 * (0x23420970, __cdecl) */
oo_rule_parts *oo_rule_split(const uint16_t *rule, oo_rule_parts *p);

/* The place of `key` among n sorted 16-bit keys, by halving, or n when
 * it is not there (n itself when n is 0 or less). (0x23421960, __cdecl) */
int32_t oo_key_search(const uint16_t *keys, uint16_t key, int32_t n);

/* 1 when a string matches the symbols from `sym` on, stepping `step`
 * symbols and characters at a time (backwards when negative): a space
 * matches a symbol without flag 0x80, anything else its second code.
 * (0x23421B70, __cdecl) */
int32_t oo_sym_match(const oo_sym *sym, const uint16_t *str, int32_t step);

/* 1 for the characters that end a clause: LF, CR, ! , . : ; ?
 * (0x23417D60, __cdecl) */
uint8_t oo_is_clause_end(uint16_t c);

/* A string's last character (the character before it when empty), and
 * what follows its terminator. (0x23421A80, 0x23421AA0, __cdecl) */
const uint16_t *oo_wcs_last(const uint16_t *s);
const uint16_t *oo_wcs_after(const uint16_t *s);

/* ---- the interpreter: a stage's rule table run over its symbols into the
 * next stage. A rule is found by the symbol at the cursor and the next
 * (the table's third index) or by the symbol alone (the second); its left
 * context is matched backwards, its target and right context forwards,
 * class codes from 0xE700 through the source's class tests. */

/* The parameter changes the source carries on its cursor's symbol (f10 of
 * them, from its list). (0x23418260) */
void oo_rules_param_changes(oo_symbol *src, const oo_symbol *dst);

/* The runs of flagged then unflagged symbols, as (start, length) pairs in
 * the object's second array, ended by (0, 0). (0x23418040) */
void oo_rules_runs(oo_symbol *s, const oo_sym *syms, uint32_t mask, uint32_t count);

/* 1 when the rule matches at the source's cursor, after `off` symbols.
 * (0x2341AA50) */
int32_t oo_rules_try(oo_symbol *src, oo_symbol *dst, oo_rule_parts *p, int32_t off, int32_t flags);

/* A matched rule's replacement written to the destination. (0x2341A570) */
void oo_rules_apply(oo_symbol *dst, oo_symbol *src, const oo_rule_parts *p, int32_t off);

/* The source's rules over `count` symbols into the destination; the
 * flags select rules by parameter 2 and block targets by f0E. (0x2341ABA0) */
int32_t oo_rules_run(oo_symbol *src, oo_symbol *dst, uint32_t count, int32_t flags);

/* The stages of the pipeline (src/text/queue.c). (0x23418310, 0x23418350,
 * 0x23419DE0, 0x23418870, 0x23418BC0, 0x2341A260) */
void oo_rules_stage(oo_symbol *src, oo_symbol *dst, int32_t flags);
void oo_rules_stage_input(oo_symbol *src, oo_symbol *dst, uint32_t count, int32_t flags);
/* OpenOrpheus's own (rules.c): a blank between a Chinese character and a
 * Latin letter. The character tables of the languages written with both mark
 * the characters with this flag, which no table of the original's has. */
#define OO_TEXT_IDEOGRAPH 0x0400
void oo_rules_part_scripts(oo_symbol *s);
void oo_rules_words(oo_symbol *src, oo_symbol *dst, int32_t flags);
void oo_rules_word_classes(oo_symbol *s, oo_symbol *words);
void oo_rules_marks(oo_symbol *src, oo_symbol *dst);
void oo_rules_stress_from(oo_symbol *s, const oo_symbol *prosody);

/* PROSODY's marks onto PHONEME's symbols. (0x23418D40, __cdecl; also
 * from TTSPTS, TTSGetUnits and TTSGetPros) */
void oo_rules_stress(oo_sym *p, const oo_sym *q, uint32_t n, int32_t m);

#ifdef __cplusplus
}
#endif

#endif /* OO_TEXT_RULES_H */
