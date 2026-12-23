/*
 * api.c - the text API: TTSTTP, TTSAppendInContext, TTSSpeakAppend and
 * TTSSpeak (docs/api.md). See api.h. Decompiled from A3s.dll 3.06.
 */
#include "engine/api.h"

#include <string.h>

#include "common/buffer.h"
#include "common/coverage.h"
#include "engine/device.h"
#include "engine/doubled.h"
#include "engine/install.h"
#include "engine/lifecycle.h"
#include "engine/params.h"
#include "engine/block.h"
#include "engine/pump.h"
#include "engine/engine.h"
#include "engine/pending.h"
#include "engine/sfx.h"
#include "engine/voicedata.h"
#include "platform.h"
#include "synth/compact.h"
#include "synth/cursor.h"
#include "synth/lunt.h"
#include "synth/select.h"
#include "synth/utterance.h"
#include "synth/prosody.h"
#include "synth/synth.h"
#include "text/rules.h"
#include "text/symbols.h"

/* The channel with that number, or NULL. */
static oo_channel *channel_of(uint32_t number) { return number > 32 ? NULL : oo_global_channels()[number]; }

/* ---- TTSTTP ---- */

typedef struct ttp_state {
    oo_channel *ch;
    oo_text_queue *q;
    uint16_t **phonemes, **grammar, **prosody;
    int32_t at_phonemes, at_grammar, at_prosody; /* characters written */
} ttp_state;

/* The queue pumped until no text waits, each clause's strings added to the
 * three; 5 when a string's buffer cannot grow. The part the original
 * guards. */
static int32_t ttp_collect(void *arg)
{
    ttp_state *t = (ttp_state *)arg;
    oo_text_queue *q = t->q;

    do {
        int32_t n_phonemes, n_grammar, n_prosody;
        oo_text_queue_pump(q, NULL);
        oo_text_queue_counts(q, &n_phonemes, &n_grammar, &n_prosody);
        if (n_phonemes) {
            *t->phonemes = (uint16_t *)oo_buffer_reserve(t->ch->bufs[0], t->at_phonemes + n_phonemes);
            *t->grammar = (uint16_t *)oo_buffer_reserve(t->ch->bufs[1], t->at_grammar + n_grammar);
            *t->prosody = (uint16_t *)oo_buffer_reserve(t->ch->bufs[2], t->at_prosody + n_prosody);
            if (!*t->phonemes || !*t->grammar || !*t->prosody) {
                OO_COVER("tts_ttp/no_memory");
                return 5;
            }
            oo_text_queue_strings(q, *t->phonemes + t->at_phonemes, *t->grammar + t->at_grammar,
                                  *t->prosody + t->at_prosody);
            t->at_phonemes += n_phonemes;
            t->at_grammar += n_grammar;
            t->at_prosody += n_prosody;
        }
        oo_text_queue_reset(q);
    } while (q->pending != 0);
    oo_text_queue_clear(q);
    return 0;
}

/* A3s.dll 0x23403930 */
int32_t oo_tts_ttp(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text,
                   uint16_t **grammar, uint16_t **phonemes, uint16_t **prosody)
{
    oo_channel *ch = channel_of(number);
    ttp_state t;
    int32_t r;

    OO_COVER("tts_ttp");
    if (!ch) return 4;
    if (n_params && !params) return 5;
    if (n && !text) return 5;
    if (!oo_channel_lock(ch, 50)) return 15;
    t.ch = ch;
    t.q = ch->text2;
    t.phonemes = phonemes;
    t.grammar = grammar;
    t.prosody = prosody;
    t.at_phonemes = t.at_grammar = t.at_prosody = 0;
    *phonemes = (uint16_t *)oo_buffer_reserve(ch->bufs[0], 1);
    *grammar = (uint16_t *)oo_buffer_reserve(ch->bufs[1], 1);
    *prosody = (uint16_t *)oo_buffer_reserve(ch->bufs[2], 1);
    oo_text_queue_load_params(t.q);
    if (params) {
        oo_params_apply_array(ch->aux, params, n_params);
        oo_text_queue_changes(t.q, params, n_params);
    }
    oo_text_queue_clear(t.q);
    if (!oo_text_queue_input(t.q, text, (int32_t)n, params, n_params)) {
        OO_COVER("tts_ttp/no_room");
        oo_channel_unlock(ch);
        return 6;
    }
    r = oo_plat_guarded(ttp_collect, &t, -1);
    if (r != 0) {
        /* the same whether the buffers failed or something raised an
         * exception: what was given back is let go */
        OO_COVER("tts_ttp/failed");
        if (*phonemes) oo_buffer_free(ch->bufs[0]);
        if (*grammar) oo_buffer_free(ch->bufs[1]);
        if (*prosody) oo_buffer_free(ch->bufs[2]);
        *phonemes = NULL;
        *grammar = NULL;
        *prosody = NULL;
        oo_channel_unlock(ch);
        return 5;
    }
    (*phonemes)[t.at_phonemes] = 0;
    (*grammar)[t.at_grammar] = 0;
    (*prosody)[t.at_prosody] = 0;
    oo_channel_unlock(ch);
    return 0;
}

/* ---- TTSAppendInContext ---- */

typedef struct append_state {
    oo_channel *ch;
    uint32_t n_params, n, context, end;
    const oo_tts_param *params;
    const uint16_t *text;
} append_state;

/* A change of parameter 19, Override Skim Level. */
static void skim_change(oo_tts_param *p, uint32_t at, int32_t value)
{
    p->kind = 19;
    p->value = value;
    p->text_index = at;
    p->phon_index = 0;
}

/* The changes copied, with the context's around the text (no skimming
 * there), into the main queue's TEXTS stages and the synthesiser, the text
 * into the channel's input; the first index mark within the text noted for
 * TTSReadStatus. 6 when there is no memory or no room. The part the
 * original guards. */
