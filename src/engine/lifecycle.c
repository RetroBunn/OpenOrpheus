/*
 * lifecycle.c - destroying a channel. See lifecycle.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "engine/lifecycle.h"

#include <stddef.h>
#include <string.h>

#include "audio/resample.h"
#include "audio/tone.h"
#include "common/buffer.h"
#include "common/coverage.h"
#include "engine/device.h"
#include "engine/doubled.h"
#include "engine/params.h"
#include "engine/pending.h"
#include "engine/sfx.h"
#include "engine/voicedata.h"
#include "platform.h"
#include "synth/fsynth.h"
#include "synth/prosody.h"
#include "synth/synth.h"
#include "text/symbols.h"

/* A3s.dll 0x2340D600 */
void oo_channel_aux_destroy(oo_channel_aux *a)
{
    OO_COVER("channel_aux_destroy");
    a->fB44 = 0;
    a->fB48 = 0;
}

/* A3s.dll 0x23401CE0 */
void oo_channel_destroy(oo_channel *ch)
{
    int k;

    OO_COVER("channel_destroy");
    oo_channel_doubled_free(ch); /* OpenOrpheus's own (src/engine/doubled.h) */
    oo_voice_entry_release_locked(oo_global_voices() + ch->text_voice);
    oo_voice_entry_release_locked(oo_global_voices() + ch->synth_voice);
    if (ch->lock) oo_plat_close(ch->lock);
    if (ch->charset) {
        oo_plat_free(ch->charset);
        ch->charset = NULL;
    }
    if (ch->voice_infos) {
        oo_plat_free(ch->voice_infos);
        ch->voice_infos = NULL;
    }
    if (ch->input) {
        oo_symbol_destroy(ch->input);
        oo_plat_free(ch->input);
        ch->input = NULL;
    }
    if (ch->sfx18) {
        oo_effects_destroy((oo_effects *)ch->sfx18);
        oo_plat_free(ch->sfx18);
        ch->sfx18 = NULL;
    }
    ch->sfx = NULL;
    if (ch->fsynth) {
        oo_fs_destruct(ch->fsynth);
        oo_plat_free(ch->fsynth);
        ch->fsynth = NULL;
    }
    if (ch->synth) {
        oo_synth_destroy(ch->synth);
        oo_plat_free(ch->synth);
        ch->synth = NULL;
    }
    if (ch->text) {
        oo_text_queue_destroy(ch->text);
        oo_plat_free(ch->text);
        ch->text = NULL;
    }
    if (ch->aux) {
        oo_channel_aux_destroy(ch->aux);
        oo_plat_free(ch->aux);
        ch->aux = NULL;
    }
    if (ch->units) {
        oo_list_destroy(ch->units);
        oo_plat_free(ch->units);
        ch->units = NULL;
    }
    if (ch->sfx_interp) {
        oo_interp_destroy(ch->sfx_interp);
        oo_plat_free(ch->sfx_interp);
        ch->sfx_interp = NULL;
    }
    if (ch->sfx_decim) {
        oo_decim_destroy(ch->sfx_decim);
        oo_plat_free(ch->sfx_decim);
        ch->sfx_decim = NULL;
    }
    if (ch->sfx_mem) {
        oo_buffer_delete(ch->sfx_mem);
        ch->sfx_mem = NULL;
    }
    ch->sfx_buf = NULL;
    if (ch->text2) {
        oo_text_queue_destroy(ch->text2);
        oo_plat_free(ch->text2);
        ch->text2 = NULL;
    }
    for (k = 0; k < 6; ++k) {
        if (ch->bufs[k]) {
            oo_buffer_delete(ch->bufs[k]);
            ch->bufs[k] = NULL;
        }
    }
    for (k = 0; k < 6; ++k) ch->buf_data[k] = NULL;
}

/* ---- opening a channel ---- */

/* The parameters' descriptions (A3s.dll 0x234511C8): kind (1 a range, 0 a
 * list whose length the channel sets, 2 an index mark), smallest, largest,
 * and name. */
