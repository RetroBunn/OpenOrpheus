/*
 * sfx.h - the sound-effect source: a queue of effects, each a run of
 * 16-bit samples at 11025 Hz, played one after the other. Phrase pauses
 * are queued here too, as silence. Decompiled from A3s.dll 3.06.
 */
#ifndef OO_ENGINE_SFX_H
#define OO_ENGINE_SFX_H

#include <stdint.h>

#include "audio/biquad.h"
#include "common/buffer.h"

#ifdef __cplusplus
extern "C" {
#endif

/* PARTIAL: the fields used so far, at the original offsets. */
typedef struct oo_sfx_source {
    int16_t effects;         /* +0x00  effects there are (samples[], lengths[]) */
    int16_t count;           /* +0x02  effects in the queue */
    int32_t pos;             /* +0x04  samples of the head effect already played; 0 between effects */
    oo_buffer *samples_buf;  /* +0x08  holds samples[] */
    oo_buffer *lengths_buf;  /* +0x0C  holds lengths[] */
    const int16_t **samples; /* +0x10  samples of each effect, by number */
    const int32_t *lengths;  /* +0x14  length of each effect in samples, by number */
    oo_buffer *queue_buf;    /* +0x18  holds the queue */
    int16_t *queue;          /* +0x1C  effect numbers, head first: the buffer's data */
} oo_sfx_source;

/*
 * The next samples of the head effect: up to `max`, or the rest of the
 * effect, which then leaves the queue. Sets *got; returns NULL (and
 * *got = 0) when the queue is empty. (0x23417690)
 */
const int16_t *oo_sfx_next(oo_sfx_source *sfx, int32_t *got, int32_t max);

/* Empty the queue, keeping room for 10 effects. (0x23417670) */
void oo_sfx_clear(oo_sfx_source *sfx);

/* Effect `n` onto the end of the queue; 0, and nothing queued, when there
 * is no such effect. (0x234175C0) */
uint8_t oo_sfx_queue(oo_sfx_source *sfx, int16_t n);

/*
 * The object behind channel->sfx (0x2A0 bytes on x86): the source and the
 * effects it plays. Effect 0 is 110 samples of silence, effect 1 a beep
 * made by five resonators; then come the files beep01.wav to beep99.wav in
 * the engine's SFX folder (mono 16-bit PCM at 11025 Hz), mapped into
 * memory, up to the first missing one.
 */
typedef struct oo_effects {
    oo_sfx_source source;    /* +0x000 */
    oo_buffer *files_buf;    /* +0x020  holds files[] */
    oo_buffer *maps_buf;     /* +0x024  holds maps[] */
    oo_buffer *views_buf;    /* +0x028  holds views[] */
    void **files;            /* +0x02C  each effect's file handle; NULL for the built-in ones */
    void **maps;             /* +0x030  its mapping */
    const void **views;      /* +0x034  its view */
    oo_biquad filters[5];    /* +0x038  the resonators that make the beep */
    oo_buffer *beep_buf;     /* +0x290 */
    int16_t *beep;           /* +0x294  effect 1: 2205 samples */
    oo_buffer *silence_buf;  /* +0x298 */
    int16_t *silence;        /* +0x29C  effect 0: 110 samples */
} oo_effects;

/* Construct the object in e's memory: the source's buffers and its own,
 * each with room for 10 effects. Its filters' constructor builds a filter
 * on its own stack and leaves them as they are. Returns e. (0x23408310;
 * the source's constructor is 0x234174B0) */
oo_effects *oo_effects_init(oo_effects *e);

/* Make the effects: the silence, the beep, then the SFX folder's files.
 * Returns the number of effects. (0x234089C0) */
int16_t oo_effects_setup(oo_effects *e);

/* Unmap and close every effect's file and forget all the effects, keeping
 * room for 10. (0x234081A0, from TTSClose) */
void oo_effects_unload(oo_effects *e);

/* Free the source's buffers and clear it. (0x23417710) */
void oo_sfx_destroy(oo_sfx_source *sfx);

/* Free the object's buffers, then oo_sfx_destroy. The original clears
 * beep and silence, not the buffer pointers next to them; its filters'
 * destructors do nothing. (0x234084C0) */
void oo_effects_destroy(oo_effects *e);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_SFX_H */