static int32_t append_body(void *arg)
{
    const append_state *a = (const append_state *)arg;
    oo_channel *ch = a->ch;
    const uint32_t entries = a->n_params + 4;
    oo_tts_param *p = (oo_tts_param *)oo_plat_new(entries > 0x0FFFFFFFu ? 0xFFFFFFFFu : entries * 16);
    uint32_t count = a->n_params, i;

    if (!p) {
        OO_COVER("tts_append/no_memory");
        return 6;
    }
    if (a->n_params) memcpy(p, a->params, 16 * (size_t)a->n_params);
    if (a->context) {
        OO_COVER("tts_append/context");
        skim_change(&p[count], 0, -1);
        skim_change(&p[count + 1], a->context, 0);
        count += 2;
    }
    if (a->end != a->n) {
        OO_COVER("tts_append/after");
        skim_change(&p[count], a->end, -1);
        skim_change(&p[count + 1], a->n, 0);
        count += 2;
    }
    oo_text_queue_changes(ch->text, p, count);
    oo_synth_queue_changes(ch->synth, p, count);
    ch->t_start = oo_plat_ticks();
    ch->t_first_audio = 0;
    ch->t_3828 = 0;
    if (!oo_texts_add_text(ch->input, a->text, (int32_t)a->n, p, count)) {
        OO_COVER("tts_append/no_room"); /* the copy is not freed */
        return 6;
    }
    oo_params_apply_array(ch->aux, p, count);
    oo_plat_free(p);
    for (i = 0; i < a->n_params; ++i) {
        const oo_tts_param *q = &a->params[i];
        if (q->kind == 14 && q->text_index < a->n && !ch->queued_flag && !ch->talking) {
            OO_COVER("tts_append/mark");
            ch->queued_flag = 1;
            ch->queued_mark = q->value;
        }
    }
    return 0;
}

/* A3s.dll 0x23404120 */
int32_t oo_tts_append_in_context(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n,
                                 const uint16_t *text, uint32_t context, uint32_t end)
{
    oo_channel *ch = channel_of(number);
    append_state a;
    int32_t r;

    OO_COVER("tts_append_in_context");
    if (!ch) return 4;
    if (n_params && !params) return 5;
    if (n && !text) return 5;
    if (!oo_channel_lock(ch, 50)) return 15;
    a.ch = ch;
    a.n_params = n_params;
    a.params = params;
    a.n = n;
    a.text = text;
    a.context = context;
    a.end = end;
    r = oo_plat_guarded(append_body, &a, 5);
    oo_channel_unlock(ch);
    return r;
}

/* ---- TTSSpeakAppend and TTSSpeak ---- */

/* TTSTTP's queue cleared, the input (ended by a newline) appended to the
 * main queue and refreshed. The part the original guards. */
static int32_t speak_append_body(void *arg)
{
    oo_channel *ch = (oo_channel *)arg;
    oo_text_queue_clear(ch->text2);
    oo_text_queue_append(ch->text, ch->input);
    oo_symbol_refresh(ch->input);
    return 0;
}

/* A3s.dll 0x23404420 */
int32_t oo_tts_speak_append(uint32_t number)
{
    oo_channel *ch = channel_of(number);
    int32_t r;

    OO_COVER("tts_speak_append");
    if (!ch) return 4;
    if (!oo_channel_lock(ch, 50)) return 15;
    r = oo_plat_guarded(speak_append_body, ch, 5);
    oo_channel_unlock(ch);
    oo_plat_engine_post(0x8028, 0);
    oo_plat_engine_signal();
    return r;
}

/* A3s.dll 0x23404550 */
int32_t oo_tts_speak(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text)
{
    int32_t r;

    OO_COVER("tts_speak");
    if (!channel_of(number)) return 4;
    oo_tts_mute(number);
    r = oo_tts_append_in_context(number, n_params, params, n, text, 0, n);
    if (r) return r;
    return oo_tts_speak_append(number);
}

/* ---- the other exports ---- */

/* A3s.dll 0x23405AA0 */
int32_t oo_tts_append(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text)
{
    OO_COVER("tts_append");
    return oo_tts_append_in_context(number, n_params, params, n, text, 0, n);
}

/* A3s.dll 0x23403800 */
int32_t oo_tts_mute(uint32_t number)
{
    oo_channel *ch = channel_of(number);
    int32_t waits = 0;

    OO_COVER("tts_mute");
    if (!ch) return 4;
    oo_plat_exchange(&ch->mute, 1);
    oo_plat_engine_post(0x801E, number);
    oo_plat_engine_signal();
    do { /* the engine thread clears it when it has stopped */
        ++waits;
        if (!oo_global_channels()[number]->mute) break;
        oo_plat_sleep(5);
    } while (waits < 100);
    return 0;
}

/* The shape most exports share: the channel's lock taken (else 15), the
 * work guarded (5 when it raises an exception), the lock released. */
typedef struct locked_call {
    oo_channel *ch;
    int32_t (*fn)(oo_channel *, void *);
    void *arg;
} locked_call;

static int32_t locked_body(void *arg)
{
    const locked_call *c = (const locked_call *)arg;
    return c->fn(c->ch, c->arg);
}

static int32_t locked(oo_channel *ch, int32_t (*fn)(oo_channel *, void *), void *arg)
{
    locked_call c;
    int32_t r;

    if (!oo_channel_lock(ch, 50)) return 15;
    c.ch = ch;
    c.fn = fn;
    c.arg = arg;
    r = oo_plat_guarded(locked_body, &c, 5);
    oo_channel_unlock(ch);
    return r;
}

static int32_t get_params(oo_channel *ch, void *arg)
{
    oo_params_copy(ch->aux, (int32_t *)arg);
    return 0;
}

/* A3s.dll 0x234033F0 */
int32_t oo_tts_get_params(uint32_t number, int32_t *params)
{
    oo_channel *ch = channel_of(number);

    OO_COVER("tts_get_params");
    if (!ch) return 4;
    return locked(ch, get_params, params);
}

static int32_t get_voice_data(oo_channel *ch, void *arg)
{
    *(const void **)arg = ch->synth->voice;
    return 0;
}

/* A3s.dll 0x23404620 */
int32_t oo_tts_get_voice_data_ptr(uint32_t number, const void **data)
{
    oo_channel *ch = channel_of(number);

    OO_COVER("tts_get_voice_data_ptr");
    if (!ch) return 4;
    return locked(ch, get_voice_data, (void *)data);
}

typedef struct method_args {
    int32_t method;
    oo_audio_fn callback;
} method_args;

static int32_t set_method(oo_channel *ch, void *arg)
{
    const method_args *m = (const method_args *)arg;
    return oo_channel_set_method(ch, m->method, m->callback);
}

/* A3s.dll 0x23404A20 */
int32_t oo_tts_set_audio_method(uint32_t number, int32_t method, oo_audio_fn callback)
{
    oo_channel *ch = channel_of(number);
    method_args m;

    OO_COVER("tts_set_audio_method");
    if (!ch) return 4;
    m.method = method;
    m.callback = callback;
    return locked(ch, set_method, &m);
}

static int32_t get_method(oo_channel *ch, void *arg)
{
    oo_channel_get_method(ch, (int32_t *)arg);
    return 0;
}

