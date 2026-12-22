/*
 * doubled.c - OpenOrpheus's own 44100 Hz output. See doubled.h.
 */
#include "engine/doubled.h"

#include <string.h>

#include "audio/upsample.h"
#include "common/coverage.h"
#include "engine/pending.h"
#include "platform.h"

enum { DOUBLED_RATE = 44100, CHANNELS = 32 /* TTSOpen's channels */ };

int32_t oo_engine_rate(void)
{
    const int32_t rate = oo_global_rate();
    return rate == DOUBLED_RATE ? rate / 2 : rate;
}

int32_t oo_output_factor(void)
{
    return oo_global_rate() == DOUBLED_RATE ? 2 : 1;
}

/* A channel's buffer at twice its rate, made the first time it delivers at
 * 44100 Hz. The channel's own object is the original's, so it lives here. */
typedef struct doubled {
    oo_up2 up;
    int32_t done;  /* the channel's samples doubled so far */
    int32_t count; /* the samples made from them */
    int16_t out[2 * OO_OUT_CAPACITY];
    oo_mark marks[OO_MAX_MARKS];
    oo_device_mark device_marks[OO_MAX_MARKS];
} doubled;

static doubled *g_doubled[CHANNELS];

static doubled *existing(const oo_channel *ch)
{
    return ch && ch->index >= 0 && ch->index < CHANNELS ? g_doubled[ch->index] : NULL;
}

int oo_channel_doubled(const oo_channel *ch, int16_t **out, int32_t *count, oo_mark **marks,
                       oo_device_mark **device_marks)
{
    doubled *d = existing(ch);
    int32_t i;

    if (!d) {
        void *p;
        if (!ch || ch->index < 0 || ch->index >= CHANNELS) return 0;
        p = oo_plat_new((uint32_t)sizeof(doubled));
        if (!p) return 0;
        OO_COVER("channel_doubled/made");
        memset(p, 0, sizeof(doubled));
        d = g_doubled[ch->index] = (doubled *)p;
    }
    if (ch->out_count < d->done) { /* the buffer was emptied elsewhere */
        d->done = 0;
        d->count = 0;
    }
    oo_up2_run(&d->up, &ch->out[d->done], ch->out_count - d->done, &d->out[d->count]);
    d->count += 2 * (ch->out_count - d->done);
    d->done = ch->out_count;
    for (i = 0; i < ch->mark_count && i < OO_MAX_MARKS; ++i) {
        d->marks[i] = ch->marks[i];
        d->marks[i].pos = 2 * ch->marks[i].pos;
        d->device_marks[i] = ch->device_marks[i];
        d->device_marks[i].pos = 2 * ch->device_marks[i].pos;
    }
    *out = d->out;
    *count = d->count;
    *marks = d->marks;
    *device_marks = d->device_marks;
    return 1;
}

void oo_channel_doubled_taken(const oo_channel *ch)
{
    doubled *d = existing(ch);
    if (!d) return;
    d->done = 0;
    d->count = 0;
}

void oo_channel_doubled_clear(const oo_channel *ch)
{
    doubled *d = existing(ch);
    if (!d) return;
    d->done = 0;
    d->count = 0;
    oo_up2_reset(&d->up);
}

void oo_channel_doubled_free(const oo_channel *ch)
{
    doubled *d = existing(ch);
    if (!d) return;
    oo_plat_free(d);
    g_doubled[ch->index] = NULL;
}
