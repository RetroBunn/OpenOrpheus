/*
 * symbols.c - the text classes' constructors, resets and destructors, and
 * the queue of text stages. See symbols.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "text/symbols.h"

#include <stddef.h>

#include "common/buffer.h"
#include "common/coverage.h"
#include "engine/params.h"
#include "engine/pending.h"
#include "engine/voicedata.h"
#include "engine/voicefile.h"
#include "platform.h"

/* A3s.dll 0x234195C0 */
void oo_symbol_destroy(oo_symbol *sym)
{
    OO_COVER("symbol_destroy");
    if (sym->buf14) oo_buffer_delete(sym->buf14);
    if (sym->buf18) oo_buffer_delete(sym->buf18);
    if (sym->list) {
        oo_list_destroy(sym->list);
        oo_plat_free(sym->list);
    }
    if (sym->params) oo_plat_free(sym->params);
}

/* A3s.dll 0x2341F460 */
void oo_text_queue_destroy(oo_text_queue *q)
{
    /* the stages by class: TEXTS, GRAMMAR, PHONEME, PROSODY */
    static const int order[13] = {0, 1, 2, 3, 4, 5, 11, 6, 7, 8, 10, 9, 12};
    int k;

    OO_COVER("text_queue_destroy");
    for (k = 0; k < 13; ++k) {
        oo_symbol **p = &q->stage[order[k]];
        if (*p) {
            oo_symbol_destroy(*p);
            oo_plat_free(*p);
            *p = NULL;
        }
    }
}

/* The blank symbol each class's array starts with after its boundary: a
 * space with the class's flags (A3s.dll 0x234518E8, 0x234518F0,
 * 0x234518F8 and 0x23451900; only the flags are read). */
static const uint16_t k_blank_texts[4] = {32, 32, 0x0200, 0};
static const uint16_t k_blank_grammar[4] = {32, 32, 0, 0};
static const uint16_t k_blank_phoneme[4] = {32, 32, 0x8000, 0};
static const uint16_t k_blank_prosody[4] = {32, 32, 0, 0};

/* A3s.dll 0x23421AB0 */
oo_sym *oo_sym_boundary(oo_sym *s)
{
    OO_COVER("sym_boundary");
    s->code = 0xE7FF;
    s->code2 = 0xE7FF;
    s->voice_key = 0;
    s->f0C = 0;
    s->f0E = 0;
    s->f10 = 0;
    s->f12 = 32;
    s->flags = 0;
    return s;
}

/* A3s.dll 0x23421AE0 */
oo_sym *oo_sym_blank(oo_sym *s, const uint16_t *tmpl)
{
    OO_COVER("sym_blank");
    s->voice_key = 0;
    s->f0C = 0;
    s->f0E = 0;
    s->f10 = 0;
    s->code = 32;
    s->code2 = 32;
    s->f12 = 32;
    s->flags = tmpl[2];
    return s;
}

/* A3s.dll 0x23421B20 */
oo_sym *oo_sym_newline(oo_sym *s, int16_t kind)
{
    OO_COVER("sym_newline");
    s->code = 10;
    s->code2 = 10;
    s->f12 = 10;
    s->voice_key = 0;
    s->f0C = 0;
    s->f0E = 0;
    s->f10 = 0;
    if (kind == 0) s->flags = 0x8200;
    else if (kind == 1) s->flags = 0x4000;
    else s->flags = 0;
    return s;
}

/* The third symbol, where a reset leaves the cursors. The original adds
 * 0x28 to the array's address without looking at it. */
static oo_sym *third(const oo_symbol *s) { return s->syms + 2; }

/* A3s.dll 0x23417F60: ISYMBOL's, which PROSODY keeps. */
void oo_isymbol_reset(oo_symbol *s)
{
    oo_sym *p = third(s);
    OO_COVER("isymbol_reset");
    s->cur = p;
    s->end = p;
    s->pending = 0;
    s->reserved = 0;
    p->f10 = 0;
}

/* A3s.dll 0x234183A0 */
void oo_texts_reset(oo_symbol *s)
{
    oo_sym *p = third(s);
    OO_COVER("texts_reset");
    s->f5C = p;
    s->cur = p;
    s->f58 = p;
    s->end = p;
    s->pending = 0;
    s->reserved = 0;
    p->f10 = 0;
}

/* A3s.dll 0x23418850 */
void oo_grammar_reset(oo_symbol *s)
{
    oo_sym *p = third(s);
    OO_COVER("grammar_reset");
    s->cur = p;
    s->f5C = p;
    s->f58 = p;
    s->end = p;
    s->pending = 0;
    s->reserved = 0;
}