/* A3s.dll 0x23404920 */
int32_t oo_tts_get_audio_method(uint32_t number, int32_t *method)
{
    oo_channel *ch = channel_of(number);

    OO_COVER("tts_get_audio_method");
    if (!ch) return 4;
    return locked(ch, get_method, method);
}

static int32_t get_format(oo_channel *ch, void *arg)
{
    oo_channel_get_format(ch, (oo_wave_format *)arg);
    return 0;
}

/* A3s.dll 0x23404720 */
int32_t oo_tts_get_wave_format(uint32_t number, oo_wave_format *format)
{
    oo_channel *ch = channel_of(number);

    OO_COVER("tts_get_wave_format");
    if (!ch) return 4;
    return locked(ch, get_format, format);
}

static int32_t check_format(oo_channel *ch, void *arg) { return oo_channel_check_format(ch, (const oo_wave_format *)arg); }

/* A3s.dll 0x23404820 */
int32_t oo_tts_set_wave_format(uint32_t number, const oo_wave_format *format)
{
    oo_channel *ch = channel_of(number);

    OO_COVER("tts_set_wave_format");
    if (!ch) return 4;
    return locked(ch, check_format, (void *)format);
}

static int32_t set_status(oo_channel *ch, void *arg) { return oo_channel_set_status(ch, (const int32_t *)arg); }

/* A3s.dll 0x23404B20 */
int32_t oo_tts_set_status(uint32_t number, const int32_t status[2])
{
    oo_channel *ch = channel_of(number);

    OO_COVER("tts_set_status");
    if (!ch) return 4;
    return locked(ch, set_status, (void *)status);
}

typedef struct desc_args {
    int32_t *count;
    const oo_param_desc **descs;
} desc_args;

static int32_t desc_params(oo_channel *ch, void *arg)
{
    const desc_args *d = (const desc_args *)arg;
    *d->count = 18;
    *d->descs = ch->aux->descs;
    oo_plat_refuse_debugger(0);
    return 0;
}

/* A3s.dll 0x234032E0. Only the first 18 of the 20 are described. */
int32_t oo_tts_desc_params(uint32_t number, int32_t *count, const oo_param_desc **descs)
{
    oo_channel *ch = channel_of(number);
    desc_args d;

    OO_COVER("tts_desc_params");
    if (!ch) return 4;
    d.count = count;
    d.descs = descs;
    return locked(ch, desc_params, &d);
}

/* A3s.dll 0x23402FA0 */
int32_t oo_tts_get_install_desc(const void **desc)
{
    void *lock;

    OO_COVER("tts_get_install_desc");
    if (!desc) return 10;
    lock = oo_global_engine_lock();
    if (lock) oo_plat_lock(lock);
    *desc = oo_global_install_desc();
    oo_plat_refuse_debugger(0);
    lock = oo_global_engine_lock();
    if (lock) oo_plat_unlock(lock);
    return 0;
}

/* A3s.dll 0x234034F0 */
int32_t oo_tts_get_param_value(uint32_t number, int32_t k, int32_t value, int32_t *out)
{
    oo_channel *ch = channel_of(number);

    OO_COVER("tts_get_param_value");
    if (!ch) return 4;
    if (!oo_channel_lock(ch, 50)) return 15;
    if (k == 12) {
        *out = oo_language_id(value);
    } else if (k == 14 || oo_params_clamp(ch->aux, k, &value)) {
        *out = value;
    } else {
        OO_COVER("tts_get_param_value/none");
        oo_channel_unlock(ch);
        return 7;
    }
    oo_channel_unlock(ch);
    return 0;
}

/* A3s.dll 0x234045A0. The engine thread's event is set even when the lock
 * was not taken. */
int32_t oo_tts_inject_params(uint32_t number, uint32_t n_params, const oo_tts_param *params)
{
    oo_channel *ch = channel_of(number);
    int32_t r = 15;

    OO_COVER("tts_inject_params");
    if (!ch) return 4;
    if (n_params && !params) return 5;
    if (oo_channel_lock(ch, 50)) {
        r = oo_channel_inject(ch, n_params, params);
        oo_channel_unlock(ch);
    }
    oo_plat_engine_signal();
    return r;
}

/* A3s.dll 0x23403890 */
int32_t oo_tts_read_status(uint32_t number, int32_t status[2])
{
    oo_channel *ch;
    int32_t r = 15;

    OO_COVER("tts_read_status");
    if (oo_plat_debugger_seen()) return 18;
    ch = channel_of(number);
    if (!ch) return 4;
    if (oo_channel_lock(ch, 50)) {
        if (ch->queued_flag) {
            status[0] = 1;
            status[1] = ch->queued_mark;
        } else {
            status[0] = ch->talking;
            status[1] = ch->last_mark;
        }
        r = 0;
        oo_channel_unlock(ch);
    }
    oo_plat_refuse_debugger(1);
    return r;
}

typedef struct voices_args {
    int32_t *count, found;
    oo_voice_info **infos, *got;
} voices_args;

static int32_t give_voices(void *arg)
{
    const voices_args *v = (const voices_args *)arg;
    *v->count = v->found;
    *v->infos = v->got;
    return 0;
}

/* An entry's record: its name up to the 0, its shape's first values, some
 * of its flags and its key, in the original's order. */
static void voice_info(oo_voice_info *r, const oo_voice_entry *e)
{
    const uint16_t *from = e->voice_name;
    uint16_t *to = r->name, c;
    do {
        c = *from++;
        *to++ = c;
    } while (c);
    r->flags = e->flags & 0x1070;
    r->uid = oo_voice_entry_key(e);
    r->pitch = e->shape.pitch;
    r->prosody_scale = e->shape.prosody_scale;
    r->f8A = e->shape.f0C;
    r->f88 = e->shape.f08;
}

/* A3s.dll 0x23404CD0 */
int32_t oo_tts_get_voices(uint32_t number, int32_t language, int32_t *count, oo_voice_info **infos)
{
    oo_channel *ch = channel_of(number);
    oo_voice_list *list = oo_global_voice_list();
    oo_voice_info *r;
    voices_args v;
    int32_t k, n = 0;

    OO_COVER("tts_get_voices");
    if (!ch) return 4;
    if (language == -1) {
        *count = list->count;
        *infos = NULL;
        return 0;
    }
    if (oo_language_index(language) == -1) return 8;
    for (k = 0; k < list->count; ++k)
        if ((uint16_t)list->entries[k].lang == (uint32_t)language) ++n;
    if (!oo_channel_lock(ch, 50)) return 15;
    if (ch->voice_infos) {
        oo_plat_free(ch->voice_infos);
        ch->voice_infos = NULL;
    }
    r = (oo_voice_info *)oo_plat_new((uint32_t)n > 0xFFFFFFFFu / 148 ? 0xFFFFFFFFu : (uint32_t)n * 148);
    ch->voice_infos = r;
    v.got = r;
    v.found = 0;
    for (k = 0; k < list->count; ++k) {
        if ((uint16_t)list->entries[k].lang != (uint32_t)language) continue;
        voice_info(r++, &list->entries[k]);
        v.found += 1;
    }
    v.count = count;
    v.infos = infos;
    k = oo_plat_guarded(give_voices, &v, 5);
    oo_channel_unlock(ch);
    return k;
}