static const struct {
    int32_t kind, min, max;
    const char *name;
} g_param_table[20] = {
    {1, 10, 1000, "Speed (wpm)"},
    {1, 50, 500, "Pitch Base (Hz)"},
    {1, 0, 31, "Spelling"},
    {1, 0, 8, "Skim Reading Level"},
    {1, 0, 100, "Pause (ms)"},
    {1, 0, 1000, "Word Pause (ms)"},
    {1, 0, 2000, "Phrase Pause (ms)"},
    {1, 0, 63, "Voice"},
    {1, 0, 100, "Volume (%)"},
    {1, -100, 100, "Balance (%)"},
    {1, -100, 100, "Bass Lift (%)"},
    {1, -100, 100, "High Lift (%)"},
    {0, 0, 0, "Language ID"},
    {0, 0, 0, "Sound Effect Index"},
    {2, 0, -1, "Index Value"},
    {1, 0, 1, "Exceptions "},
    {1, 0, 1, "Anomalies "},
    {1, 0, 100, "Prosody Scale"},
    {1, 10, 1000, "Interpolation Speed (wpm)"},
    {1, -1, 1, "Override Skim Level"},
};

/* A3s.dll 0x2340D670 (__stdcall): the descriptions from the table; each
 * name through wcsncpy into 64 characters, cut at 63 when it fills them. */
static void param_descs(oo_param_desc *d)
{
    int k, i;
    for (k = 0; k < 20; ++k) {
        const char *name = g_param_table[k].name;
        int len = 0;
        d[k].kind = g_param_table[k].kind;
        d[k].min = g_param_table[k].min;
        d[k].max = g_param_table[k].max;
        for (i = 0; i < 64 && name[i]; ++i) d[k].name[i] = (uint16_t)(uint8_t)name[i];
        for (; i < 64; ++i) d[k].name[i] = 0;
        while (name[len]) ++len;
        if (len >= 64) d[k].name[63] = 0;
    }
}

/* A3s.dll 0x2340D8E0 */
oo_channel_aux *oo_channel_aux_init(oo_channel_aux *a)
{
    int k;

    OO_COVER("channel_aux_init");
    for (k = 0; k < 20; ++k) a->descs[k].name = a->names[k];
    param_descs(a->descs);
    oo_params_defaults(a->params);
    a->fB48 = 0;
    a->fB40 = 0;
    a->fB44 = 0;
    return a;
}

/* A3s.dll 0x23406A60: the output buffer, its events and the tone
 * filters' state. Returns 0. OpenOrpheus's own 44100 Hz output's doubling
 * begins again with them (src/engine/doubled.h). */
int32_t oo_channel_clear_output(oo_channel *ch)
{
    OO_COVER("channel_clear_output");
    oo_channel_doubled_clear(ch);
    ch->out_count = 0;
    ch->mark_count = 0;
    ch->pending_count = 0;
    ch->tone.bass.w2 = 0.0;
    ch->tone.bass.w1 = 0.0;
    ch->tone.treble.w2 = 0.0;
    ch->tone.treble.w1 = 0.0;
    ch->out_full = 0;
    return 0;
}

/* A3s.dll 0x23401B90 */
int32_t oo_channel_setup(oo_channel *ch, int32_t index, int32_t rate)
{
    OO_COVER("channel_setup");
    ch->talking = 0;
    ch->last_mark = 0;
    ch->queued_flag = 0;
    ch->queued_mark = 0;
    ch->volume_scale = 100;
    oo_tone_set(&ch->tone, ch->synth->params[10], ch->synth->params[11], rate); /* 0x23401860 */
    ch->synthesizing = 0;
    ch->next_mode = 1;
    ch->active_mode = 1;
    ch->mode = 1;
    ch->warmup = 0;
    ch->countdown = 0;
    memset(ch->block, 0, sizeof ch->block);
    ch->block_count = 0;
    oo_channel_clear_output(ch);
    memset(ch->device_status, 0, sizeof ch->device_status);
    memset(ch->out, 0, sizeof ch->out);
    memset(ch->device_marks, 0, sizeof ch->device_marks);
    memset(ch->marks, 0, sizeof ch->marks);
    memset(ch->pending_marks, 0, sizeof ch->pending_marks);
    oo_fs_reset(ch->fsynth, 0);
    oo_effects_setup((oo_effects *)ch->sfx18);
    ch->aux->descs[12].max = oo_global_language_count() - 1;
    ch->aux->descs[13].max = ch->sfx18->effects - 2;
    oo_synth_reload_params(ch->synth);
    oo_synth_reset(ch->synth);
    oo_synth_reset_positions(ch->synth);
    ch->index = index;
    return index;
}

