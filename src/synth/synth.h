/*
 * synth.h - the synthesiser object (channel +0x38, struct oo_synth in
 * src/engine/channel.h): what frees it and its parts. Decompiled from
 * A3s.dll 3.06.
 *
 * The objects are allocated with operator new; the original frees them,
 * and everything they hold, with the runtime's free (src/platform.h).
 */
#ifndef OO_SYNTH_SYNTH_H
#define OO_SYNTH_SYNTH_H

#include <stdint.h>

#include "engine/channel.h"
#include "engine/params.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Construct the synthesiser in s's memory: its records, pitch table,
 * contours, decoder, tracks, list, helpers, resampler and histories, its
 * parameters from the channel's block `aux`, then its resets, its voice
 * (from the language and voice parameters; `voice_slot` is where the
 * channel keeps its entry in the voice list) and its two filters for
 * `rate`. Returns s. (0x234147D0)
 */
oo_synth *oo_synth_init(oo_synth *s, oo_channel_aux *aux, int32_t *voice_slot, struct oo_sfx_source *sfx,
                        int32_t rate);

/* Take the channel's parameter values again and reset the list.
 * (0x23412BB0) */
void oo_synth_reload_params(oo_synth *s);

/* The unit decoder set up for an encoding (1 PCM, 2 G.722, 3 and 4 the
 * parametric ones no voice file has) at an output rate; a3 to a5 are the
 * parametric encodings' sizes. A3s.dll 0x23409260. */
void oo_decoder_setup(oo_decoder *d, int32_t encoding, int32_t a3, int32_t a4, int32_t a5, int32_t rate);

/* The synthesiser's histories (block modes 2 to 7): push a value and get
 * the oldest back, which makes it lag by the history's length (3); with no
 * history, the value itself. A3s.dll 0x2340F930 (ints) and 0x2340F990 (15
 * parameters, into out, which it returns). */
int32_t oo_history_push_int(oo_history *h, int32_t v);
int16_t *oo_history_push_params(oo_history *h, int16_t out[15], const int16_t in[15]);

/* A slot's starting values. Returns r. (0x23417DD0) */
oo_synth_slot *oo_synth_slot_init(oo_synth_slot *r);

/* The next utterance from the unit queue into the slots, which are
 * symbols: a boundary, a blank, then the symbols up to one that ends an
 * utterance (its flag 0x4000) or a limit (476 symbols for one marked
 * 0xC000, 492 for one marked 0x1000, 499 in all, or one with its 0x10 mark
 * after the first), a newline after them unless one ended it, then a blank
 * and a boundary. A boundary in the queue is taken and stops it. The
 * synthesiser and its positions are reset first, and in the exact mode the
 * pitch's state (oo_pitch_next); its question and ending come from the last
 * symbol. 1 when it took a symbol. (0x23412E00) */
uint8_t oo_synth_next_utterance(oo_synth *s, oo_unit_queue *units);

/* For a voice that speaks a phoneme in two positions (flag 0x100): the
 * utterance's positions, staged, taken again two to a phoneme, the
 * duration shared between the two. (0x23413B00) */
void oo_synth_split_positions(oo_synth *s);

/* Each position's level, 10^(peak / k) * 200 for its loudest unit (k is
 * 100 / (log10 16384 - log10 200)), and where that unit starts, scaled to
 * the position's duration; 200 and 0 for a pause. (0x2340DB80, which
 * 0x2340DE30 jumps to) */
void oo_synth_levels(oo_synth *s);

/* Start a helper afresh: its buffers' 20 values and its fields. Returns 1.
 * (0x23410D40) */
int32_t oo_synth_part_reset(oo_synth_part *p);

/* A position as one of the original's three templates: with code and
 * flags 0 (A3s.dll 0x23444810), a boundary (0xE7FF, 0; 0x234448E0) or a
 * pause (32, 0x8000; 0x234449B0); the first two words are the code. Its
 * pointer at +0x7C cleared. */
void oo_position_from_template(oo_position *p, uint16_t code, uint16_t flags);

/* Clear the synthesiser's timing and unit state; the contour becomes the
 * first. Returns 0. (0x23412C30) */
int32_t oo_synth_reset(oo_synth *s);

/* Every position from the template, its arrays cleared. Returns s.
 * (0x23412D50) */
oo_synth *oo_synth_reset_positions(oo_synth *s);

/* An array of parameter changes queued as (kind, value) in the
 * synthesiser's list, if it has one. Returns 1. (0x23412BE0) */
uint8_t oo_synth_queue_changes(oo_synth *s, const oo_tts_param *p, uint32_t count);

/* Take the voice for a language and voice index (through the voice list,
 * not decompiled yet): its header, language data and settings; with the
 * flags, its pitch (parameter 1) and prosody scale (parameter 17). Natural
 * voices (PCM, G.722) get a new unit cache and the decoder set up; the
 * zero at 0 Hz is designed for the voice's rate. (0x23413310) */
void oo_synth_set_voice(oo_synth *s, int32_t language, int32_t voice, uint8_t set_pitch, uint8_t set_scale);

/* Free what every position holds (positions[].mem7C). Run when an
 * utterance ends, and by oo_synth_destroy. (0x23412B70) */
void oo_synth_clear_positions(oo_synth *s);

/* Free the synthesiser's parts. Its own memory is the caller's. (0x23414DA0) */
void oo_synth_destroy(oo_synth *s);

/* Free one of the two helpers' buffers (not the pointers to them); data38
 * becomes 0. (0x23411CA0) */
void oo_synth_part_destroy(oo_synth_part *p);

/* Free every cache entry's memory and the entries; clear the cache.
 * (0x2340B410) */
void oo_unit_cache_destroy(oo_unit_cache *c);

/* The decoder's destructor: oo_decoder_free, then its two parts.
 * (0x234095A0) */
void oo_decoder_destroy(oo_decoder *d);

/* Free the decoder's tables and arrays and clear its counts.
 * (0x234090F0) */
void oo_decoder_free(oo_decoder *d);

/* 1 while the synthesiser has work in hand: its utterance has not ended
 * (its state is not 2). (0x2340E070) */
int32_t oo_synth_has_work(const oo_synth *s);

/* A decoder part's gain. (0x2340C710) */
void oo_dec_aux_set_x(oo_dec_aux *a, double x);

/* A decoder part's state, n + 1 zeros. (0x2340C690) */
void oo_dec_aux_zero(oo_dec_aux *a);

/* Free a decoder part's three arrays and clear it. (0x2340C630, also
 * reached through the jump at 0x2340C9D0) */
void oo_dec_aux_destroy(oo_dec_aux *a);

/* Free the store's part and its memory. (0x23416AD0) */
void oo_dec_store_destroy(oo_dec_store *st);

/* Free a table1 entry's arrays when its count is above 0. (0x23421F30) */
void oo_dec_entry_destroy(oo_dec_entry *e);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_SYNTH_H */
