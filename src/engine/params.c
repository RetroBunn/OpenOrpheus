/*
 * params.c - the parameter values. See params.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "engine/params.h"

#include "common/buffer.h"
#include "common/coverage.h"

/* A3s.dll 0x2340D610 */
void oo_params_defaults(int32_t *params)
{
    static const int32_t defaults[20] = {100, 100, 0, 0, 10, 0, 250, 0, 100, 0, 0, 0, 0, 0, 0, 1, 1, 50, 100, 0};
    int k;

    OO_COVER("params_defaults");
    for (k = 0; k < 20; ++k) params[k] = defaults[k];
}

/* A3s.dll 0x2340D640 */
void oo_params_copy(const oo_channel_aux *aux, int32_t *params)
{
    int k;

    OO_COVER("params_copy");
    for (k = 0; k < 20; ++k) params[k] = aux->params[k];
}

/* A3s.dll 0x2340D6F0 */
uint8_t oo_params_set(const oo_channel_aux *aux, int32_t *params, int32_t k, int32_t value)
{
    int32_t lo, hi;

    OO_COVER("params_set");
    if (k >= 20) return 0;
    lo = aux->descs[k].min;
    hi = aux->descs[k].max;
    if (k == 12) {
        if (value <= hi && value >= lo) params[12] = value;
        return 1;
    }
    if (k == 14) {
        params[14] = value;
        return 1;
    }
    params[k] = value > hi ? hi : value < lo ? lo : value;
    return 1;
}

/* A3s.dll 0x2340D850 */
uint8_t oo_params_apply_list(oo_list *list, const oo_channel_aux *aux, int32_t *params, uint8_t all)
{
    int32_t change[2];

    OO_COVER("params_apply_list");
    if (all) {
        while (oo_list_get(list, change)) oo_params_set(aux, params, change[0], change[1]);
        return 1;
    }
    if (oo_list_get(list, change)) oo_params_set(aux, params, change[0], change[1]);
    return 1;
}

/* A3s.dll 0x2340D7D0. The original returns what the last oo_params_set
 * did, which no caller reads. */
void oo_params_apply_array(oo_channel_aux *aux, const oo_tts_param *p, uint32_t n)
{
    OO_COVER("params_apply_array");
    for (; n; --n, ++p) oo_params_set(aux, aux->params, p->kind, p->value);
}

/* The masks by parameter (A3s.dll 0x23451178), then, for parameters of 20
 * to 99, what follows them in the original: the parameters' descriptions
 * (A3s.dll 0x234511C8: kind, smallest, largest, the name's address), of
 * which a symbol's flags take the low 16 bits; those of an address do not
 * change when the DLL is moved. */
static const uint16_t k_param_masks[100] = {
    0x0000, 0x0400, 0x0005, 0x0004, 0x0080, 0x0000, 0x0000, 0x001F, 0x0000, 0x0040,
    0x0000, 0x0000, 0x001F, 0x0080, 0x0020, 0x0100, 0x0200, 0x0800, 0x0000, 0x0004,
    1, 10,     1000,   0x4568, 1, 50,     500,    0x4580, 1, 0,      31,     0x45A0,
    1, 0,      8,      0x45B4, 1, 0,      100,    0x45DC, 1, 0,      1000,   0x45F4,
    1, 0,      2000,   0x4614, 1, 0,      63,     0x4638, 1, 0,      100,    0x4644,
    1, 0xFF9C, 100,    0x465C, 1, 0xFF9C, 100,    0x4674, 1, 0xFF9C, 100,    0x4690,
    0, 0,      0,      0x46AC, 0, 0,      0,      0x46C4, 2, 0,      0xFFFF, 0x46EC,
    1, 0,      1,      0x4704, 1, 0,      1,      0x471C, 1, 0,      100,    0x4734,
    1, 10,     1000,   0x4750, 1, 0xFFFF, 1,      0x4784,
};

/* A3s.dll 0x2340D810. Past 99 the original reads further still; the C
 * gives 0. */
uint16_t oo_param_mask(const oo_tts_param *p)
{
    OO_COVER("param_mask");
    return (uint32_t)p->kind < 100 ? k_param_masks[p->kind] : 0;
}

/* A3s.dll 0x2340D780 */
uint8_t oo_params_clamp(const oo_channel_aux *aux, int32_t k, int32_t *value)
{
    OO_COVER("params_clamp");
    if (k >= 20) return 0;
    if (aux->descs[k].kind != 2) {
        if (*value > aux->descs[k].max) *value = aux->descs[k].max;
        if (*value < aux->descs[k].min) *value = aux->descs[k].min;
    }
    return 1;
}
