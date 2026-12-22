/*
 * lunt.h - which recorded segments speak an utterance's positions: the
 * voice's LUNT rules, matched against the positions' phonemes and classes
 * as the text half's rules are against symbols. Decompiled from A3s.dll
 * 3.06.
 */
#ifndef OO_SYNTH_LUNT_H
#define OO_SYNTH_LUNT_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The LUNT rule for the position p: from the index of two keys (p's
 * phoneme and the next one's) first, then from that of one. On a match,
 * found[0] is the rule's value (0xFFFF without one) and found[1] the
 * positions it covers; with none, 0xFFFF and 1. Returns 1 for a match, 0
 * for none, or what else a rule's test gave. (0x23421010, __cdecl) */
int16_t oo_lunt_find(const oo_voice_header *v, oo_position *p, int16_t found[2]);

/* Each position's join parameters (+0x88 to +0x9F) from the segments its
 * LUNT rule names (through the voice's LCND and UHDR tables), or the
 * defaults when it has none. (0x23413920) */
void oo_synth_choose_segments(oo_synth *s);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_LUNT_H */
