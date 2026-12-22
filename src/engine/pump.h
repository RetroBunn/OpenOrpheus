/*
 * pump.h - the per-tick work of a channel: feed text on, synthesise blocks
 * until the output buffer is full, deliver it, and update the status that
 * TTSReadStatus reports. Decompiled from A3s.dll 3.06.
 */
#ifndef OO_ENGINE_PUMP_H
#define OO_ENGINE_PUMP_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One tick of the engine thread for this channel. (0x23401F60) */
int oo_channel_tick(oo_channel *ch, int32_t volume_scale);

/* Start the next utterance if idle, then synthesise, filter and emit blocks
 * until the output buffer is full. Returns 1 while an utterance is being
 * synthesised. (0x23407730) */
int oo_channel_pump(oo_channel *ch);

/* Recompute busy / talking / last mark. Returns the Talking flag. (0x23401630) */
int oo_channel_update_status(oo_channel *ch);

/* Empty the synthesis block. (0x234015C0) */
void oo_channel_clear_block(oo_channel *ch);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_PUMP_H */