/* The block of output the effects are made in, as the original sizes it:
 * 30406950 / rate samples (1379 at 22050 Hz). */
#define SFX_BLOCK(rate) (30406950 / (rate))

/* A3s.dll 0x23401F90. Two filters it builds on its own stack are left
 * out, as are the exception paths that free what was made. */
oo_channel *oo_channel_init(oo_channel *ch, int32_t index, int32_t rate)
{
    static const int32_t buf_count[6] = {1024, 1024, 1024, 1024, 1024, 256};
    /* [5] holds TTSGetUnits's positions: 204 bytes each on x86, as the
     * original's, more where pointers are wider */
    static const int32_t buf_elem[6] = {2, 2, 2, 4, 2, (int32_t)sizeof(oo_position)};
    void *p;
    int k;

    OO_COVER("channel_init");
    p = oo_plat_new((uint32_t)sizeof(oo_channel_aux));
    ch->aux = p ? oo_channel_aux_init((oo_channel_aux *)p) : NULL;
    p = oo_plat_new((uint32_t)sizeof(oo_effects));
    ch->sfx18 = p ? &oo_effects_init((oo_effects *)p)->source : NULL;
    ch->sfx = ch->sfx18;
    ch->text_lang = NULL;
    ch->text_lang700 = NULL;
    ch->text_header = NULL;
    ch->text_voice = -1;
    ch->synth_voice = -1;
    p = oo_plat_new(OO_SYMBOL_SIZE);
    ch->input = p ? oo_texts_init((oo_symbol *)p, ch->aux, &ch->text_voice, &ch->text_lang, &ch->text_lang700,
                                  &ch->text_header)
                  : NULL;
    p = oo_plat_new((uint32_t)sizeof(oo_text_queue));
    ch->text = p ? oo_text_queue_init((oo_text_queue *)p, ch->aux, &ch->text_voice, &ch->text_lang, &ch->text_lang700,
                                      &ch->text_header)
                 : NULL;
    p = oo_plat_new((uint32_t)sizeof(oo_text_queue));
    ch->text2 = p ? oo_text_queue_init((oo_text_queue *)p, ch->aux, &ch->text_voice, &ch->text_lang,
                                       &ch->text_lang700, &ch->text_header)
                  : NULL;
    p = oo_plat_new((uint32_t)sizeof(oo_list));
    ch->units = p ? oo_list_init((oo_list *)p, 16, 1024, 20) : NULL;
    p = oo_plat_new((uint32_t)sizeof(oo_synth));
    ch->synth = p ? oo_synth_init((oo_synth *)p, ch->aux, &ch->synth_voice, ch->sfx, rate) : NULL;
    p = oo_plat_new((uint32_t)sizeof(oo_fsynth));
    ch->fsynth = p ? oo_fs_construct((oo_fsynth *)p, rate) : NULL;
    p = oo_plat_new((uint32_t)sizeof(oo_interpolator));
    ch->sfx_interp = p ? oo_interp_init((oo_interpolator *)p, 25) : NULL;
    p = oo_plat_new((uint32_t)sizeof(oo_decimator));
    ch->sfx_decim = p ? oo_decim_init((oo_decimator *)p, 25) : NULL;
    oo_resample_setup(ch->sfx_decim, ch->sfx_interp, 11025, rate);
    p = oo_plat_new((uint32_t)sizeof(oo_buffer));
    ch->sfx_mem = p ? oo_buffer_init((oo_buffer *)p, SFX_BLOCK(rate), 2) : NULL;
    ch->sfx_buf = (int16_t *)oo_buffer_reserve(ch->sfx_mem, SFX_BLOCK(rate));
    ch->charset = NULL;
    ch->voice_infos = NULL;
    ch->f50 = 0;
    ch->mute = 0;
    ch->talking = 0;
    ch->last_mark = 0;
    ch->queued_flag = 0;
    ch->queued_mark = 0;
    ch->busy = 0;
    ch->device_hold = 0;
    ch->padded = 0;
    ch->device_state = 0;
    ch->use_mixer = 1;
    for (k = 0; k < 6; ++k) {
        p = oo_plat_new((uint32_t)sizeof(oo_buffer));
        ch->bufs[k] = p ? oo_buffer_init((oo_buffer *)p, buf_count[k], buf_elem[k]) : NULL;
    }
    for (k = 0; k < 6; ++k) ch->buf_data[k] = oo_buffer_reserve(ch->bufs[k], buf_count[k]);
    ch->wave_format.extra = 0;
    ch->wave_format.tag = 1; /* PCM */
    ch->wave_format.channels = 1;
    /* the rate the client gets: twice the engine's at OpenOrpheus's 44100 Hz (src/engine/doubled.h) */
    ch->wave_format.rate = (uint32_t)rate * (uint32_t)oo_output_factor();
    ch->wave_format.align = 2;
    ch->wave_format.bytes_per_sec = ch->wave_format.rate * 2u;
    ch->wave_format.bits = 16;
    ch->audio_method = 2;
    ch->callback = NULL;
    ch->capacity = 172;
    ch->lock = oo_plat_semaphore_new();
    oo_channel_setup(ch, index, rate);
    return ch;
}