/* A3s.dll 0x23418A90 */
void oo_phoneme_reset(oo_symbol *s)
{
    oo_sym *p = third(s);
    OO_COVER("phoneme_reset");
    s->f5C = p;
    s->f58 = p;
    s->cur = p;
    s->end = p;
    s->pending = 0;
    s->reserved = 0;
}

/* Virtual method 2 (at +8 in the original's method tables). */
void oo_symbol_reset(oo_symbol *s)
{
    const void *vt = s->vtable;
    if (vt == oo_global_vtable(OO_CLASS_TEXTS)) oo_texts_reset(s);
    else if (vt == oo_global_vtable(OO_CLASS_GRAMMAR)) oo_grammar_reset(s);
    else if (vt == oo_global_vtable(OO_CLASS_PHONEME)) oo_phoneme_reset(s);
    else oo_isymbol_reset(s); /* ISYMBOL and PROSODY */
}

/* A3s.dll 0x23417E90 */
void oo_symbol_refresh(oo_symbol *s)
{
    OO_COVER("symbol_refresh");
    s->syms = (oo_sym *)oo_buffer_reserve(s->buf14, 256);
    s->data18 = oo_buffer_reserve(s->buf18, 256);
    if (s->syms) oo_symbol_reset(s);
}

/* A3s.dll 0x23419480 */
oo_symbol *oo_symbol_init(oo_symbol *s, oo_channel_aux *aux, int32_t *voice, void **lang, void **lang700,
                          oo_voice_header **header)
{
    const oo_voice_list *list = oo_global_voice_list();

    OO_COVER("symbol_init");
    s->vtable = oo_global_vtable(OO_CLASS_ISYMBOL);
    s->list = NULL;
    s->params = NULL;
    s->aux = aux;
    s->buf14 = oo_buffer_new(256, 20);
    s->buf18 = oo_buffer_new(256, 8);
    s->syms = (oo_sym *)oo_buffer_reserve(s->buf14, 256);
    s->data18 = oo_buffer_reserve(s->buf18, 256);
    if (s->syms) oo_symbol_reset(s); /* ISYMBOL's: the class is not set yet */
    s->header = header;
    s->lang = lang;
    s->lang700 = lang700;
    s->kind = 0;
    s->voice = voice;
    s->rules = NULL;
    s->reserved = 0;
    s->pending = 0;
    s->letter = 45;
    s->acc_flags = 0;
    s->acc_count = 0;
    s->space = 32;
    if (list->entries && list->count) s->voice_key = oo_voice_entry_key(list->entries);
    return s;
}

/* A3s.dll 0x23417E00: the voice, when the channel's text side has no
 * language data or no header yet; only TEXTS objects ask. */
void oo_symbol_select_voice(oo_symbol *s, int32_t language, int32_t voice)
{
    const oo_voice_entry *e;
    int32_t k;

    OO_COVER("symbol_select_voice");
    if (*s->lang && *s->header) return;
    k = oo_voice_lookup(language, voice, *s->voice, oo_global_voice_list());
    if (k == -1) return;
    OO_COVER("symbol_select_voice/found");
    e = oo_global_voices() + k;
    *s->lang = e->lang_data;
    *s->lang700 = oo_language_chars(*s->lang);
    *s->header = e->header;
    s->voice_key = oo_voice_entry_key(e);
    *s->voice = k;
}

/* The end of every class's constructor: a boundary and a blank. */
static void finish(oo_symbol *s, const uint16_t *blank)
{
    oo_sym *first, *b;
    first = s->syms;
    s->end = first + 1;
    oo_sym_boundary(first);
    b = s->end;
    s->end = b + 1;
    oo_sym_blank(b, blank);
    s->pending = 0;
}

/* The derived classes' voice: never asked for by GRAMMAR, PHONEME and
 * PROSODY, which have no parameters. */
static void own_voice(oo_symbol *s)
{
    if (s->aux && s->params) {
        oo_params_copy(s->aux, s->params);
        oo_symbol_select_voice(s, s->params[12], s->params[7]);
    }
}

/* A3s.dll 0x23419720 */
oo_symbol *oo_texts_init(oo_symbol *s, oo_channel_aux *aux, int32_t *voice, void **lang, void **lang700,
                         oo_voice_header **header)
{
    void *p;

    OO_COVER("texts_init");
    oo_symbol_init(s, aux, voice, lang, lang700, header);
    s->vtable = oo_global_vtable(OO_CLASS_TEXTS);
    p = oo_plat_new((uint32_t)sizeof(oo_list));
    s->list = p ? oo_list_init((oo_list *)p, 10, 100, 8) : NULL;
    s->params = (int32_t *)oo_plat_new(20 * (uint32_t)sizeof(int32_t));
    oo_params_defaults(s->params); /* not checked for NULL */
    own_voice(s);
    if (*s->lang) *s->lang700 = oo_language_chars(*s->lang);
    s->f58 = s->cur;
    s->f5C = s->cur;
    s->kind = 0;
    s->held_count = 0;
    s->held_flags = 0;
    finish(s, k_blank_texts);
    return s;
}

