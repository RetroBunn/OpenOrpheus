/*
 * null.c - host services for a build without an audio device (src/platform.h).
 *
 * Enough for the callback audio method: no timer, no debug output, no
 * internal device and no wave-out mixer. The clock is fixed at 0, so the
 * formant voices' noise is the same every run.
 */
#include "platform.h"

#include "engine/install.h"
#include "engine/pending.h"

#include <stdlib.h>

uint32_t oo_plat_ticks(void) { return 0; }

void oo_plat_debug(const char *text) { (void)text; }

int64_t oo_plat_time(void) { return 0; }

void *oo_plat_new(uint32_t size) { return malloc(size); }

void oo_plat_free(void *p) { free(p); }

void *oo_plat_malloc(uint32_t size) { return malloc(size); }

void *oo_plat_realloc(void *p, uint32_t size) { return realloc(p, size); }

void *oo_plat_find(const uint16_t *path, uint8_t *is_dir)
{
    (void)path;
    *is_dir = 0;
    return OO_NO_HANDLE; /* no files */
}

void oo_plat_find_close(void *find) { (void)find; }

void *oo_plat_open(const uint16_t *path)
{
    (void)path;
    return OO_NO_HANDLE;
}

void *oo_plat_map(void *file)
{
    (void)file;
    return NULL;
}

const void *oo_plat_view(void *mapping)
{
    (void)mapping;
    return NULL;
}

void oo_plat_unmap(const void *view) { (void)view; }

void oo_plat_close(void *handle) { (void)handle; }

void *oo_plat_find_first(const uint16_t *pattern, uint32_t *attributes, uint16_t name[260])
{
    (void)pattern;
    *attributes = 0;
    name[0] = 0;
    return OO_NO_HANDLE; /* no files */
}

uint8_t oo_plat_find_next(void *find, uint32_t *attributes, uint16_t name[260])
{
    (void)find;
    (void)attributes;
    (void)name;
    return 0;
}

uint8_t oo_plat_read(void *file, void *buf, uint32_t n, uint32_t *got)
{
    (void)file;
    (void)buf;
    (void)n;
    *got = 0;
    return 0;
}

void *oo_plat_create(const uint16_t *path)
{
    (void)path;
    return OO_NO_HANDLE;
}

uint8_t oo_plat_write(void *file, const void *buf, uint32_t n, uint32_t *written)
{
    (void)file;
    (void)buf;
    (void)n;
    *written = 0;
    return 0;
}

void oo_plat_delete(const uint16_t *path) { (void)path; }

void *oo_plat_lock_new(void) { return NULL; }

void oo_plat_lock_delete(void *lock) { (void)lock; }

uint8_t oo_plat_all_voices(void) { return 1; }
void oo_plat_languages_ahead(const uint16_t *folder) { (void)folder; }

/* The portable tools compare with the original: its synthesis, exactly. */
uint8_t oo_plat_exact_synthesis(void) { return 1; }
uint8_t oo_plat_keeps_voice_keys(void) { return 0; }

/* No settings store, no folders, no audio drivers: the settings keep
 * their defaults. */
void *oo_plat_settings_open(void) { return NULL; }

int32_t oo_plat_settings_query(void *store, const uint16_t *name, void *data, uint32_t *size)
{
    (void)store;
    (void)name;
    (void)data;
    (void)size;
    return 2;
}

void oo_plat_settings_close(void *store) { (void)store; }

uint8_t oo_plat_engine_folder(uint16_t path[260])
{
    (void)path;
    return 0;
}

uint8_t oo_plat_user_folder(uint16_t path[262])
{
    (void)path;
    return 0;
}

void oo_plat_make_folder(const uint16_t *path) { (void)path; }

uint8_t oo_plat_audio_driver_open(int32_t kind)
{
    (void)kind;
    return 0;
}

uint8_t oo_plat_audio_driver_list(int32_t kind, void *list)
{
    (void)kind;
    (void)list;
    return 0;
}

void oo_plat_audio_driver_close(int32_t kind) { (void)kind; }

int32_t oo_plat_os_platform(void) { return 2; }

void oo_plat_alert(const uint16_t *text, const uint16_t *caption, uint32_t type)
{
    (void)text;
    (void)caption;
    (void)type;
}

void oo_plat_beep(void) {}

/* No engine thread: the engine cannot start (18). */
uint8_t oo_plat_engine_thread_start(void) { return 0; }

void oo_plat_engine_thread_open(void) {}

void oo_plat_engine_windows(void) {}

uint8_t oo_plat_engine_event_new(int32_t k)
{
    (void)k;
    return 0;
}

void oo_plat_engine_thread_close(void) {}

uint32_t oo_plat_engine_wait(uint32_t ms)
{
    (void)ms;
    return 0xFFFFFFFFu; /* a failed wait: the loop ends */
}

