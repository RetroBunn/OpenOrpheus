/*
 * queue.c - the queue of text stages at work: the input's scan, the
 * pipeline of rule tables through the 13 stages, and handing the result to
 * the unit queue. See symbols.h. Decompiled from A3s.dll 3.06.
 */
#include "text/symbols.h"

#include <stddef.h>

#include "common/buffer.h"
#include "common/coverage.h"
#include "engine/pending.h"
#include "engine/voicedata.h"
#include "engine/voicefile.h"
#include "platform.h"
#include "text/rules.h"

/* A3s.dll 0x23419A60: the input stage's symbols, one clause's worth: each
 * read again through the character table, the voice changed first where a
 * symbol is marked (its f0E's low five bits all set). The clause ends at a
 * phrase end (flag 0x8000) before a space, CR or boundary, or before a
 * marked symbol. The number of symbols, *done set. */
int32_t oo_text_scan_input(oo_symbol *s, uint8_t *done)
{
    oo_voice_list *const list = oo_global_voice_list();
    oo_sym *p = s->cur;
    int32_t count = 0;

    OO_COVER("text_scan_input");
    *done = 0;
    do {
        uint16_t ch;
        if (p->code2 == 0xE7FF) break;
        ch = p->code;
        if ((p->f0E & 0x1F) == 0x1F) {
            const int32_t k = oo_voice_list_find_key(list, p->voice_key);
            const int32_t v = oo_voice_select(*s->voice, k, list);
            OO_COVER("text_scan_input/voice");
            if (v != -1) {
                const oo_voice_entry *e = oo_global_voices() + v;
                if (e->lang_data) {
                    *s->lang = e->lang_data;
                    *s->header = e->header;
                    s->voice_key = oo_voice_entry_key(e);
                    *s->voice = v;
                    *s->lang700 = oo_language_chars(*s->lang);
                }
            }
        }
        oo_sym_from_char(p, ch, (const oo_char_table *)*s->lang700 + s->kind);
        *done = (uint8_t)((p->flags & 0x8000) && (p[1].code2 == 32 || p[1].code2 == 13 || p[1].code2 == 0xE7FF));
        if ((p[1].f0E & 0x1F) == 0x1F) *done = 1;
        ++count;
        ++p;
    } while (!*done);
    *done = 1;
    if (p->code2 == 0xE7FF && count) --count;
    return count;
}

/* The language data's and the voice header's rule tables, by a stage's
 * places. */
static const oo_rule_table *lang_rules(const oo_symbol *s, int k) { return &((const oo_language_data *)*s->lang)->rules[k]; }

/* A3s.dll 0x2341EEC0: the pipeline over n input symbols. TEXTS 0 -> 1
 * (the .exc file), words 1 -> 4 (STGR), 4 -> 5 (STBN), 5 -> 11 (STAC),
 * the word classes back into 1, 1 -> 2 (STAN), 2 -> 3 (the voice's STVA),
 * 3 -> 6 (STTP), 6 -> 7 (STSY), 7 -> 8 (STPP), marks 8 -> 9, 9 -> 12
 * (STPR), stress 12 onto 8, 8 -> 10 (the voice's STVP). */
void oo_text_pipeline(oo_text_queue *q, int32_t n)
{
    oo_symbol **st = q->stage;

    OO_COVER("text_pipeline");
    st[11]->rules = lang_rules(st[11], 7);
    st[10]->rules = lang_rules(st[10], 4);
    st[12]->rules = lang_rules(st[12], 5);
    st[0]->rules = lang_rules(st[0], OO_RULES_EXC);
    oo_rules_stage_input(st[0], st[1], (uint32_t)n, 0x101);
    oo_rules_part_scripts(st[1]); /* OpenOrpheus's own: Chinese only */
    st[1]->rules = lang_rules(st[1], 1);
    st[4]->rules = lang_rules(st[4], 6);
    st[5]->rules = lang_rules(st[5], 7);
    oo_rules_words(st[1], st[4], 0);
    oo_rules_stage(st[4], st[5], 0);
    oo_rules_stage(st[5], st[11], 0);
    oo_rules_word_classes(st[11], st[1]);
    st[1]->rules = lang_rules(st[1], 0);
    oo_rules_stage(st[1], st[2], 0x201);
    oo_rules_part_scripts(st[2]); /* the same, for the numbers written out (5G) */
    st[2]->rules = &(*st[2]->header)->stva;
    oo_rules_stage(st[2], st[3], 1);
    st[3]->rules = lang_rules(st[3], 2);
    oo_rules_stage(st[3], st[6], 4);
    st[6]->rules = lang_rules(st[6], 3);
    st[7]->rules = lang_rules(st[7], 4);
    oo_rules_stage(st[6], st[7], 0);
    oo_rules_stage(st[7], st[8], 0);
    oo_rules_marks(st[8], st[9]);
    st[9]->rules = lang_rules(st[9], 5);
    oo_rules_stage(st[9], st[12], 0);
    oo_rules_stress_from(st[8], st[12]);
    st[8]->rules = &(*st[8]->header)->stvp;
    oo_rules_stage(st[8], st[10], 0);
}