/* A3s.dll 0x23401AA0 */
int32_t oo_channel_set_method(oo_channel *ch, int32_t method, oo_audio_fn callback)
{
    int32_t r;

    OO_COVER("channel_set_method");
    if (method == ch->audio_method && (method != 1 || callback == ch->callback)) return 0;
    if (ch->audio_method == 0) oo_device_close();
    switch (method) {
    case 0: /* the internal device */
        OO_COVER("channel_set_method/device");
        r = oo_device_open();
        if (r == 0) ch->audio_method = 0;
        return r;
    case 1: /* a callback */
        if (!callback) return 9;
        ch->audio_method = 1;
        ch->callback = callback;
        return 0;
    case 2:
        ch->audio_method = 2;
        return 0;
    default:
        return 9;
    }
}

/* A3s.dll 0x23401B50: let the next caller in. */
/* A3s.dll 0x23401B30 */
uint8_t oo_channel_lock(oo_channel *ch, uint32_t ms)
{
    OO_COVER("channel_lock");
    return oo_plat_semaphore_wait(ch->lock, ms);
}

void oo_channel_unlock(oo_channel *ch)
{
    OO_COVER("channel_unlock");
    oo_plat_semaphore_release(ch->lock);
}

/* A3s.dll 0x234016F0: a channel back to silence after TTSMute, from the
 * engine thread: its text queues' parameters reloaded and cleared, the
 * input refreshed, the unit queue and the synthesiser's positions emptied,
 * its output, the formant synthesiser, the sound effects and their
 * resampler cleared, TTSGetCharSet's characters let go, and the block
 * machine back to mode 1 with nothing pending. OpenOrpheus also ends the
 * synthesiser's utterance (below), which the original does not. */
