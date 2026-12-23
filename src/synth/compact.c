/*
 * compact.c - block mode 9: the compact voices, OpenOrpheus's own (see
 * hmm.h). Not the original's: it refuses their files (recording encoding
 * 7), so nothing it can load comes here, and the exact mode is untouched.
 *
 * A compact voice has no recordings: its positions go by time, as a formant
 * voice's do (oo_units_choose is not called, so the units never run out and
 * end a position early), each for its duration by rule, and each block is
 * one pitch period at the engine's pitch (oo_pitch_at, as the formant voices
 * take it) and level (oo_units_level, from the levels the models gave the
 * positions, as the natural voices take theirs). The period's frame is the
 * one its time within the position reaches, between two frames; its
 * response, scaled as a natural voice scales a recorded period (the level
 * over its peak within the period, at most 2.5 times), is added to the
 * responses still ringing from the periods before. Scaling the response, and
 * not the period's sound, changes the level only as each period starts: the
 * earlier periods' ringing goes on at its own.
 */
#include "synth/compact.h"

#include <stddef.h>
#include <string.h>

#include "common/coverage.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "synth/ending.h"
#include "synth/hmm.h"
#include "synth/prosody.h"
#include "synth/synth.h"
#include "synth/units.h"

/* The most a block hands out: the channel takes no more than 172 samples in
 * its first block after a start (oo_channel_emit), and in the exact mode a
 * block it refuses is offered again for ever (the original's voices stall so
 * at low pitches, where half a period passes 172). A longer period is handed
 * out in parts. */
#define MAX_BLOCK 172

static int64_t shift_round(int64_t x, int n)
{
    const int64_t half = (int64_t)1 << (n - 1);
    return x >= 0 ? (x + half) >> n : -((-x + half) >> n);
}

static int64_t clamp64(int64_t x, int64_t lo, int64_t hi) { return x < lo ? lo : x > hi ? hi : x; }

/* the next part of the period being handed out */
static void hand_out(oo_compact_state *st, int16_t *block, int32_t *count)
{
    const int32_t n = st->held_count < MAX_BLOCK ? st->held_count : MAX_BLOCK;
    memcpy(block, st->held + st->held_at, (size_t)n * sizeof block[0]);
    st->held_at += n;
    st->held_count -= n;
    *count = n;
}

void oo_compact_new_utterance(oo_synth *s)
{
    const oo_voice_header *v = s->voice;
    oo_hmm_model m;

    s->compact.utt.voice = NULL;
    /* a compact voice's utterance prepared now, before its first position's
     * timing is taken (oo_synth_start), for the times its positions take */
    if (v && v->encoding == OO_COMPACT_ENCODING && oo_hmm_model_of(v->data, v->data_size, &m)) {
        OO_COVER("compact_new_utterance");
        if (!oo_hmm_prepare(s, &m, &s->compact.utt)) s->compact.utt.voice = NULL;
    }
}

void oo_compact_free(oo_synth *s)
{
    oo_hmm_free(&s->compact.utt);
}

/* The ringing left when a voice stops, brought down to 0 within ENDING_MS
 * (src/synth/ending.h). */
#define ENDING_MS 20

int32_t oo_compact_ending(oo_synth *s, int16_t *out)
{
    oo_compact_state *const st = &s->compact;
    int16_t buf[OO_COMPACT_RESPONSE];
    int32_t n = s->voice->sample_rate * ENDING_MS / 1000, i;

    OO_COVER("compact_ending");
    if (n > OO_COMPACT_RESPONSE) n = OO_COMPACT_RESPONSE;
    for (i = 0; i < n; ++i) buf[i] = (int16_t)(st->acc[i] > 32767 ? 32767 : st->acc[i] < -32768 ? -32768 : st->acc[i]);
    oo_ending_fade(buf, n);
    memset(st->acc, 0, sizeof st->acc);
    st->held_count = 0;
    return oo_resample(s->unit_decim, s->unit_interp, buf, out, n, 0);
}

/* a value of a frame's (with frac bits) in Q(to) */
static int32_t in_bits(int32_t v, int32_t frac, int32_t to)
{
    const int32_t sh = to - frac;
    return (int32_t)clamp64(sh >= 0 ? (int64_t)v * ((int64_t)1 << sh) : shift_round(v, -sh), -((int64_t)1 << 30),
                            (int64_t)1 << 30);
}