/* The characters TTSGetCharSet gives, by its last argument's bits (A3s.dll
 * 0x23450030): DFTX's flags 0x80, 0x200, 0x1 and 0x100. */
static const uint16_t k_charset_masks[16] = {0,     0x80,  0x200, 0x280, 0x1,   0x81,  0x201, 0x281,
                                             0x100, 0x180, 0x300, 0x380, 0x101, 0x181, 0x301, 0x381};

static int32_t free_guarded(void *p)
{
    oo_plat_free(p);
    return 0;
}

/* A3s.dll 0x234035D0. The voice taken is the most recent one, which gains
 * a user each time; the table is read one entry past its count. */
int32_t oo_tts_get_charset(uint32_t number, int32_t *count, uint16_t **chars, uint32_t which)
{
    oo_channel *ch;
    const oo_language_data *lang;
    const uint8_t *e;
    uint32_t key = 0, n;
    uint16_t mask, *out;
    int32_t v, found = 0;

    OO_COVER("tts_get_charset");
    *count = 0;
    *chars = NULL;
    if (!which || which > 15) return 9;
    ch = channel_of(number);
    if (!ch) return 4;
    v = oo_voice_take_recent(&key, oo_global_voice_list());
    if (v == -1) return 8;
    lang = oo_global_voices()[v].lang_data;
    if (!lang) return 8;
    n = lang->chars[0].count + 1;
    e = lang->chars[0].entries;
    mask = k_charset_masks[which];
    if (!oo_channel_lock(ch, 50)) return 15;
    if (ch->charset) {
        oo_plat_guarded(free_guarded, ch->charset, 0);
        ch->charset = NULL;
    }
    out = (uint16_t *)oo_plat_new(n > 0x7FFFFFFFu ? 0xFFFFFFFFu : n * 2);
    ch->charset = out;
    for (; n; --n, e += 6) {
        const uint16_t c = (uint16_t)(e[0] | e[1] << 8), flags = (uint16_t)(e[4] | e[5] << 8);
        if (flags & mask) {
            *out++ = c;
            ++found;
        }
    }
    *count = found + 1;
    *out = 0;
    *chars = ch->charset;
    oo_channel_unlock(ch);
    return 0;
}

/* ---- the SDK's single-channel API (TTS_xxx) ---- */

/* A3s.dll 0x23407CB0: TTS_Open, also exported as TTS_Init. */
int32_t oo_sdk_open(void)
{
    uint32_t number = 0;

    OO_COVER("sdk_open");
    return oo_tts_open(&number, 0, NULL);
}

/* A3s.dll 0x23407CD0 */
int32_t oo_sdk_close(void)
{
    OO_COVER("sdk_close");
    return oo_tts_close(0);
}

/* A3s.dll 0x23407CE0 */
int32_t oo_sdk_version(void)
{
    OO_COVER("sdk_version");
    return oo_tts_version(NULL);
}

/* A3s.dll 0x23407CF0 */
int32_t oo_sdk_config(void)
{
    OO_COVER("sdk_config");
    return oo_tts_config();
}

/* A3s.dll 0x23407D00 */
int32_t oo_sdk_dialog(int32_t a1, int32_t a2, uint32_t pages, int32_t a4, int32_t a5)
{
    OO_COVER("sdk_dialog");
    return oo_tts_dialog(a1, a2, pages, a4, a5);
}

/* A3s.dll 0x23407D10 */
int32_t oo_sdk_desc_params(int32_t *count, const oo_param_desc **descs)
{
    OO_COVER("sdk_desc_params");
    return oo_tts_desc_params(0, count, descs);
}

/* A3s.dll 0x23407D30 */
int32_t oo_sdk_get_params(int32_t *params)
{
    OO_COVER("sdk_get_params");
    return oo_tts_get_params(0, params);
}

/* A3s.dll 0x23407D40 */
int32_t oo_sdk_get_param_value(int32_t k, int32_t value, int32_t *out)
{
    OO_COVER("sdk_get_param_value");
    return oo_tts_get_param_value(0, k, value, out);
}

/* A3s.dll 0x23407D60 */
int32_t oo_sdk_get_charset(int32_t *count, uint16_t **chars, uint32_t which)
{
    OO_COVER("sdk_get_charset");
    return oo_tts_get_charset(0, count, chars, which);
}

/* A3s.dll 0x23407D80 */
int32_t oo_sdk_mute(uint32_t unused)
{
    (void)unused;
    OO_COVER("sdk_mute");
    return oo_tts_mute(0);
}

/* A3s.dll 0x23407D90 */
int32_t oo_sdk_read_status(int32_t status[2])
{
    OO_COVER("sdk_read_status");
    return oo_tts_read_status(0, status);
}

/* A3s.dll 0x23407DA0 */
int32_t oo_sdk_ttp(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text, uint16_t **grammar,
                   uint16_t **phonemes, uint16_t **prosody)
{
    OO_COVER("sdk_ttp");
    return oo_tts_ttp(0, n_params, params, n, text, grammar, phonemes, prosody);
}

/* A3s.dll 0x23407DD0 */
int32_t oo_sdk_pts(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes, const uint16_t *phonemes,
                   uint32_t n_prosody, const uint16_t *prosody)
{
    OO_COVER("sdk_pts");
    return oo_tts_pts(0, n_params, params, n_phonemes, phonemes, n_prosody, prosody);
}

/* A3s.dll 0x23407E00 */
int32_t oo_sdk_get_pros(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes, const uint16_t *phonemes,
                        uint32_t n_prosody, const uint16_t *prosody, uint32_t **durations, uint16_t **pitches)
{
    OO_COVER("sdk_get_pros");
    return oo_tts_get_pros(0, n_params, params, n_phonemes, phonemes, n_prosody, prosody, durations, pitches);
}

/* A3s.dll 0x23407E40 */
int32_t oo_sdk_get_units(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                         const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody, oo_position **units)
{
    OO_COVER("sdk_get_units");
    return oo_tts_get_units(0, n_params, params, n_phonemes, phonemes, n_prosody, prosody, units);
}