void oo_channel_reset(oo_channel *ch)
{
    OO_COVER("channel_reset");
    oo_text_queue_load_params(ch->text);
    oo_text_queue_load_params(ch->text2);
    oo_symbol_refresh(ch->input);
    oo_text_queue_clear(ch->text);
    oo_text_queue_clear(ch->text2);
    oo_list_reset(ch->units);
    oo_synth_clear_positions(ch->synth);
    oo_pitch_forget(&ch->synth->pitch); /* OpenOrpheus's own (synth/prosody.h) */
    oo_synth_reload_params(ch->synth);
    oo_channel_clear_output(ch);
    oo_fs_reset(ch->fsynth, ch->synth->flag61AB5);
    oo_sfx_clear(ch->sfx18);
    oo_interp_clear(ch->sfx_interp);
    oo_decim_clear(ch->sfx_decim);
    if (ch->charset) oo_plat_free(ch->charset);
    ch->next_mode = 1;
    ch->active_mode = 1;
    ch->mode = 1;
    ch->charset = NULL;
    ch->queued_flag = 0;
    ch->queued_mark = ch->last_mark;
    ch->synthesizing = 0;
    ch->warmup = 0;
    ch->countdown = 0;
    memset(ch->block, 0, sizeof ch->block);
    ch->block_count = 0;
    ch->capacity = 172;
    /* OpenOrpheus's fix, at the user's word: the synthesiser's utterance is
     * over. The original leaves its state as it was, so a channel muted
     * while it is still synthesising goes on reporting talking
     * (TTSReadStatus, through oo_synth_has_work) until its next utterance
     * ends: only the end of an utterance (the pump) sets 2. The state is
     * read only while blocks are made, and each utterance's start
     * (oo_synth_start) sets it before its first block, so no sample
     * changes. The rest of what the end of an utterance does is left as
     * the original leaves it: `pending`, which the next utterance reads. */
    if (ch->synth->state61B2C != 2) {
        OO_COVER("channel_reset/mid_utterance");
        ch->synth->state61B2C = 2;
    }
}

/* ---- the channel's small methods, for the API ---- */

/* A3s.dll 0x23401A90. The original also returns it. */
void oo_channel_get_method(const oo_channel *ch, int32_t *method)
{
    OO_COVER("channel_get_method");
    *method = ch->audio_method;
}

/* A3s.dll 0x23401A20: four words and the last half-word, field by field. */
void oo_channel_get_format(const oo_channel *ch, oo_wave_format *f)
{
    OO_COVER("channel_get_format");
    f->tag = ch->wave_format.tag;
    f->channels = ch->wave_format.channels;
    f->rate = ch->wave_format.rate;
    f->bytes_per_sec = ch->wave_format.bytes_per_sec;
    f->align = ch->wave_format.align;
    f->bits = ch->wave_format.bits;
    f->extra = ch->wave_format.extra;
}

/* A3s.dll 0x23401A60 */
int32_t oo_channel_check_format(const oo_channel *ch, const oo_wave_format *f)
{
    OO_COVER("channel_check_format");
    if (f->extra != ch->wave_format.extra) return 9;
    return f->tag != 1 ? 9 : 0;
}

/* A3s.dll 0x234015F0 */
int32_t oo_channel_set_status(oo_channel *ch, const int32_t status[2])
{
    OO_COVER("channel_set_status");
    if (!ch->audio_method) return 9;
    ch->device_status[0] &= ~0x10;
    ch->device_status[0] |= status[0] ? 0x10 : 0;
    ch->device_status[2] = status[1];
    return 0;
}

/* The parameters TTSInjectParams takes (A3s.dll 0x23401854): 0 and 1, 8 to
 * 11. */
static const uint8_t k_injected[12] = {1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1};

/* A3s.dll 0x234017E0 */
int32_t oo_channel_inject(oo_channel *ch, uint32_t n, const oo_tts_param *p)
{
    int32_t r = 7;

    OO_COVER("channel_inject");
    if (!n) return 0;
    for (; n; --n, ++p) {
        if ((uint32_t)p->kind < 12 && k_injected[p->kind]) {
            oo_params_apply_array(ch->aux, p, 1);
            r = 0;
        }
    }
    if (!r) oo_params_copy(ch->aux, ch->synth->param_values);
    return r;
}
