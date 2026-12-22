/* The engine thread and its start (src/engine/engine.h). The windows,
 * events and message queue are the platform's; so are the original's
 * licence checks, which OpenOrpheus does not have. */
#include "engine/engine.h"

#include <string.h>

#include "audio/fade.h"
#include "common/coverage.h"
#include "engine/api.h"
#include "engine/channel.h"
#include "engine/device.h"
#include "engine/install.h"
#include "engine/lifecycle.h"
#include "engine/pending.h"
#include "engine/pump.h"
#include "engine/settings.h"
#include "engine/voicedata.h"
#include "platform.h"

/* A3s.dll 0x23406280 */
void oo_engine_tick(uint32_t first, uint32_t limit, uint32_t *ms)
{
    oo_channel **const table = oo_global_channels();
    uint32_t k;

    OO_COVER("engine_tick");
    *ms = 25;
    for (k = first; k < limit; ++k) {
        if (!table[k] || !oo_channel_lock(table[k], 0)) continue;
        if (table[k]->f50) {
            oo_channel_tick(table[k], oo_global_tick_volume());
            if (table[k]->talking) {
                OO_COVER("engine_tick/talking");
                *ms = 5;
            }
        }
        oo_channel_unlock(table[k]);
    }
}

/* A3s.dll 0x23406300: the platform's part let go (the messages left, the
 * events, the windows and their class), then the fades' window and the
 * voice list, and the settings to be read again. */
static void thread_end(void)
{
    OO_COVER("engine_thread_end");
    oo_plat_engine_thread_close();
    oo_window_release();
    oo_voice_list_end(oo_global_voice_list());
    *oo_global_settings_loaded() = 0;
}

/* Message 0x8014: TTSClose's channel ticks no more. */
static void channel_closed(uint32_t k)
{
    oo_channel *const ch = oo_global_channels()[k];
    OO_COVER("engine_thread/closed");
    if (ch && ch->f50) oo_plat_exchange(&ch->f50, 0);
}

/* Message 0x801E: TTSMute's channel reset, channel 0's device first. */
static void channel_muted(uint32_t k)
{
    oo_channel **const table = oo_global_channels();
    OO_COVER("engine_thread/muted");
    if (!table[k] || !table[k]->mute) return;
    OO_COVER("engine_thread/muted/reset");
    if (k == 0) oo_device_reset();
    oo_mixer_stop((int32_t)k);
    oo_channel_reset(table[k]);
    oo_plat_exchange(&table[k]->mute, 0);
}

/* A3s.dll 0x234064F0. A tick the message asks for (0x8028) goes over the
 * channels as they were at the last wait. */
uint32_t oo_engine_thread(void)
{
    volatile int32_t *const ready = oo_global_engine_ready();
    uint32_t ms, first = 0, limit = 0, message, wparam;

    OO_COVER("engine_thread");
    oo_plat_engine_thread_open();
    oo_plat_install_desc_fill();
    oo_settings_folders(oo_global_install_desc()->mode);
    *oo_global_settings_loaded() = 0;
    oo_settings_load(oo_global_settings(), oo_global_install_desc()->from_store);
    memcpy(oo_global_settings_saved(), oo_global_settings(), sizeof(oo_settings));
    oo_language_list_build(oo_global_language_list());
    oo_plat_engine_windows();
    if (!oo_plat_engine_event_new(0) || !oo_plat_engine_event_new(1)) {
        OO_COVER("engine_thread/no_event");
        thread_end();
        oo_plat_exchange(ready, 0);
        return 1001;
    }
    oo_plat_install_watch_start();
    ms = 25;
    oo_plat_exchange(ready, 1);
    for (;;) {
        const uint32_t woke = oo_plat_engine_wait(ms);
        limit = *oo_global_channel_limit();
        first = oo_global_channels()[0] == NULL;
        if (oo_plat_debugger_seen()) {
            OO_COVER("engine_thread/debugger");
            oo_plat_beep();
            oo_plat_engine_post(OO_MSG_QUIT, 0);
        }
        if (woke > 2) {
            if (woke != 258) {
                OO_COVER("engine_thread/wait_failed");
                break;
            }
            oo_engine_tick(first, limit, &ms);
        }
        while (oo_plat_engine_message(&message, &wparam)) {
            if (message == OO_MSG_QUIT) goto end;
            if (message == OO_MSG_CLOSED) {
                channel_closed(wparam);
                ms = 25;
            } else if (message == OO_MSG_MUTED) {
                channel_muted(wparam);
                ms = 25;
            } else if (message == OO_MSG_TICK) {
                OO_COVER("engine_thread/tick");
                oo_engine_tick(first, limit, &ms);
            } else {
                oo_plat_engine_dispatch();
            }
        }
    }
end:
    thread_end();
    oo_plat_exchange(ready, 0);
    return 0;
}

/* A3s.dll 0x23406940 */
int32_t oo_engine_start(void)
{
    volatile int32_t *const ready = oo_global_engine_ready();
    int32_t k;

    OO_COVER("engine_start");
    if (*oo_global_engine_running()) return 0;
    if (!oo_plat_engine_thread_start()) return 18;
    for (k = 1;; ++k) {
        if (*ready) break;
        oo_plat_sleep(10);
        if (k >= 500) {
            if (*ready) break;
            OO_COVER("engine_start/not_ready");
            oo_engine_stop();
            return 18;
        }
    }
    for (k = 1;; ++k) {
        if (oo_global_install_status()) break;
        oo_plat_sleep(10);
        if (k >= 500) break;
    }
    if (oo_global_install_status() == 1) {
        OO_COVER("engine_start/refused");
        oo_engine_stop();
        return 14;
    }
    if (!oo_global_language_count() || !oo_voice_list_build(oo_global_voice_list(), oo_global_language_list())) {
        OO_COVER("engine_start/no_voices");
        oo_engine_stop();
        return 8;
    }
    oo_window_build(200);
    *oo_global_engine_running() = 1;
    return 0;
}