/* A3s.dll 0x23407E70 */
int32_t oo_sdk_append(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text)
{
    OO_COVER("sdk_append");
    return oo_tts_append(0, n_params, params, n, text);
}

/* A3s.dll 0x23407E90 */
int32_t oo_sdk_append_in_context(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text,
                                 uint32_t context, uint32_t end)
{
    OO_COVER("sdk_append_in_context");
    return oo_tts_append_in_context(0, n_params, params, n, text, context, end);
}

/* A3s.dll 0x23407EC0 */
int32_t oo_sdk_speak_append(void)
{
    OO_COVER("sdk_speak_append");
    return oo_tts_speak_append(0);
}

/* A3s.dll 0x23407ED0 */
int32_t oo_sdk_speak(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text)
{
    OO_COVER("sdk_speak");
    return oo_tts_speak(0, n_params, params, n, text);
}

/* A3s.dll 0x23407EF0 */
int32_t oo_sdk_inject_params(uint32_t n_params, const oo_tts_param *params)
{
    OO_COVER("sdk_inject_params");
    return oo_tts_inject_params(0, n_params, params);
}

/* A3s.dll 0x23407F10 */
int32_t oo_sdk_get_voice_data_ptr(const void **data)
{
    OO_COVER("sdk_get_voice_data_ptr");
    return oo_tts_get_voice_data_ptr(0, data);
}

/* A3s.dll 0x23407F20 */
int32_t oo_sdk_get_wave_format(oo_wave_format *format)
{
    OO_COVER("sdk_get_wave_format");
    return oo_tts_get_wave_format(0, format);
}

/* A3s.dll 0x23407F30 */
int32_t oo_sdk_set_wave_format(const oo_wave_format *format)
{
    OO_COVER("sdk_set_wave_format");
    return oo_tts_set_wave_format(0, format);
}

/* A3s.dll 0x23407F40 */
int32_t oo_sdk_get_audio_method(int32_t *method)
{
    OO_COVER("sdk_get_audio_method");
    return oo_tts_get_audio_method(0, method);
}

/* A3s.dll 0x23407F50 */
int32_t oo_sdk_set_status(const int32_t status[2])
{
    OO_COVER("sdk_set_status");
    return oo_tts_set_status(0, status);
}

/* A3s.dll 0x23407F60 */
int32_t oo_sdk_get_langs(void *count, void *langs)
{
    OO_COVER("sdk_get_langs");
    return oo_tts_get_langs((int32_t *)count, (const void **)langs);
}

typedef struct sdk_voices_args {
    uint32_t *count, found;
    oo_sdk_voice_info **infos, *made;
} sdk_voices_args;

static int32_t give_sdk_voices(void *arg)
{
    const sdk_voices_args *v = (const sdk_voices_args *)arg;
    *v->count = v->found;
    *v->infos = v->made;
    return 0;
}

/* A3s.dll 0x23407F70. The records are read from channel 0's own array,
 * not through the pointer TTSGetVoices gave (for a language of -1 that
 * array is the one an earlier call left), and the copy is never freed. */
int32_t oo_sdk_get_voices(int32_t language, uint32_t *count, oo_sdk_voice_info **infos)
{
    uint32_t n = 0, i;
    oo_voice_info *got = NULL;
    const oo_voice_info *from;
    oo_sdk_voice_info *out;
    sdk_voices_args v;
    int32_t r;

    OO_COVER("sdk_get_voices");
    r = oo_tts_get_voices(0, language, (int32_t *)&n, &got);
    if (r) return r;
    out = (oo_sdk_voice_info *)oo_plat_new(n > 0xFFFFFFFFu / 144 ? 0xFFFFFFFFu : n * 144);
    from = oo_global_channels()[0]->voice_infos;
    for (i = 0; i < n; ++i) {
        const uint16_t *s = from[i].name;
        uint16_t *d = out[i].name, c;
        do {
            c = *s++;
            *d++ = c;
        } while (c);
        out[i].flags = from[i].flags;
        out[i].uid = from[i].uid;
        out[i].pitch = from[i].pitch;
        out[i].f86 = from[i].f8A;
        out[i].f84 = from[i].f88;
    }
    v.count = count;
    v.infos = infos;
    v.found = n;
    v.made = out;
    return oo_plat_guarded(give_sdk_voices, &v, 5);
}

/* A3s.dll 0x234080C0 */
int32_t oo_sdk_get_voices_ex(int32_t language, int32_t *count, oo_voice_info **infos)
{
    OO_COVER("sdk_get_voices_ex");
    return oo_tts_get_voices(0, language, count, infos);
}

/* The SDK's callback (A3s.dll 0x2346E990), for every channel. */
static oo_sdk_audio_fn g_sdk_callback;

/* A3s.dll 0x234080E0 */
uint32_t OO_STDCALL oo_sdk_audio_callback(uint32_t channel, int16_t *pcm, uint32_t n, oo_mark *marks, uint32_t nmarks)
{
    (void)channel;
    OO_COVER("sdk_audio_callback");
    if (!g_sdk_callback) return 16;
    return g_sdk_callback(pcm, n, marks, nmarks);
}

/* A3s.dll 0x23408110 */
int32_t oo_sdk_set_audio_method(int32_t method, oo_sdk_audio_fn callback)
{
    OO_COVER("sdk_set_audio_method");
    g_sdk_callback = callback;
    return oo_tts_set_audio_method(0, method, oo_sdk_audio_callback);
}

/* ---- closing ---- */

/* A3s.dll 0x234063F0 */
int32_t oo_engine_stop(void)
{
    OO_COVER("engine_stop");
    if (*oo_global_open_channels() != 0) return 1;
    if (*oo_global_engine_running()) {
        OO_COVER("engine_stop/thread");
        *oo_global_engine_running() = 0;
        oo_plat_engine_kill_timer();
        oo_plat_engine_post(0x800A, 0);
        oo_plat_engine_signal();
        oo_plat_engine_join(5000);
    }
    return 0;
}

/* A3s.dll 0x23405140 */
int32_t oo_tts_close(uint32_t number)
{
    oo_channel **const table = oo_global_channels();
    oo_channel *ch;
    uint32_t *limit, k;
    int32_t waits = 0;
    void *lock;

    OO_COVER("tts_close");
    if (!channel_of(number)) return 4;
    oo_tts_mute(number);
    oo_plat_engine_post(0x8014, number);
    oo_plat_engine_signal();
    do { /* the engine thread lets the channel go */
        ++waits;
        if (!table[number]->f50) break;
        oo_plat_sleep(10);
    } while (waits < 10);
    if (!number) oo_device_unload();
    lock = oo_global_engine_lock();
    if (lock) oo_plat_lock(lock);
    oo_effects_unload((oo_effects *)table[number]->sfx18);
    ch = table[number];
    if (ch) {
        oo_channel_destroy(ch);
        oo_plat_free(ch);
        table[number] = NULL;
    }
    limit = oo_global_channel_limit();
    if (number == *limit - 1) {
        k = number;
        if (k) do {
                if (table[k]) break;
                --k;
            } while (k);
        *limit = k + 1;
    }
    *oo_global_open_channels() -= 1;
    oo_engine_stop();
    lock = oo_global_engine_lock();
    if (lock) oo_plat_unlock(lock);
    return 0;
}

