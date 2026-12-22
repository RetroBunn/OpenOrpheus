/*
 * params.h - the parameter values: the defaults and the channel's block
 * (struct oo_channel_aux in src/engine/channel.h). The numbers are in
 * docs/api.md. Decompiled from A3s.dll 3.06.
 */
#ifndef OO_ENGINE_PARAMS_H
#define OO_ENGINE_PARAMS_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A parameter change in the API's arrays (TTSPARAM, 16 bytes): where in
 * the text, where in the phonemes, which parameter (docs/api.md) and its
 * value. */
typedef struct oo_tts_param {
    uint32_t text_index; /* +0x0 */
    uint32_t phon_index; /* +0x4 */
    int32_t kind;        /* +0x8 */
    int32_t value;       /* +0xC */
} oo_tts_param;

/* The 20 default values (A3s.dll 0x23451128): speed 100, pitch 100,
 * pause 10, phrase pause 250, volume 100, exceptions and anomalies on,
 * prosody scale 50, 100 for parameter 18. (0x2340D610; __stdcall, the
 * original's `this` is not used) */
void oo_params_defaults(int32_t *params);

/* Copy the channel's 20 values. (0x2340D640) */
void oo_params_copy(const oo_channel_aux *aux, int32_t *params);

/* Set parameter k (below 20) to a value, kept within its limits (the
 * channel's descriptions); parameter 12, the language, only when the
 * value is within them, and 14 as it is. 0 for k of 20 and up.
 * (0x2340D6F0) */
uint8_t oo_params_set(const oo_channel_aux *aux, int32_t *params, int32_t k, int32_t value);

/* The parameter changes queued in a list as (k, value) pairs: one, or all
 * of them. (0x2340D850, __cdecl) */
uint8_t oo_params_apply_list(oo_list *list, const oo_channel_aux *aux, int32_t *params, uint8_t all);

/* An array of changes applied to the channel's own values.
 * (0x2340D7D0) */
void oo_params_apply_array(oo_channel_aux *aux, const oo_tts_param *p, uint32_t n);

/* The flags a change gives the symbol it is on (its f0E), by parameter:
 * 0x1F for a voice or a language, 0x80 for a pause or a sound effect, 0x20
 * for an index mark and so on. (0x2340D810, __cdecl) */
uint16_t oo_param_mask(const oo_tts_param *p);

/* A value for parameter k kept within its limits (not an index mark's):
 * 1, or 0 for k of 20 and up. (0x2340D780) */
uint8_t oo_params_clamp(const oo_channel_aux *aux, int32_t k, int32_t *value);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_PARAMS_H */
