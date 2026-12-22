/*
 * output.c - volume, index marks and delivery of output buffers.
 * See output.h. Decompiled from A3s.dll 3.06.
 */
#include "engine/output.h"

#include <stdio.h>
#include <string.h>

#include "common/coverage.h"
#include "common/intops.h"
#include "engine/device.h"
#include "engine/doubled.h"
#include "platform.h"

/* An utterance's first block must fit in 172 samples, and the limit grows to
 * 1379 only once a block is taken. The first block is half a pitch period, so
 * with a pitch below 64 Hz (at 22050 Hz) it is longer, and the original refuses
 * it every tick: the channel talks for ever, and nothing is heard. OpenOrpheus
 * takes into an empty buffer any block it can hold, except where its synthesis
 * is to be the original's (oo_plat_exact_synthesis). */
static int takes_long_block(const oo_channel *ch, int32_t n)
{
    if (ch->out_count != 0 || n > OO_OUT_CAPACITY || oo_plat_exact_synthesis()) return 0;
    OO_COVER("channel_emit/long");
    return 1;
}

/* A3s.dll 0x23406AA0 */
int oo_channel_emit(oo_channel *ch, const int16_t *in, int32_t n)
{
    OO_COVER("channel_emit");
    /* parameter 8 is Volume (percent); compared unsigned below, as the original does */
    int32_t vol = oo_imul32(ch->synth->params[8], ch->volume_scale) / 100;
    int32_t i;

    if ((n > ch->capacity || oo_add32(ch->out_count, n) > ch->capacity) && !takes_long_block(ch, n)) return 0;
    if (oo_add32(ch->pending_count, ch->mark_count) > OO_MAX_MARKS) return 0;

    /* attach the pending events at the current position */
    for (i = 0; i < ch->pending_count; ++i) {
        int32_t m = ch->mark_count;
        ch->marks[m].type = ch->pending_marks[i].type;
        ch->device_marks[m].type = ch->marks[m].type;
        ch->marks[m].value = ch->pending_marks[i].value;
        ch->device_marks[m].value = ch->marks[m].value;
        ch->marks[m].pos = ch->out_count;
        ch->device_marks[m].pos = ch->marks[m].pos;
        if (ch->device_marks[m].type == 2) {
            ch->queued_flag = 0;
            ch->queued_mark = ch->last_mark;
        }
        ch->mark_count = m + 1;
    }
    ch->pending_count = 0;
    ch->capacity = 1379;

    if ((uint32_t)vol == 0) {
        for (; n; --n) ch->out[ch->out_count++] = 0;
    } else if (vol == 25) {
        for (; n; --n) ch->out[ch->out_count++] = (int16_t)oo_sar32(*in++, 2);
    } else if (vol == 50) {
        for (; n; --n) ch->out[ch->out_count++] = (int16_t)oo_sar32(*in++, 1);
    } else if (vol == 100) {
        for (; n; --n) ch->out[ch->out_count++] = *in++;
    } else {
        /* every other value, including negative ones (unsigned > 100) */
        for (; n; --n) {
            int32_t v = oo_imul32(*in++, vol) / 100;
            if (v <= -32768)
                v = -32768;
            else if (v >= 32767)
                v = 32767;
            ch->out[ch->out_count++] = (int16_t)v;
        }
    }
    return 1;
}

static int taken(oo_channel *ch)
{
    ch->out_count = 0;
    ch->mark_count = 0;
    return 1;
}

/* The output buffer at 44100 Hz (src/engine/doubled.h): oo_channel_flush's
 * delivery, the samples doubled and the events' places with them. -1 when
 * there is no room for the doubling, which then is not done. */
static int flush_doubled(oo_channel *ch)
{
    int16_t *out;
    oo_mark *marks;
    oo_device_mark *device_marks;
    int32_t count;
    uint32_t r;

    if (!oo_channel_doubled(ch, &out, &count, &marks, &device_marks)) return -1;
    OO_COVER("channel_flush/doubled");
    if (ch->audio_method == 0) {
        r = (uint32_t)oo_plat_device_write(out, count, device_marks, ch->mark_count);
    } else {
        if (ch->t_first_audio == 0) {
            char msg[64];
            ch->t_first_audio = oo_plat_ticks();
            snprintf(msg, sizeof msg, "Time to first Audio=%d (ms)\r\n", (int)(ch->t_first_audio - ch->t_start));
            oo_plat_debug(msg);
        }
        r = ch->callback ? ch->callback((uint32_t)ch->index, out, (uint32_t)count, marks, (uint32_t)ch->mark_count) : 0;
    }
    if (r) return 0;
    oo_channel_doubled_taken(ch);
    return taken(ch);
}