/* A3s.dll 0x23405AD0. Channel 32 is left open. */
int32_t oo_tts_close_down(void)
{
    void *lock = oo_global_engine_lock();
    int32_t k, r;

    OO_COVER("tts_close_down");
    if (lock) oo_plat_lock(lock);
    for (k = 0; k < 32; ++k)
        if (oo_global_channels()[k]) oo_tts_close((uint32_t)k);
    r = oo_engine_stop();
    lock = oo_global_engine_lock();
    if (lock) oo_plat_unlock(lock);
    return r;
}

/* ---- the version, the languages and the configuration program ---- */

static int32_t give_version(void *arg)
{
    oo_version_info *const v = (oo_version_info *)arg;
    const oo_install_desc *const desc = oo_global_install_desc();
    if (v) {
        oo_global_version(&v->major, &v->minor); /* the original's 3.06 */
        v->flags = 0;
        if (desc->evaluation) v->flags = 1;
        if (desc->beta) v->flags |= 2;
        if (*oo_global_without_orpheus_dll()) v->flags |= 4;
    }
    return 0;
}

/* A3s.dll 0x23402FF0 */
int32_t oo_tts_version(oo_version_info *info)
{
    void *lock = oo_global_engine_lock();
    int32_t r;

    OO_COVER("tts_version");
    if (lock) oo_plat_lock(lock);
    r = oo_engine_start();
    if (r) {
        OO_COVER("tts_version/not_started");
        lock = oo_global_engine_lock();
        if (lock) oo_plat_unlock(lock);
        return r;
    }
    if (oo_plat_debugger_seen()) { /* the engine is left running */
        lock = oo_global_engine_lock();
        if (lock) oo_plat_unlock(lock);
        return 18;
    }
    r = oo_plat_guarded(give_version, info, 18);
    oo_engine_stop();
    lock = oo_global_engine_lock();
    if (lock) oo_plat_unlock(lock);
    return r;
}

typedef struct {
    int32_t *count;
    const void **langs;
} langs_args;

static int32_t give_langs(void *arg)
{
    const langs_args *const a = (const langs_args *)arg;
    *a->count = oo_global_language_count();
    *a->langs = oo_global_languages();
    return 0;
}

/* A3s.dll 0x23404C20. The engine is left running. */
int32_t oo_tts_get_langs(int32_t *count, const void **langs)
{
    void *lock = oo_global_engine_lock();
    int32_t r;

    OO_COVER("tts_get_langs");
    if (lock) oo_plat_lock(lock);
    r = oo_engine_start();
    if (!r) {
        langs_args a;
        a.count = count;
        a.langs = langs;
        r = oo_plat_guarded(give_langs, &a, 5);
    }
    lock = oo_global_engine_lock();
    if (lock) oo_plat_unlock(lock);
    return r;
}

/* A3s.dll 0x23403140 */
int32_t oo_tts_config(void)
{
    void *lock = oo_global_engine_lock();
    uint32_t exit_code;
    int32_t r = 0;

    OO_COVER("tts_config");
    if (lock) oo_plat_lock(lock);
    if (!oo_plat_config_is_host() && !oo_plat_config_raise()) {
        oo_plat_config_run("-about", &exit_code);
        if (exit_code > 0) r = 1;
    }
    lock = oo_global_engine_lock();
    if (lock) oo_plat_unlock(lock);
    return r;
}

/* A3s.dll 0x234031C0. Only `pages` is read. */
int32_t oo_tts_dialog(int32_t a1, int32_t a2, uint32_t pages, int32_t a4, int32_t a5)
{
    void *lock;
    uint32_t exit_code;
    int32_t r = 0;

    OO_COVER("tts_dialog");
    (void)a1;
    (void)a2;
    (void)a4;
    (void)a5;
    if (oo_plat_debugger_seen()) return 18;
    lock = oo_global_engine_lock();
    if (lock) oo_plat_lock(lock);
    if (!oo_plat_config_is_host() && !oo_plat_config_raise()) {
        const char *option;
        if (pages & 0x20000) option = "-audio";
        else if (pages & 0x40000) option = "-language";
        else if (pages & 0x80000) option = "-advances";
        else if (pages & 0x100000) option = "-voice";
        else if (pages & 0x200000) option = "-activate";
        else option = "-about";
        oo_plat_config_run(option, &exit_code);
        if (exit_code > 0) r = 1;
    }
    lock = oo_global_engine_lock();
    if (lock) oo_plat_unlock(lock);
    return r;
}

/* ---- start-up and opening ---- */

/* The engine's lock released, and r. */
static int32_t engine_unlocked(int32_t r)
{
    void *lock = oo_global_engine_lock();
    if (lock) oo_plat_unlock(lock);
    return r;
}

/* A3s.dll 0x23402F70 */
int32_t oo_tts_startup(void)
{
    void *lock = oo_global_engine_lock();

    OO_COVER("tts_startup");
    if (lock) oo_plat_lock(lock);
    return engine_unlocked(oo_engine_start());
}

