/*
 * utterance.h - an utterance's words on their way into positions: the
 * slots read a phoneme at a time with their events (the parameter changes,
 * pauses and sounds queued with the text, a change of voice, index marks
 * and balance), each word's place and stress, and its phonemes' units from
 * the voice's SPKR. Decompiled from A3s.dll 3.06.
 *
 * The slots hold the utterance's symbols (oo_synth_next_utterance); the
 * cursors phon, phon_prev and phon_next follow its phonemes, and word,
 * word_prev and word_next the first slots of its words (a word starts at a
 * slot flagged 0x5000).
 */
#ifndef OO_SYNTH_UTTERANCE_H
#define OO_SYNTH_UTTERANCE_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A slot's events, once: its parameter changes (taken from the
 * synthesiser's list: a pause queues a silence for each 10 ms, a sound its
 * effect), a change of voice (flag 0x10, with oo_fs_reset of unit_synth),
 * and an index mark (0x20) or a balance change (0x40) for the next
 * position. 1 when it had changes. (0x234142A0) */
uint8_t oo_synth_slot_events(oo_synth *s, oo_synth_slot *slot, void *unit_synth);

/* A pause at position p: a blank position (its pointer at +0x7C kept),
 * and a silence queued for each 10 ms of it, rounded. Nothing for less
 * than 0 ms. (0x23413010) */
void oo_synth_pause(oo_synth *s, oo_position *p, int32_t ms);

/* The same shortened by how the utterance ends: half of it for ending 3,
 * 10 ms for ending 5. Whether there was a pause. (0x23413160) */
uint8_t oo_synth_pause_for_ending(oo_synth *s, oo_position *p, int32_t ms);

/* Past the slots flagged 0xB000 at the phoneme cursor (pauses and
 * boundaries), their events taken; then the word cursors on the next word.
 * How many of them had a slot after them. (0x23414F70) */
int16_t oo_synth_skip_slots(oo_synth *s, void *unit_synth);

/* The next word into s->parts[0]: its place and stress, its phonemes'
 * units and their durations, its contour, all at the speech rate; then the
 * word cursors on the next word. (0x23414740) */
void oo_synth_read_word(oo_synth *s, void *unit_synth);

/* An utterance's positions from its slots, as it starts: a boundary and a
 * pause first, then for each word (oo_synth_read_word) a position for each
 * phoneme with its units and their durations, the word's contour, and
 * pause positions for the silences and sounds queued, a pause slot after
 * it (parameter 5 in ms) and the end of the utterance (parameter 6); the
 * channel's parameters kept with the positions where they change. Then
 * each position's pitch, and a pause and a boundary after the last.
 * (0x23415050) */
void oo_synth_build_positions(oo_synth *s, void *unit_synth);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_UTTERANCE_H */