/* A3s.dll 0x2341F080: a finished clause's phonemes (the last stage's
 * symbols after the two at its start) to the unit queue, as many as the
 * stage asked room for; the input's arrays again when it is all used;
 * every other stage cleared. */
void oo_text_queue_output(oo_text_queue *q, oo_list *units)
{
    OO_COVER("text_queue_output");
    if (q->f04) {
        const oo_sym *p = q->stage[10]->syms + 2;
        uint32_t i;
        for (i = 0; i < (uint32_t)q->stage[10]->reserved; ++i, ++p) oo_list_push(units, p);
        if (q->pending == 0) oo_symbol_refresh(q->stage[0]);
    }
    oo_text_queue_reset(q);
}

/* A3s.dll 0x2341F5C0: one clause through the pipeline, when there is text
 * waiting or a parameter change at the input's cursor; its phonemes to
 * `units` when there are units. The text still waiting. */
int32_t oo_text_queue_pump(oo_text_queue *q, oo_list *units)
{
    int32_t n;

    OO_COVER("text_queue_pump");
    if (q->pending == 0 && q->stage[0]->cur->f10 == 0) return 0;
    n = oo_text_scan_input(q->stage[0], &q->f04);
    oo_text_pipeline(q, n);
    if (n > q->pending) q->pending = 0;
    else q->pending -= n;
    if (units) oo_text_queue_output(q, units);
    return q->pending;
}

/* ---- the queue and the text API ---- */

/* A3s.dll 0x2341ECA0 */
void oo_text_queue_clear(oo_text_queue *q)
{
    OO_COVER("text_queue_clear");
    q->pending = 0;
    oo_symbol_refresh(q->stage[0]);
    oo_text_queue_reset(q);
}

/* A3s.dll 0x2341ECC0 */
uint8_t oo_text_queue_input(oo_text_queue *q, const uint16_t *text, int32_t n, const oo_tts_param *p, uint32_t count)
{
    OO_COVER("text_queue_input");
    if (!oo_texts_add_text(q->stage[0], text, n, p, count)) return 0;
    q->pending = q->stage[0]->pending;
    return 1;
}

/* A3s.dll 0x2341ED00 */
void oo_text_queue_load_params(oo_text_queue *q)
{
    int k;

    OO_COVER("text_queue_load_params");
    for (k = 0; k < 4; ++k) oo_symbol_load_params(q->stage[k]);
}

/* A3s.dll 0x2341ED30 */
uint8_t oo_text_queue_changes(oo_text_queue *q, const oo_tts_param *p, uint32_t count)
{
    int32_t change[2];

    OO_COVER("text_queue_changes");
    for (; count; --count, ++p) {
        int k;
        change[0] = p->kind;
        change[1] = p->value;
        for (k = 0; k < 4; ++k) oo_symbol_queue_change(q->stage[k], change);
    }
    return 1;
}

/* A3s.dll 0x2341EDB0 */
uint8_t oo_text_queue_append(oo_text_queue *q, oo_symbol *in)
{
    OO_COVER("text_queue_append");
    if (!oo_symbol_room(in, 1)) return 0;
    oo_symbol_add_newline(in);
    if (!oo_plat_exact_synthesis()) in->end[-1].f0E |= OO_SYM_TEXT_END; /* OpenOrpheus's own */
    oo_symbol_terminate(in, 0, 0);
    if (!oo_symbol_room(q->stage[0], in->pending + 3)) return 0;
    oo_symbol_copy(q->stage[0], in, in->pending);
    oo_symbol_terminate(q->stage[0], 0, 0);
    q->pending = q->stage[0]->pending;
    return 1;
}

/* A3s.dll 0x2341EE30 */
void oo_text_queue_counts(const oo_text_queue *q, int32_t *phonemes, int32_t *grammar, int32_t *prosody)
{
    OO_COVER("text_queue_counts");
    *phonemes = q->stage[10]->reserved;
    *grammar = q->stage[11]->reserved;
    *prosody = q->stage[12]->reserved;
}

/* A3s.dll 0x2341EE60 */
void oo_text_queue_strings(const oo_text_queue *q, uint16_t *phonemes, uint16_t *grammar, uint16_t *prosody)
{
    OO_COVER("text_queue_strings");
    oo_syms_to_text(phonemes, q->stage[10]->syms + 2, (uint32_t)q->stage[10]->reserved);
    oo_syms_to_text(grammar, q->stage[11]->syms + 2, (uint32_t)q->stage[11]->reserved);
    oo_syms_to_text(prosody, q->stage[12]->syms + 2, (uint32_t)q->stage[12]->reserved);
}