/* A3s.dll 0x23404F60 */
int32_t oo_tts_open(uint32_t *number, int32_t method, oo_audio_fn callback)
{
    oo_channel **const table = oo_global_channels();
    void *lock = oo_global_engine_lock(), *p;
    oo_channel *ch;
    uint32_t k;
    int32_t r;

    OO_COVER("tts_open");
    if (lock) oo_plat_lock(lock);
    if (*oo_global_open_channels() >= 32 || oo_plat_debugger_seen()) return engine_unlocked(18);
    r = oo_engine_start();
    if (r) return engine_unlocked(r);
    if (!oo_global_speech_on()) {
        OO_COVER("tts_open/speech_off");
        oo_engine_stop();
        return engine_unlocked(18);
    }
    if (oo_global_install_desc()->expired) { /* the evaluation has ended */
        oo_engine_stop();
        return engine_unlocked(16);
    }
    if (!method) {
        OO_COVER("tts_open/device");
        k = 0;
        if (table[0]) return engine_unlocked(1);
        r = oo_device_load();
        if (r) return engine_unlocked(r);
    } else {
        for (k = 1; k < 32; ++k)
            if (!table[k]) break;
        if (k == 32) return engine_unlocked(18);
    }
    p = oo_plat_new((uint32_t)sizeof(oo_channel)); /* 0x3830 bytes on x86 */
    /* at the rate it synthesises at (src/engine/doubled.h) */
    ch = p ? oo_channel_init((oo_channel *)p, (int32_t)k, oo_engine_rate()) : NULL;
    r = oo_channel_set_method(ch, method, callback);
    if (r) {
        OO_COVER("tts_open/refused");
        if (ch) {
            oo_channel_destroy(ch);
            oo_plat_free(ch);
        }
        return engine_unlocked(r);
    }
    if (k >= *oo_global_channel_limit()) *oo_global_channel_limit() = k + 1;
    *oo_global_open_channels() += 1;
    table[k] = ch;
    ch->f50 = 1;
    *number = k;
    oo_channel_unlock(table[k]);
    oo_tts_mute(*number);
    return engine_unlocked(0);
}

/* ---- phonemes to speech ---- */

static void *slot_init(void *p) { return oo_synth_slot_init((oo_synth_slot *)p); }

/* A3s.dll 0x23403D00: the runtime's `vector constructor iterator': count
 * objects of `size` bytes from p, the first first, each made by ctor. */
static void construct_array(void *p, uint32_t size, int32_t count, void *(*ctor)(void *))
{
    uint8_t *at = (uint8_t *)p;
    int32_t i;

    OO_COVER("construct_array");
    for (i = count - 1; i >= 0; --i) {
        ctor(at);
        at += size;
    }
}

/* Room for n symbols and 10 more, each made as the synthesiser's slots are
 * (NULL without memory). The size is all ones when it does not fit in 32
 * bits, as the compiler's operator new[] asks. */
static oo_sym *new_symbols(uint32_t n)
{
    const uint32_t count = n + 10;
    const uint64_t bytes = (uint64_t)count * 20u;
    oo_sym *p = (oo_sym *)oo_plat_new(bytes > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)bytes);
    if (p) construct_array(p, 20, (int32_t)count, slot_init);
    return p;
}

/* The language whose tables read phonemes: that of the synthesiser's
 * language and voice parameters (12 and 7), NULL when it has no data.
 * Looking it up takes a user of the voice that is never given back. */
static const oo_language_data *phoneme_language(oo_channel *ch)
{
    const oo_synth *s = ch->synth;
    const int32_t k = oo_voice_lookup(s->param_values[12], s->param_values[7], -1, oo_global_voice_list());
    return k == -1 ? NULL : oo_global_voices()[k].lang_data;
}

/* What TTSPTS, TTSGetUnits and TTSGetPros do alike once the phonemes and
 * the prosody are symbols: the prosody marks the stress, each parameter
 * marks its phoneme (the last one past the end), the synthesiser's
 * parameters are reloaded and these queued, and the phonemes go to the
 * unit queue. */
static void queue_phonemes(oo_channel **table, uint32_t number, const oo_tts_param *params, uint32_t n_params,
                           oo_sym *syms, const oo_sym *pros, uint32_t n_phonemes, uint32_t n_prosody)
{
    uint32_t i;

    oo_rules_stress(syms, pros, n_phonemes, (int32_t)n_prosody);
    for (i = 0; i < n_params; ++i) {
        uint32_t at = params[i].phon_index;
        oo_sym *p;
        if (at >= n_phonemes) at = n_phonemes ? n_phonemes - 1 : 0;
        p = &syms[at];
        p->f0E = (uint16_t)(p->f0E | oo_param_mask(&params[i]));
        p->f10 = (uint16_t)(p->f10 + 1);
    }
    oo_synth_reload_params(table[number]->synth);
    oo_synth_queue_changes(table[number]->synth, params, n_params);
    for (i = 0; i < n_phonemes; ++i) oo_list_push(table[number]->units, &syms[i]);
}

/* A3s.dll 0x23405270 */
int32_t oo_tts_pts(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                   const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody)
{
    oo_channel **const table = oo_global_channels();
    const oo_language_data *lang;
    oo_sym *syms, *pros;

    OO_COVER("tts_pts");
    if (!channel_of(number)) return 4;
    if (n_params && !params) return 5;
    if (!n_phonemes || !n_prosody) return 0;
    if (!oo_channel_lock(table[number], 50)) return 15;
    lang = phoneme_language(table[number]);
    if (!lang) {
        OO_COVER("tts_pts/no_language");
        oo_channel_unlock(table[number]);
        return 8;
    }
    syms = new_symbols(n_phonemes);
    oo_syms_from_chars(&lang->chars[1], syms, phonemes, n_phonemes); /* DFPH */
    pros = new_symbols(n_prosody);
    oo_syms_from_chars(&lang->chars[2], pros, prosody, n_prosody); /* DFPR */
    queue_phonemes(table, number, params, n_params, syms, pros, n_phonemes, n_prosody);
    oo_channel_pump(table[number]);
    oo_channel_unlock(table[number]);
    if (syms) oo_plat_free(syms);
    if (pros) oo_plat_free(pros);
    return 0;
}

/* ---- units and prosody ---- */

/* The next utterance in the unit queue started and synthesised to its
 * end, its sound thrown away, so that the synthesiser's positions hold it:
 * 0 when there is none. */
static int run_utterance(oo_channel **table, uint32_t number, oo_synth *s, int32_t *count)
{
    if (!oo_synth_next_utterance(s, table[number]->units)) return 0;
    OO_COVER("run_utterance");
    oo_synth_build_positions(s, table[number]->fsynth);
    oo_synth_choose_segments(s);
    oo_synth_split_positions(s);
    oo_synth_select_units(s);
    oo_synth_levels(s); /* through 0x2340DE30, a jump to it */
    oo_compact_new_utterance(s); /* OpenOrpheus's own: a compact voice's tracks are made again */
    oo_channel_clear_block(table[number]);
    oo_synth_start(s);
    oo_channel_queue_events(table[number], s);
    oo_channel_select_mode(table[number], s);
    do oo_channel_synth_block(table[number], s, count);
    while (*count);
    return 1;
}

static void delete_buffer(oo_buffer *b)
{
    if (b) oo_buffer_delete(b);
}

