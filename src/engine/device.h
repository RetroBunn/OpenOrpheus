/* The internal audio device (audio method 0) and the built-in wave-out
 * mixer the original never opens. */
#ifndef OO_ENGINE_DEVICE_H
#define OO_ENGINE_DEVICE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Load the device's library, of the settings' output type (DirectSound's
 * falls back to Wave Out's, and the setting with it), and check it is
 * version 2: 0, or 2 when it cannot be (then nothing stays loaded, unless
 * the library itself could not be: then what was there before is gone but
 * its functions are kept, as the original keeps them). From TTSOpen, for
 * channel 0. (0x23401390) */
int32_t oo_device_load(void);

/* Close the device if it is open and let its library go. (0x234014B0) */
void oo_device_unload(void);

/* Open the device at the engine's rate: 0, or 2 when it cannot be.
 * (0x23401430) */
int32_t oo_device_open(void);

/* Stop it (a mark of type 4 with the settings' muting type) and close it,
 * if it is open. (0x23401460) */
void oo_device_close(void);

/* Stop what it plays, the same mark without closing. (0x23401400) */
void oo_device_reset(void);

/* The wave-out mixer: its state for `channel`, and stopping it; 19 when
 * `channel` does not own it, which in 3.06 is any channel. (0x234026B0,
 * 0x23402780) */
int32_t oo_mixer_query(int32_t channel, uint8_t *state);
int32_t oo_mixer_stop(int32_t channel);

#ifdef __cplusplus
}
#endif

#endif