void oo_compact_block(oo_synth *s, int16_t *block, int32_t *count, uint8_t first)
{
    const oo_voice_header *v = s->voice;
    oo_compact_state *const st = &s->compact;
    oo_compact_utterance *const u = &st->utt;
    int16_t buf[OO_COMPACT_MAX_PERIOD];
    oo_hmm_model m;
    int32_t pitch, n, i, k;

    OO_COVER("compact_block");
    memset(block, 0, OO_OUT_CAPACITY * sizeof block[0]);
    if (first) st->held_count = 0;
    if (st->held_count > 0) {
        OO_COVER("compact_block/held");
        hand_out(st, block, count);
        return;
    }
    if (!oo_hmm_model_of(v->data, v->data_size, &m)) {
        *count = 0;
        return;
    }
    if (u->voice != v && !oo_hmm_prepare(s, &m, u)) OO_COVER("compact_block/no_memory");
    if (first) {
        OO_COVER("compact_block/first");
        memset(st->acc, 0, sizeof st->acc);
    }
    /* the pitch, as a formant voice takes it, and the level */
    memcpy(s->unit_params, oo_global_default_params(), sizeof s->unit_params);
    pitch = oo_pitch_at(&s->pitch, oo_div_round(s->time_a, 1000), s->contour, s->f61AB0, s->f61AA8, s->params);
    s->unit_params[OO_UP_PITCH] = (int16_t)pitch;
    s->period_us = pitch <= 32 ? 10000 : oo_add32(oo_half_abs(pitch), 1000000) / pitch;
    oo_units_level(s);
    /* one pitch period at the voice's rate */
    n = pitch > 0 ? oo_add32(v->sample_rate, pitch >> 1) / pitch : 0;
    if (n > OO_COMPACT_MAX_PERIOD) n = OO_COMPACT_MAX_PERIOD;
    if (n <= 0) {
        *count = 0;
        return;
    }
    k = s->pos;
    if (u->voice == v && k >= 0 && k < u->positions && u->count[k] > 0) {
        const int32_t width = m.dm + m.db, nf = u->count[k];
        int32_t mc[OO_HMM_MAX_DM], band[OO_HMM_MAX_BANDS], resp[OO_HMM_FFT], j, peak = 0, voicing = 0, gain;
        /* the frame the time within the position reaches (256ths), between two */
        const int64_t at = u->dur_us[k] > 0
                               ? clamp64((int64_t)(s->time_b < 0 ? 0 : s->time_b) * nf * 256 / u->dur_us[k], 0,
                                         (int64_t)(nf - 1) * 256)
                               : 0;
        const int32_t f0 = (int32_t)(at >> 8), w = (int32_t)(at & 255), f1 = f0 + 1 < nf ? f0 + 1 : f0;
        const int16_t *const a = u->frames + (ptrdiff_t)(u->first[k] + f0) * width;
        const int16_t *const b = u->frames + (ptrdiff_t)(u->first[k] + f1) * width;
        OO_COVER("compact_block/period");
        for (j = 0; j < width; ++j) {
            const int32_t x = (int32_t)shift_round((int64_t)a[j] * (256 - w) + (int64_t)b[j] * w, 8);
            const int32_t frac = (int32_t)(j < m.dm ? m.frac_m[2 * j] | m.frac_m[2 * j + 1] << 8
                                                    : m.frac_b[2 * (j - m.dm)] | m.frac_b[2 * (j - m.dm) + 1] << 8);
            if (j < m.dm) mc[j] = in_bits(x, frac, 24);
            else if (j < width - 1) band[j - m.dm] = in_bits(x, frac, 8);
            else voicing = in_bits(x, frac, 8); /* 256 voiced */
        }
        oo_hmm_response(&m, mc, band, voicing > 128, n, v->sample_rate, &st->seed, resp);
        for (i = 0; i < n && i < OO_HMM_FFT; ++i) {
            const int32_t x = resp[i] < 0 ? -resp[i] : resp[i];
            if (x > peak) peak = x;
        }
        /* as a recorded period is scaled, the level over the peak, at most
         * 2.5 times (Q16), the model's share of it in dB (hmm.h) */
        gain = peak > 0 ? (int32_t)clamp64((int64_t)s->level * 65536 / peak, 0, 163840) : 65536;
        if ((m.level < 256 || m.gain_db != 0) && gain > 0) {
            /* in log2 (Q16): the share of the gain, and the voice's own (dB
             * times log2(10) / 20) */
            int32_t ex;
            const int32_t y = (int32_t)(shift_round((int64_t)oo_hmm_log2((uint32_t)gain) * m.level, 8) +
                                        shift_round((int64_t)m.gain_db * 10885, 8));
            const uint32_t g30 = oo_hmm_exp2(y, &ex); /* 2^y: g30 2^(ex - 30) */
            gain = (int32_t)clamp64(ex >= 14 ? (int64_t)g30 << (ex - 14 > 16 ? 16 : ex - 14) : shift_round(g30, 14 - ex),
                                    0, 4 * 65536);
        }
        for (i = 0; i < OO_HMM_FFT; ++i)
            st->acc[i] = (int32_t)clamp64(st->acc[i] + shift_round((int64_t)resp[i] * gain, 16), -((int64_t)1 << 30),
                                          (int64_t)1 << 30);
    } else {
        OO_COVER("compact_block/no_frames");
    }
    for (i = 0; i < n; ++i) {
        const int32_t x = i < OO_COMPACT_RESPONSE ? st->acc[i] : 0;
        buf[i] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
    }
    /* the ringing left for the periods after */
    if (n >= OO_COMPACT_RESPONSE) {
        memset(st->acc, 0, sizeof st->acc);
    } else {
        memmove(st->acc, st->acc + n, sizeof st->acc[0] * (size_t)(OO_COMPACT_RESPONSE - n));
        memset(st->acc + OO_COMPACT_RESPONSE - n, 0, sizeof st->acc[0] * (size_t)n);
    }
    n = oo_resample(s->unit_decim, s->unit_interp, buf, st->held, n, 0);
    st->held_count = n;
    st->held_at = 0;
    hand_out(st, block, count);
}
