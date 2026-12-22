/*
 * symbols.h - the text classes (ISYMBOL and the classes built on it:
 * TEXTS, GRAMMAR, PHONEME, PROSODY) and the queue of text stages: their
 * constructors, resets and destructors so far. Decompiled from A3s.dll
 * 3.06.
 *
 * The classes are C++ classes in the original, with virtual methods. An
 * object's first word is its class's method table (oo_symbol.vtable),
 * which original code calls through while the text half is not all C. The
 * C code keeps that word as it is and dispatches on it: oo_global_vtable
 * gives each class's table (the original's, in the hybrid build), and a
 * virtual method here compares the object's word with them and calls the
 * C function of that class (oo_symbol_reset).
 */
#ifndef OO_TEXT_SYMBOLS_H
#define OO_TEXT_SYMBOLS_H

#include <stddef.h>
#include <stdint.h>

#include "engine/channel.h"
#include "engine/params.h"

#ifdef __cplusplus
extern "C" {
#endif

struct oo_char_table; /* src/engine/voicefile.h */

/* The classes, for oo_global_vtable (src/engine/pending.h). */
enum { OO_CLASS_ISYMBOL, OO_CLASS_TEXTS, OO_CLASS_GRAMMAR, OO_CLASS_PHONEME, OO_CLASS_PROSODY };

/* A text object's size: PROSODY objects stop before f58. 0x60 and 0x58 on x86. */
#define OO_SYMBOL_SIZE ((uint32_t)sizeof(oo_symbol))
#define OO_PROSODY_SIZE ((uint32_t)offsetof(oo_symbol, f58))

/* A boundary symbol: 0xE7FF, no flags. Returns s. (0x23421AB0, __cdecl) */
oo_sym *oo_sym_boundary(oo_sym *s);

/* A blank: a space with the flags of a template symbol's (its third word).
 * Returns s. (0x23421AE0, __cdecl) */
oo_sym *oo_sym_blank(oo_sym *s, const uint16_t *tmpl);

/* s made a newline: codes 10, the rest cleared, and flags by kind as a
 * character table's first word gives them (0: 0x8200, 1: 0x4000, others
 * none). Returns s. (0x23421B20, __cdecl) */
oo_sym *oo_sym_newline(oo_sym *s, int16_t kind);

/* ISYMBOL's constructor: the symbol arrays, the places where the channel
 * keeps the text side's voice entry, language data and voice header, and
 * a reset. (0x23419480) */
oo_symbol *oo_symbol_init(oo_symbol *s, oo_channel_aux *aux, int32_t *voice, void **lang, void **lang700,
                          oo_voice_header **header);

/* The four classes' constructors. TEXTS also has a list and its own copy
 * of the channel's parameters, from which it chooses the text side's
 * voice when the channel has none yet; the others take no parameters.
 * (0x23419720, 0x23419FC0, 0x2341A150, 0x2341A3E0) */
oo_symbol *oo_texts_init(oo_symbol *s, oo_channel_aux *aux, int32_t *voice, void **lang, void **lang700,
                         oo_voice_header **header);
oo_symbol *oo_grammar_init(oo_symbol *s, int32_t *voice, void **lang, void **lang700, oo_voice_header **header);
oo_symbol *oo_phoneme_init(oo_symbol *s, int32_t *voice, void **lang, void **lang700, oo_voice_header **header);
oo_symbol *oo_prosody_init(oo_symbol *s, int32_t *voice, void **lang, void **lang700, oo_voice_header **header);

/* The text side's voice: the voice `voice` of the language `language`
 * through the voice list, when the channel has no language data or no
 * header yet. (0x23417E00) */
void oo_symbol_select_voice(oo_symbol *s, int32_t language, int32_t voice);

/* Virtual method 2: the cursors back to the third symbol. ISYMBOL's (and
 * PROSODY's), TEXTS's, GRAMMAR's and PHONEME's. (0x23417F60, 0x234183A0,
 * 0x23418850, 0x23418A90) */
void oo_symbol_reset(oo_symbol *s);
void oo_isymbol_reset(oo_symbol *s);
void oo_texts_reset(oo_symbol *s);
void oo_grammar_reset(oo_symbol *s);
void oo_phoneme_reset(oo_symbol *s);

/* Room for 256 symbols in both arrays again, then a reset when there is.
 * (0x23417E90) */
void oo_symbol_refresh(oo_symbol *s);

/* The other virtual methods (src/text/classes.c). Each oo_symbol_x calls
 * the object's class's; the class functions are named after the class
 * that defines them, ISYMBOL's being every class's that does not.
 *
 * 0: 1 when the symbol at the read cursor has no flags. (0x2341A240) */
int32_t oo_symbol_at_flagless(oo_symbol *s);

/* 1: whether the symbols at *c belong to the class `code`, moving *c past
 * them `step` at a time (the step's low 16 bits). The class codes from
 * 0xE720 are the class's own tests; any other is a letter to compare, or
 * a class of the rule table being run (s->rules). (0x23419BA0, 0x2341A0D0,
 * 0x2341A280, 0x2341A4E0) */
int32_t oo_symbol_match(oo_symbol *s, oo_sym **c, uint32_t code, int32_t step);
int32_t oo_texts_match(oo_symbol *s, oo_sym **c, uint32_t code, int32_t step);
int32_t oo_grammar_match(oo_symbol *s, oo_sym **c, uint32_t code, int32_t step);
int32_t oo_phoneme_match(oo_symbol *s, oo_sym **c, uint32_t code, int32_t step);
int32_t oo_prosody_match(oo_symbol *s, oo_sym **c, uint32_t code, int32_t step);

/* 3: whether a word is read when skimming; only TEXTS skims.
 * (0x2341A970, 0x2341AA40) */
uint8_t oo_symbol_skim(oo_symbol *s, int32_t which);
uint8_t oo_texts_skim(oo_symbol *s, int32_t which);
uint8_t oo_isymbol_skim(oo_symbol *s, int32_t which);

/* 4: room for n more symbols, the cursors kept; 0 when the array could
 * not grow, which starts it again. (0x234183C0, 0x23418AB0, 0x23417F80) */
uint8_t oo_symbol_room(oo_symbol *s, int32_t n);
uint8_t oo_texts_room(oo_symbol *s, int32_t n);
uint8_t oo_phoneme_room(oo_symbol *s, int32_t n);
uint8_t oo_isymbol_room(oo_symbol *s, int32_t n);

/* 5: a space and a boundary after the symbols, neither counted.
 * (0x23417F10) */
void oo_symbol_terminate(oo_symbol *s, int32_t f0E, int32_t f10);
void oo_isymbol_terminate(oo_symbol *s, int32_t f0E, int32_t f10);

/* 6: `count` characters as symbols, through the class's character table.
 * 0 when there are none. (0x2341A730) */
int32_t oo_symbol_add_chars(oo_symbol *s, const uint8_t *chars, uint32_t key, int32_t f0C, int32_t f0E, int32_t f10,
                            uint32_t count);
int32_t oo_isymbol_add_chars(oo_symbol *s, const uint8_t *chars, uint32_t key, int32_t f0C, int32_t f0E, int32_t f10,
                             uint32_t count);

/* 7: take a symbol from the stage before. (0x23419630, 0x23418970,
 * 0x23418EA0) */
void oo_symbol_take(oo_symbol *s, oo_symbol *from);
void oo_isymbol_take(oo_symbol *s, oo_symbol *from);
void oo_grammar_take(oo_symbol *s, oo_symbol *from);
void oo_phoneme_take(oo_symbol *s, oo_symbol *from);

/* n symbols from another object's read cursor to this one's write
 * cursor. (0x234181A0) */
void oo_symbol_copy(oo_symbol *s, oo_symbol *from, int32_t n);

/* The place of a character in a character table's entries, or the count.
 * (0x23419290, __cdecl) */
int32_t oo_char_search(uint16_t c, const uint8_t *entries, uint32_t count);

/* A character as a symbol through a character table: its mapped code and
 * flags, a space's for an unknown one; a newline by the table's first
 * word. (0x23419660, __cdecl) */
void oo_sym_from_char(oo_sym *s, uint16_t c, const struct oo_char_table *t);

/* The queue's constructor: four TEXTS stages, three GRAMMAR, four
 * PHONEME and two PROSODY. (0x2341F0E0) */
oo_text_queue *oo_text_queue_init(oo_text_queue *q, oo_channel_aux *aux, int32_t *voice, void **lang, void **lang700,
                                  oo_voice_header **header);

/* Refresh every stage but the first, then reset all but the PROSODY
 * ones. (0x2341EBD0) */
void oo_text_queue_reset(oo_text_queue *q);

/* The queue at work (src/text/queue.c): the input's next clause (a count
 * of symbols; *done set), the pipeline over them, the phonemes to the unit
 * queue, and all of it once a tick. (0x23419A60, 0x2341EEC0, 0x2341F080,
 * 0x2341F5C0) */
int32_t oo_text_scan_input(oo_symbol *s, uint8_t *done);
void oo_text_pipeline(oo_text_queue *q, int32_t n);
void oo_text_queue_output(oo_text_queue *q, oo_list *units);
int32_t oo_text_queue_pump(oo_text_queue *q, oo_list *units);

/* Text into a TEXTS object (src/text/input.c): a symbol per character, the
 * changes at its place giving it their flags and count and the language
 * and voice changing the object's voice key; the changes past the text
 * held for the next symbol (held_count, held_flags); a blank and a
 * boundary after it. 0 when there is no room. (0x23419860) */
uint8_t oo_texts_add_text(oo_symbol *s, const uint16_t *text, int32_t n, const oo_tts_param *p, uint32_t count);

/* A newline with the held changes, which are let go. (0x23417ED0) */
void oo_symbol_add_newline(oo_symbol *s);

/* The channel's parameters again, and no changes queued. (0x234182E0) */
void oo_symbol_load_params(oo_symbol *s);

/* A (kind, value) change queued in the object's list, if it has one.
 * (0x23418250) */
void oo_symbol_queue_change(oo_symbol *s, const int32_t change[2]);

/* n symbols' second codes as a string, ended by 0; returns the end.
 * (0x23419450, __cdecl) */
uint16_t *oo_syms_to_text(uint16_t *out, const oo_sym *s, uint32_t n);

/* The reverse, for TTSPTS: n characters as symbols through a character
 * table, each its code, its mapped code and flags (the character itself
 * and no flags when the table does not have it), the rest cleared and the
 * last word 32. Nothing when out is NULL. (0x234193B0, __cdecl) */
void oo_syms_from_chars(const struct oo_char_table *t, oo_sym *out, const uint16_t *chars, uint32_t n);

/* The queue for the text API (src/text/queue.c): cleared (no text
 * waiting), text into its input stage, the channel's parameters into its
 * four TEXTS stages, changes queued in them, the channel's input object
 * (ended by a newline) copied in, the counts of the last three stages'
 * symbols (phonemes, grammar, prosody) and those symbols as strings.
 * (0x2341ECA0, 0x2341ECC0, 0x2341ED00, 0x2341ED30, 0x2341EDB0, 0x2341EE30,
 * 0x2341EE60) */
void oo_text_queue_clear(oo_text_queue *q);
uint8_t oo_text_queue_input(oo_text_queue *q, const uint16_t *text, int32_t n, const oo_tts_param *p, uint32_t count);
void oo_text_queue_load_params(oo_text_queue *q);
uint8_t oo_text_queue_changes(oo_text_queue *q, const oo_tts_param *p, uint32_t count);
uint8_t oo_text_queue_append(oo_text_queue *q, oo_symbol *in);
void oo_text_queue_counts(const oo_text_queue *q, int32_t *phonemes, int32_t *grammar, int32_t *prosody);
void oo_text_queue_strings(const oo_text_queue *q, uint16_t *phonemes, uint16_t *grammar, uint16_t *prosody);

/*
 * Free a text object's buffers, list and memory (not the pointers to
 * them). Its own memory is the caller's. The original's TEXTS, GRAMMAR,
 * PHONEME and PROSODY destructors (0x23419850, 0x2341A0C0, 0x2341A250,
 * 0x2341A4D0) set the object's class and then all run this, ISYMBOL's
 * (0x234195C0); every caller frees the object right after, so the class
 * changes are left out.
 */
void oo_symbol_destroy(oo_symbol *sym);

/* Delete the 13 stages: TEXTS, then GRAMMAR, PHONEME and PROSODY.
 * (0x2341F460) */
void oo_text_queue_destroy(oo_text_queue *q);

#ifdef __cplusplus
}
#endif

#endif /* OO_TEXT_SYMBOLS_H */
