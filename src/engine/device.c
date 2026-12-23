/* The internal audio device: the engine's side of its audio library (the
 * original's OrpABF.dll for Wave Out and OrpDSF.dll for DirectSound, which
 * the platform layer loads and calls, src/platform.h), and the wave-out
 * mixer the original keeps for a channel that never comes. */
#include "engine/device.h"

#include <stddef.h>

#include "common/coverage.h"
#include "engine/channel.h"
#include "engine/pending.h"
#include "engine/settings.h"
#include "platform.h"

static uint8_t g_open;  /* A3s.dll 0x234540E4: the device is open */
static uint8_t g_bound; /* the library's five functions are held (A3s.dll 0x234540C8 to 0x234540D8 not null) */

/* A3s.dll 0x23450008: what stops the device, its value the muting type */
static oo_device_mark g_stop = {4, 1, 0, 0};

/* The library's functions let go of. */
static void unbind(void)
{
    oo_plat_device_library_unbind();
    g_bound = 0;
}

/* A3s.dll 0x234012D0: the output type's library; DirectSound's, when it
 * cannot be loaded, gives way to Wave Out's and the setting changes. */
static uint8_t library_load(void)
{
    oo_settings *const set = oo_global_settings();
    if (oo_plat_device_library_load(set->output == 1)) return 1;
    if (set->output == 1) {
        OO_COVER("device_load/fallback");
        if (oo_plat_device_library_load(0)) {
            set->output = 0;
            return 1;
        }
    }
    oo_plat_device_library_error();
    return 0;
}

/* A3s.dll 0x23401390 */
int32_t oo_device_load(void)
{
    int32_t r = 0;
    OO_COVER("device_load");
    g_open = 0;
    if (!library_load()) return 2;
    g_bound = oo_plat_device_library_bind(); /* A3s.dll 0x23401210: none of them unless all five */
    if (!g_bound || (oo_plat_device_version() & 0xFFFF0000u) != 0x20000u) {
        OO_COVER("device_load/refused");
        r = 2;
        unbind();
        oo_plat_device_library_free();
    }
    return r;
}

/* A3s.dll 0x234014B0 */
void oo_device_unload(void)
{
    OO_COVER("device_unload");
    if (g_open) oo_device_close();
    unbind();
    oo_plat_device_library_free();
}

/* A3s.dll 0x23401430 */
int32_t oo_device_open(void)
{
    OO_COVER("device_open");
    if (!g_bound) return 2;
    if (oo_plat_device_open(oo_global_rate())) return 2;
    g_open = 1;
    return 0;
}

/* A3s.dll 0x23401460 */
void oo_device_close(void)
{
    OO_COVER("device_close");
    if (!g_open) return;
    if (g_bound) {
        g_stop.value = oo_global_settings()->muting;
        oo_plat_device_write(NULL, 0, &g_stop, 1);
        oo_plat_device_close();
    }
    g_open = 0;
}

/* A3s.dll 0x23401400 */
void oo_device_reset(void)
{
    OO_COVER("device_reset");
    if (!g_bound) return;
    g_stop.value = oo_global_settings()->muting;
    oo_plat_device_write(NULL, 0, &g_stop, 1);
}

/* The wave-out mixer's owner, A3s.dll 0x23450020: -1 in the image, and
 * nothing sets it; its state (0x234667F3) and its wave-out handle
 * (0x234667F4) stay 0. */
static const int32_t g_mixer_owner = -1;

/* A3s.dll 0x234026B0 */
int32_t oo_mixer_query(int32_t channel, uint8_t *state)
{
    OO_COVER("mixer_query");
    if (channel != g_mixer_owner) return 19;
    *state = 0;
    return 0;
}

/* A3s.dll 0x23402780: past the owner's test, the original goes on only
 * with a wave-out handle or an owner, which it never has: resetting the
 * handle's three buffers (0x234026E0) and closing it (0x23402720) never
 * happen. */
int32_t oo_mixer_stop(int32_t channel)
{
    OO_COVER("mixer_stop");
    if (channel != g_mixer_owner) return 19;
    return 4;
}