/* A3s.dll 0x23403D40 */
int32_t oo_tts_get_units(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                         const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody, oo_position **units)
{
    oo_channel **const table = oo_global_channels();
    const oo_language_data *lang;
    oo_buffer *phon_buf, *pros_buf;
    oo_sym *syms, *pros;
    oo_synth *s;
    oo_pitch_memory memory;
    int32_t count = 0, i;
    int ran;

    OO_COVER("tts_get_units");
    if (!channel_of(number)) return 4;
    if (n_params && !params) return 5;
    if (!n_phonemes || !n_prosody) return 0;
    if (!oo_channel_lock(table[number], 50)) return 15;
    lang = phoneme_language(table[number]);
    if (!lang) {
        OO_COVER("tts_get_units/no_language");
        oo_channel_unlock(table[number]);
        return 8;
    }
    phon_buf = oo_buffer_new(400, 20);
    pros_buf = oo_buffer_new(200, 20);
    syms = (oo_sym *)oo_buffer_reserve(phon_buf, (int32_t)n_phonemes);
    pros = (oo_sym *)oo_buffer_reserve(pros_buf, (int32_t)n_prosody);
    oo_syms_from_chars(&lang->chars[1], syms, phonemes, n_phonemes); /* DFPH */
    oo_syms_from_chars(&lang->chars[2], pros, prosody, n_prosody);   /* DFPR */
    queue_phonemes(table, number, params, n_params, syms, pros, n_phonemes, n_prosody);
    s = table[number]->synth;
    memory = oo_pitch_remember(&s->pitch);
    ran = run_utterance(table, number, s, &count);
    oo_pitch_recall(&s->pitch, &memory); /* nothing was said: the next phrase follows the last one spoken */
    if (ran) {
        *units = (oo_position *)oo_buffer_reserve(table[number]->bufs[5], s->f61AAC + 4);
        if (!*units) {
            OO_COVER("tts_get_units/no_memory");
            delete_buffer(phon_buf);
            delete_buffer(pros_buf);
            oo_channel_unlock(table[number]);
            return 5;
        }
        for (i = 0; i < s->f61AAC + 4; ++i) memcpy(&(*units)[i], &s->positions[i], sizeof(oo_position));
    }
    oo_synth_clear_positions(s);
    oo_synth_reset_positions(s);
    oo_channel_unlock(table[number]);
    delete_buffer(phon_buf);
    delete_buffer(pros_buf);
    return 0;
}

/* A3s.dll 0x234054F0 */
int32_t oo_tts_get_pros(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                        const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody, uint32_t **durations,
                        uint16_t **pitches)
{
    oo_channel **const table = oo_global_channels();
    const oo_language_data *lang;
    oo_buffer *phon_buf, *pros_buf;
    oo_sym *syms, *pros;
    oo_synth *s;
    oo_pitch_memory memory;
    int32_t count = 0, r;
    uint32_t i;

    OO_COVER("tts_get_pros");
    if (!channel_of(number)) return 4;
    if (n_params && !params) return 5;
    if (!n_phonemes || !n_prosody) return 0;
    if (!oo_channel_lock(table[number], 50)) return 15;
    lang = phoneme_language(table[number]);
    if (!lang) {
        OO_COVER("tts_get_pros/no_language");
        oo_channel_unlock(table[number]);
        return 8;
    }
    phon_buf = oo_buffer_new(400, 20);
    pros_buf = oo_buffer_new(200, 20);
    syms = (oo_sym *)oo_buffer_reserve(phon_buf, (int32_t)n_phonemes);
    pros = (oo_sym *)oo_buffer_reserve(pros_buf, (int32_t)n_prosody);
    oo_syms_from_chars(&lang->chars[1], syms, phonemes, n_phonemes); /* DFPH */
    oo_syms_from_chars(&lang->chars[2], pros, prosody, n_prosody);   /* DFPR */
    queue_phonemes(table, number, params, n_params, syms, pros, n_phonemes, n_prosody);
    s = table[number]->synth;
    i = 0;
    *durations = (uint32_t *)oo_buffer_reserve(table[number]->bufs[3], (int32_t)n_phonemes);
    *pitches = (uint16_t *)oo_buffer_reserve(table[number]->bufs[4], (int32_t)n_phonemes);
    if (!*durations || !*pitches) {
        OO_COVER("tts_get_pros/no_memory");
        if (*durations) oo_buffer_free(table[number]->bufs[3]);
        *durations = NULL;
        if (*pitches) oo_buffer_free(table[number]->bufs[4]);
        *pitches = NULL;
        delete_buffer(phon_buf);
        delete_buffer(pros_buf);
        oo_channel_unlock(table[number]);
        return 5;
    }
    memory = oo_pitch_remember(&s->pitch);
    while (i < n_phonemes) {
        if (!run_utterance(table, number, s, &count)) {
            OO_COVER("tts_get_pros/no_more");
            do { /* the phonemes no utterance reached */
                (*durations)[i] = 0;
                (*pitches)[i] = 0;
                ++i;
            } while (i < n_phonemes);
            break;
        }
        /* the positions from the third on, one or two to a phoneme */
        r = 2;
        if (s->f61AAC + 2 > 2) {
            do {
                const uint16_t flags = syms[i].flags;
                const uint32_t kind = flags & 0xF000u;
                const oo_position *p = &s->positions[r];
                if (kind == 0x4000 || kind == 0x8000) {
                    if (p->code == 32) {
                        (*durations)[i] = p->ratio_den;
                        (*pitches)[i] = p->pitch;
                        ++r;
                    } else {
                        (*durations)[i] = 0;
                        (*pitches)[i] = 0;
                    }
                } else if (kind == 0x1000 || kind == 0x2000 || flags == 0) {
                    (*durations)[i] = 0;
                    (*pitches)[i] = 0;
                } else {
                    (*durations)[i] = p->ratio_den;
                    (*pitches)[i] = p->pitch;
                    ++r;
                    if (s->voice->flags & 0x100) {
                        OO_COVER("tts_get_pros/two_positions");
                        (*durations)[i] += s->positions[r].ratio_den;
                        ++r;
                    }
                }
                ++i;
            } while (r < s->f61AAC + 2 && i < n_phonemes);
            /* A fix: the original goes on until the positions run out, past the
             * last phoneme. There it reads symbols that nothing set, writes past
             * both arrays and can crash, as it did in the corpus. Every value it
             * gives is written before then, so stopping here changes none. */
            if (i >= n_phonemes && r < s->f61AAC + 2) OO_COVER("tts_get_pros/stopped");
        }
    }
    oo_pitch_recall(&s->pitch, &memory); /* as in TTSGetUnits */
    oo_synth_clear_positions(s);
    oo_synth_reset_positions(s);
    oo_channel_unlock(table[number]);
    delete_buffer(phon_buf);
    delete_buffer(pros_buf);
    return 0;
}