/* A3s.dll 0x23419FC0 */
oo_symbol *oo_grammar_init(oo_symbol *s, int32_t *voice, void **lang, void **lang700, oo_voice_header **header)
{
    oo_sym *p;

    OO_COVER("grammar_init");
    oo_symbol_init(s, NULL, voice, lang, lang700, header);
    p = third(s);
    s->vtable = oo_global_vtable(OO_CLASS_GRAMMAR);
    s->cur = p;
    s->f5C = p;
    s->f58 = p;
    s->end = p;
    s->pending = 0;
    s->reserved = 0;
    own_voice(s);
    if (*s->lang) *s->lang700 = oo_language_chars(*s->lang);
    s->f5C = s->end;
    s->kind = 3;
    s->f58 = s->cur;
    finish(s, k_blank_grammar);
    return s;
}

/* A3s.dll 0x2341A150 */
oo_symbol *oo_phoneme_init(oo_symbol *s, int32_t *voice, void **lang, void **lang700, oo_voice_header **header)
{
    oo_sym *p;

    OO_COVER("phoneme_init");
    oo_symbol_init(s, NULL, voice, lang, lang700, header);
    p = third(s);
    s->vtable = oo_global_vtable(OO_CLASS_PHONEME);
    s->f5C = p;
    s->f58 = p;
    s->cur = p;
    s->end = p;
    s->pending = 0;
    s->reserved = 0;
    own_voice(s);
    if (*s->lang) *s->lang700 = oo_language_chars(*s->lang);
    s->kind = 1;
    finish(s, k_blank_phoneme);
    return s;
}

/* A3s.dll 0x2341A3E0. A PROSODY object has no f58 and f5C. */
oo_symbol *oo_prosody_init(oo_symbol *s, int32_t *voice, void **lang, void **lang700, oo_voice_header **header)
{
    oo_sym *p;

    OO_COVER("prosody_init");
    oo_symbol_init(s, NULL, voice, lang, lang700, header);
    p = third(s);
    s->vtable = oo_global_vtable(OO_CLASS_PROSODY);
    s->cur = p;
    s->end = p;
    s->pending = 0;
    s->reserved = 0;
    p->f10 = 0;
    own_voice(s);
    if (*s->lang) *s->lang700 = oo_language_chars(*s->lang);
    s->kind = 2;
    finish(s, k_blank_prosody);
    return s;
}

/* A3s.dll 0x2341EBD0: every stage but the first refreshed, by class,
 * then reset again, but for the two PROSODY ones. */
void oo_text_queue_reset(oo_text_queue *q)
{
    static const int order[12] = {1, 2, 3, 4, 5, 11, 6, 7, 8, 10, 9, 12};
    int k;

    OO_COVER("text_queue_reset");
    for (k = 0; k < 12; ++k) oo_symbol_refresh(q->stage[order[k]]);
    for (k = 0; k < 10; ++k) oo_symbol_reset(q->stage[order[k]]);
}

/* A3s.dll 0x2341F0E0 */
oo_text_queue *oo_text_queue_init(oo_text_queue *q, oo_channel_aux *aux, int32_t *voice, void **lang, void **lang700,
                                  oo_voice_header **header)
{
    static const int grammar[3] = {4, 5, 11}, phoneme[4] = {6, 7, 8, 10}, prosody[2] = {9, 12};
    void *p;
    int k;

    OO_COVER("text_queue_init");
    for (k = 0; k < 13; ++k) q->stage[k] = NULL;
    for (k = 0; k < 4; ++k) {
        p = oo_plat_new(OO_SYMBOL_SIZE);
        q->stage[k] = p ? oo_texts_init((oo_symbol *)p, aux, voice, lang, lang700, header) : NULL;
    }
    for (k = 0; k < 3; ++k) {
        p = oo_plat_new(OO_SYMBOL_SIZE);
        q->stage[grammar[k]] = p ? oo_grammar_init((oo_symbol *)p, voice, lang, lang700, header) : NULL;
    }
    for (k = 0; k < 4; ++k) {
        p = oo_plat_new(OO_SYMBOL_SIZE);
        q->stage[phoneme[k]] = p ? oo_phoneme_init((oo_symbol *)p, voice, lang, lang700, header) : NULL;
    }
    for (k = 0; k < 2; ++k) {
        p = oo_plat_new(OO_PROSODY_SIZE);
        q->stage[prosody[k]] = p ? oo_prosody_init((oo_symbol *)p, voice, lang, lang700, header) : NULL;
    }
    q->pending = 0;
    oo_symbol_refresh(q->stage[0]);
    oo_text_queue_reset(q);
    q->f04 = 0;
    return q;
}
