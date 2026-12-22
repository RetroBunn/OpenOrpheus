/*
 * lifecycle.h - creating and destroying a channel. Only destroying is
 * decompiled so far. Decompiled from A3s.dll 3.06.
 */
#ifndef OO_ENGINE_LIFECYCLE_H
#define OO_ENGINE_LIFECYCLE_H

#include <stdint.h>

#include "engine/channel.h"
#include "engine/params.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Construct a channel in ch's memory for the output rate: its parameters,
 * sound effects, text objects (not decompiled yet), unit queue,
 * synthesiser, formant synthesiser, the effects' resampler and buffers,
 * its wave format and its lock (taken); then oo_channel_setup. Returns ch.
 * (0x23401F90)
 */
oo_channel *oo_channel_init(oo_channel *ch, int32_t index, int32_t rate);

/* The channel's parameters: names and descriptions from the table, the
 * default values. Returns a. (0x2340D8E0) */
oo_channel_aux *oo_channel_aux_init(oo_channel_aux *a);

/* Set the channel up: status, tone filters, block modes, buffers, the
 * formant synthesiser's reset, the sound effects, the two list
 * parameters' sizes, the synthesiser's parameters and resets; its number
 * becomes `index`, which is returned. (0x23401B90) */
int32_t oo_channel_setup(oo_channel *ch, int32_t index, int32_t rate);

/* Empty the output buffer and its events, and still the tone filters.
 * Returns 0. (0x23406A60) */
int32_t oo_channel_clear_output(oo_channel *ch);

/* Change the audio method: 0 the internal device (its error when it does
 * not open), 1 a callback (9 without one), 2 external; 9 for any other.
 * Leaving method 0 closes the device. (0x23401AA0) */
int32_t oo_channel_set_method(oo_channel *ch, int32_t method, oo_audio_fn callback);

/* Take the channel's lock, waiting up to `ms` milliseconds: 1 when taken.
 * (0x23401B30) */
uint8_t oo_channel_lock(oo_channel *ch, uint32_t ms);

/* Release the channel's lock. (0x23401B50) */
void oo_channel_unlock(oo_channel *ch);

/* A channel back to silence after TTSMute (the engine thread's message
 * 0x801E): its queues, synthesiser and output cleared, the block machine
 * back to mode 1, and (OpenOrpheus's fix) the synthesiser's utterance
 * ended, so that the channel stops talking. A3s.dll 0x234016F0. */
void oo_channel_reset(oo_channel *ch);

/* For the API: the audio method; the wave format; whether a wave format
 * is the channel's (its last half-word the same, PCM): 0, else 9; the
 * device's status (bit 4 of its flags and its mark), 9 when the method is
 * the internal device; the changes TTSInjectParams takes (speed, pitch,
 * volume, balance, bass and treble) into the channel's and the
 * synthesiser's parameters: 0, 7 when there was none, 0 for an empty
 * array. (0x23401A90, 0x23401A20, 0x23401A60, 0x234015F0, 0x234017E0) */
void oo_channel_get_method(const oo_channel *ch, int32_t *method);
void oo_channel_get_format(const oo_channel *ch, oo_wave_format *f);
int32_t oo_channel_check_format(const oo_channel *ch, const oo_wave_format *f);
int32_t oo_channel_set_status(oo_channel *ch, const int32_t status[2]);
int32_t oo_channel_inject(oo_channel *ch, uint32_t n, const oo_tts_param *p);

/*
 * Free everything the channel holds: release its two voice-list entries
 * (under the voice data's lock), close its handle and delete its objects
 * (text input and queues, sound effects and their resampler, the
 * synthesiser and the formant synthesiser, the unit queue, buffers). The
 * channel's own memory is the caller's. (0x23401CE0)
 */
void oo_channel_destroy(oo_channel *ch);

/* The destructor of the object at channel +0x24. (0x2340D600) */
void oo_channel_aux_destroy(oo_channel_aux *a);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_LIFECYCLE_H */
