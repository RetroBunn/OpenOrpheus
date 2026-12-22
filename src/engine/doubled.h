/*
 * doubled.h - OpenOrpheus's own 44100 Hz output (the user's choice), which the
 * original cannot make. The engine synthesises at 22050 Hz, as at that rate,
 * and each output buffer is doubled as it is delivered to the callback or the
 * device (src/engine/output.c). Synthesised at 44100 Hz the voices have
 * nothing above 11 kHz (the formant voices 57 dB down, the natural ones are
 * 22050 Hz recordings), and the formant voices' blocks, one and a half pitch
 * periods and more, outgrow the channel's buffers at the lowest pitches.
 */
#ifndef OO_ENGINE_DOUBLED_H
#define OO_ENGINE_DOUBLED_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The rate the engine synthesises at: the settings', but 22050 for 44100. */
int32_t oo_engine_rate(void);

/* The factor its output is doubled by: 2 at 44100 Hz, else 1. */
int32_t oo_output_factor(void);

/* The channel's output buffer doubled, with its events at their places: what
 * was not doubled yet is, and what is already doubled is kept, since a buffer
 * the callback or the device refuses is offered again, perhaps with more
 * after it. 0 when there is no room for it. */
int oo_channel_doubled(const oo_channel *ch, int16_t **out, int32_t *count, oo_mark **marks,
                       oo_device_mark **device_marks);

/* The doubled buffer taken: the next starts empty. */
void oo_channel_doubled_taken(const oo_channel *ch);

/* The doubling begun again (at a mute or reset), and let go of (the channel closed). */
void oo_channel_doubled_clear(const oo_channel *ch);
void oo_channel_doubled_free(const oo_channel *ch);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_DOUBLED_H */
