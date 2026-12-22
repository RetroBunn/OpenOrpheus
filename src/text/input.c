/*
 * input.c - text into the text objects and their symbols back out as text:
 * a TEXTS object's text input with its parameter changes, the parameter
 * changes the objects hold, and the stages' symbols as wide strings for
 * TTSTTP. See symbols.h. Decompiled from A3s.dll 3.06.
 */
#include "text/symbols.h"

#include "common/buffer.h"
#include "common/coverage.h"
#include "engine/params.h"
#include "engine/voicedata.h"

/* What ends a text (A3s.dll 0x234518E8): a blank of flag 0x200. */
static const uint16_t k_text_end[10] = {32, 32, 0x200, 0, 32, 32, 0, 0, 32, 32};

/* The language and voice the changes asked for (-1 when none did) made
 * the object's voice key, the missing one from its parameters. */
static void change_voice(oo_symbol *s, int32_t language, int32_t voice)
{
    if (voice != -1) {
        if (language == -1) language = s->params[12];
    } else if (language != -1) {
        voice = s->params[7];
    } else {
        return;
    }
    oo_voice_key_find(language, voice, &s->voice_key);
}

/* A3s.dll 0x23419860 */
uint8_t oo_texts_add_text(oo_symbol *s, const uint16_t *text, int32_t n, const oo_tts_param *p, uint32_t count)
{
    int32_t i, language, voice;

    OO_COVER("texts_add_text");
    if (!oo_symbol_room(s, n)) return 0;
    for (i = 0; i < n; ++i) {
        oo_sym *e = s->end;
        e->code = *text;
        e->code2 = *text;
        e->flags = 0;
        e->f0E = s->held_flags;
        e->f10 = s->held_count;
        s->held_flags = 0;
        s->held_count = 0;
        language = -1;
        voice = -1;
        if (count) {
            OO_COVER("texts_add_text/changes");
            do {
                if ((uint32_t)i != p->text_index) break;
                if (p->kind == 12) {
                    language = p->value;
                    s->params[12] = language;
                }
                if (p->kind == 7) {
                    voice = p->value;
                    s->params[7] = voice;
                }
                s->end->f0E |= oo_param_mask(p);
                s->end->f10 += 1;
                --count;
                ++p;
            } while (count);
            change_voice(s, language, voice);
        }
        ++text;
        s->end->f0C = 0;
        s->end->voice_key = s->voice_key;
        s->end->f12 = 32;
        s->end += 1;
        s->pending += 1;
    }
    if (count) {
        OO_COVER("texts_add_text/held");
        s->held_count = (uint16_t)(s->held_count + count);
        language = -1;
        voice = -1;
        do {
            --count;
            if (p->kind == 12) {
                language = p->value;
                s->params[12] = language;
            }
            if (p->kind == 7) {
                voice = p->value;
                s->params[7] = voice;
            }
            s->held_flags |= oo_param_mask(p);
            ++p;
        } while (count);
        change_voice(s, language, voice);
    }
    oo_sym_blank(s->end, k_text_end);
    oo_sym_boundary(s->end + 1);
    return 1;
}

/* A3s.dll 0x23417ED0. The original returns what adding it returned,
 * which its caller does not read. */
void oo_symbol_add_newline(oo_symbol *s)
{
    const uint8_t newline = 10;

    OO_COVER("symbol_add_newline");
    oo_symbol_add_chars(s, &newline, s->voice_key, 0, s->held_flags, s->held_count, 1);
    s->held_count = 0;
    s->held_flags = 0;
}

/* A3s.dll 0x234182E0 */
void oo_symbol_load_params(oo_symbol *s)
{
    OO_COVER("symbol_load_params");
    if (s->params) oo_params_copy(s->aux, s->params);
    if (s->list) oo_list_reset(s->list);
}

/* A3s.dll 0x23418250 */
void oo_symbol_queue_change(oo_symbol *s, const int32_t change[2])
{
    OO_COVER("symbol_queue_change");
    if (s->list) oo_list_push(s->list, change);
}

/* A3s.dll 0x234193B0 */
void oo_syms_from_chars(const oo_char_table *t, oo_sym *out, const uint16_t *chars, uint32_t n)
{
    OO_COVER("syms_from_chars");
    if (!out || !n) return;
    do {
        const uint16_t c = *chars++;
        const int32_t k = oo_char_search(c, t->entries, t->count);
        out->code = c;
        if ((uint32_t)k == t->count) {
            OO_COVER("syms_from_chars/unknown");
            out->code2 = c;
            out->flags = 0;
        } else {
            const uint8_t *e = t->entries + 6 * (ptrdiff_t)k;
            out->code2 = (uint16_t)(e[2] | e[3] << 8);
            out->flags = (uint16_t)(e[4] | e[5] << 8);
        }
        out->f0C = 0;
        out->f0E = 0;
        out->f10 = 0;
        out->f12 = 32;
        out->voice_key = 0;
        ++out;
    } while (--n);
}

/* A3s.dll 0x23419450 */
uint16_t *oo_syms_to_text(uint16_t *out, const oo_sym *s, uint32_t n)
{
    OO_COVER("syms_to_text");
    for (; n; --n, ++s) *out++ = s->code2;
    *out = 0;
    return out;
}
