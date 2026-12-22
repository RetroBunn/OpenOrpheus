/*
 * output.h - the end of the pipeline: volume, index marks, and delivery of
 * each output buffer to the client callback or the audio device.
 * Decompiled from A3s.dll 3.06.
 */
#ifndef OO_ENGINE_OUTPUT_H
#define OO_ENGINE_OUTPUT_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Append a block of n samples to the output buffer, scaled by the volume,
 * and attach the pending events to it. Returns 0 (and does nothing) when
 * the block does not fit. (0x23406AA0) */
int oo_channel_emit(oo_channel *ch, const int16_t *in, int32_t n);

/* Hand the output buffer to the callback or the device. Returns 1 when it
 * was taken (the buffer is then empty), 0 when it must be retried. (0x23406E20) */
int oo_channel_flush(oo_channel *ch);

/* Deliver the output buffer: straight through for channels that do not own
 * the wave-out mixer; for the one that does, with 250 ms of silence padding
 * when speech stops. (0x23407170) */
int oo_channel_deliver(oo_channel *ch);

/* 1 while text, units or samples remain to be processed. (0x23406DF0) */
int oo_channel_more_pending(const oo_channel *ch);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_OUTPUT_H */