uint8_t oo_plat_engine_message(uint32_t *message, uint32_t *wparam)
{
    (void)message;
    (void)wparam;
    return 0;
}

void oo_plat_engine_dispatch(void) {}

/* No licence: the record says what an activated copy's does, without
 * Meridian One's registry key (the product's defaults). */
void oo_plat_install_desc_fill(void) { oo_install_desc_activated(oo_global_install_desc(), NULL); }

void oo_plat_install_watch_start(void) {}

/* Unicode's spaces from 256 up: Ogham, the General Punctuation block's,
 * the line and paragraph separators, the narrow and medium mathematical
 * spaces and the ideographic space. */
uint8_t oo_plat_is_space(uint16_t c)
{
    return c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F ||
           c == 0x205F || c == 0x3000;
}

uint32_t oo_plat_file_size(void *file)
{
    (void)file;
    return 0;
}

void oo_plat_lock(void *lock) { (void)lock; }

void oo_plat_unlock(void *lock) { (void)lock; }

void *oo_plat_semaphore_new(void) { return NULL; }

int32_t oo_plat_semaphore_release(void *semaphore)
{
    (void)semaphore;
    return 1;
}

int32_t oo_plat_device_open(int32_t rate)
{
    (void)rate;
    return 2; /* no device */
}

void oo_plat_device_close(void) {}

int32_t oo_plat_device_write(const int16_t *pcm, int32_t n, const oo_device_mark *marks, int32_t nmarks)
{
    (void)pcm;
    (void)n;
    (void)marks;
    (void)nmarks;
    return 0; /* no device: the buffer is dropped */
}

void oo_plat_device_status(int32_t status[5]) { (void)status; }

/* No device library: TTSOpen's channel 0 gets 2. */
uint8_t oo_plat_device_library_load(int32_t kind)
{
    (void)kind;
    return 0;
}

void oo_plat_device_library_error(void) {}

uint8_t oo_plat_device_library_bind(void) { return 0; }

void oo_plat_device_library_unbind(void) {}

void oo_plat_device_library_free(void) {}

uint32_t oo_plat_device_version(void) { return 0; }

/* No files: a prompts file is never there, nothing is made or written, and
 * every value read is the default, as for a key a file does not have. */
uint8_t oo_plat_file_exists(const uint16_t *path)
{
    (void)path;
    return 0;
}

void oo_plat_profile_new(const uint16_t *path) { (void)path; }
void oo_plat_profile_done(const uint16_t *path) { (void)path; }

void oo_plat_profile_write(const uint16_t *section, const uint16_t *key, const uint16_t *value, const uint16_t *path)
{
    (void)section;
    (void)key;
    (void)value;
    (void)path;
}

uint32_t oo_plat_profile_read(const uint16_t *section, const uint16_t *key, const uint16_t *def, uint16_t *out,
                              uint32_t size, const uint16_t *path)
{
    uint32_t n = 0;
    (void)section;
    (void)key;
    (void)path;
    if (!size) return 0;
    while (def && def[n] && n + 1 < size) {
        out[n] = def[n];
        ++n;
    }
    out[n] = 0;
    return n;
}

uint32_t oo_plat_user_locale(void) { return 0x0809; /* English (United Kingdom) */ }

/* No module's file, and no installer's record. */
void oo_plat_module_path(void *module, uint16_t path[260])
{
    (void)module;
    path[0] = 0;
}

void oo_plat_short_path(uint16_t path[260]) { (void)path; }

uint8_t oo_plat_product_read(void *module, struct oo_product *product)
{
    (void)module;
    (void)product;
    return 0;
}

void oo_plat_licence_reset(void) {}

uint8_t oo_plat_semaphore_wait(void *semaphore, uint32_t ms)
{
    (void)semaphore;
    (void)ms;
    return 1;
}

void oo_plat_engine_post(uint32_t message, uint32_t wparam)
{
    (void)message;
    (void)wparam;
}

void oo_plat_engine_signal(void) {}

void oo_plat_exchange(volatile int32_t *target, int32_t value) { *target = value; }

void oo_plat_sleep(uint32_t ms) { (void)ms; }

uint8_t oo_plat_debugger_seen(void) { return 0; }

void oo_plat_refuse_debugger(int32_t variant) { (void)variant; }

void oo_plat_engine_kill_timer(void) {}

void oo_plat_engine_join(uint32_t ms) { (void)ms; }

/* No configuration program. */
uint8_t oo_plat_config_is_host(void) { return 0; }

uint8_t oo_plat_config_raise(void) { return 0; }

void oo_plat_config_run(const char *option, uint32_t *exit_code)
{
    (void)option;
    *exit_code = 0;
}

int32_t oo_plat_guarded(int32_t (*fn)(void *), void *arg, int32_t failed)
{
    (void)failed;
    return fn(arg);
}