/* A3s.dll 0x23406E20. At OpenOrpheus's 44100 Hz the callback's and the
 * device's buffers are doubled (flush_doubled); a client that fetches the
 * buffer itself (an external method) gets it at 22050 Hz. */
int oo_channel_flush(oo_channel *ch)
{
    OO_COVER("channel_flush");
    uint32_t r;

    if (ch->out_count == 0 && ch->mark_count == 0) return 1;
    if (oo_output_factor() == 2 && (ch->audio_method == 0 || ch->audio_method == 1)) {
        const int done = flush_doubled(ch);
        if (done >= 0) return done;
    }
    switch (ch->audio_method) {
    case 0:
        r = (uint32_t)oo_plat_device_write(ch->out, ch->out_count, ch->device_marks, ch->mark_count);
        break;
    case 1:
        if (ch->t_first_audio == 0) {
            char msg[64];
            ch->t_first_audio = oo_plat_ticks();
            snprintf(msg, sizeof msg, "Time to first Audio=%d (ms)\r\n", (int)(ch->t_first_audio - ch->t_start));
            oo_plat_debug(msg);
        }
        if (!ch->callback) return taken(ch);
        r = ch->callback((uint32_t)ch->index, ch->out, (uint32_t)ch->out_count, ch->marks, (uint32_t)ch->mark_count);
        break;
    case 128:
        return taken(ch);
    default:
        return 0; /* external method: the client fetches the buffer itself */
    }
    return r ? 0 : taken(ch);
}

/* A3s.dll 0x23406DF0 */
int oo_channel_more_pending(const oo_channel *ch)
{
    OO_COVER("channel_more_pending");
    return ch->text->pending != 0 || ch->units->busy != 0 || ch->synth->pending > 0;
}

/* A3s.dll 0x23407170 */
int oo_channel_deliver(oo_channel *ch)
{
    OO_COVER("channel_deliver");
    uint8_t mixer_state = 0;
    int r;

    if (oo_mixer_query(ch->index, &mixer_state) == 19 || ch->index != 0) ch->use_mixer = 0;
    if (!ch->use_mixer) {
        r = oo_channel_flush(ch);
        ch->device_state = 0;
        return r;
    }

    switch (ch->device_state) {
    case 0: /* idle: start playing when there is something to play */
        if (ch->out_count > 0 || ch->mark_count > 0) {
            r = oo_channel_flush(ch);
            ch->device_state = 1;
            return r;
        }
        return 1;
    case 1: { /* playing */
        uint32_t pad_ms, pad;
        if (ch->out_count > 0 || ch->mark_count > 0) return oo_channel_flush(ch);
        pad_ms = oo_channel_more_pending(ch) ? 0 : 250;
        if (pad_ms == 0) {
            ch->device_state = 0;
            return 1;
        }
        if (ch->device_hold) return 0;
        /* speech has stopped: push 250 ms of silence through the device */
        memset(ch->out, 0, sizeof ch->out);
        pad = (uint32_t)oo_imul32(ch->synth->rate, (int32_t)pad_ms) / 1000;
        if (pad >= OO_OUT_CAPACITY) pad = OO_OUT_CAPACITY;
        ch->out_count = (int32_t)pad;
        oo_channel_flush(ch);
        ch->device_state = 2;
        ch->padded = 1;
        return 1;
    }
    case 2: /* padded */
        if (ch->text->pending != 0 || ch->units->busy != 0 || ch->synth->pending > 0) {
            if (ch->index == 0) oo_device_reset();
            oo_mixer_stop(ch->index);
            ch->device_state = 0;
            return 0;
        }
        if (!ch->padded) ch->device_state = 0;
        return 0;
    default:
        return 0;
    }
}
