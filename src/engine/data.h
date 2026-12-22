/* The original's constant data, for an engine that runs without A3s.dll
 * (src/engine/data.c, written by tools/extract_data.py). The hybrid takes
 * the same data from the original's memory instead (src/engine/pending.h). */
#ifndef OO_ENGINE_DATA_H
#define OO_ENGINE_DATA_H

#include <stdint.h>

#include "engine/channel.h"
#include "engine/install.h"
#include "engine/pending.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A3s.dll 0x23451DF4 to 0x234523BB as one object: the unit search reads
 * the 56 bytes either side of the blank segment. */
typedef struct oo_data_block {
    uint16_t no_params[12];      /* 0x23451DF4 */
    uint8_t no_candidate[8];     /* 0x23451E0C */
    oo_unit_record default_unit; /* 0x23451E14 */
    oo_segment no_segment;       /* 0x23451E38 */
    oo_product default_product;  /* 0x23451E70 */
} oo_data_block;

extern const oo_track_rec oo_data_track_defaults;
extern const oo_source oo_data_default_source;
extern const int16_t oo_data_default_shape[18];
extern const int16_t oo_data_default_params[15];
extern const oo_data_block oo_data_search_block;
extern const oo_prompt oo_data_prompts[320];
extern const int32_t oo_data_tick_volume;

#ifdef __cplusplus
}
#endif

#endif
