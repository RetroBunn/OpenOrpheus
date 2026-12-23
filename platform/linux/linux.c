/*
 * linux.c - src/platform.h on Linux: memory, time, locks and the engine's
 * thread, over POSIX. Files, folders and settings are files.c's.
 *
 * What Windows gives the original's engine thread, a message queue and two
 * events it can wait for together, is here one lock and one condition. There
 * is no window, no licence, no debugger check, and no internal audio device
 * (audio method 0): the program that opens a channel takes its sound (method
 * 1), as Speech Dispatcher's module does (docs/linux.md).
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "platform.h"

#include "engine/engine.h"
#include "engine/install.h"
#include "engine/pending.h"
#include "linux_platform.h"

/* ---- memory, time ---- */

void *oo_plat_new(uint32_t size) { return malloc(size); }
void *oo_plat_malloc(uint32_t size) { return malloc(size); }
void *oo_plat_realloc(void *p, uint32_t size) { return realloc(p, size); }
void oo_plat_free(void *p) { free(p); }

/* time() itself, so that a test can put its own in its place and fix the
 * formant voices' noise (tools/harness/linux_harness.c). */
int64_t oo_plat_time(void) { return (int64_t)time(NULL); }

uint32_t oo_plat_ticks(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)((uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000);
}

/* Other threads' work is seen after a sleep: the engine waits for its flags
 * so, reading them plainly, as Windows's x86 allows it. */
void oo_plat_sleep(uint32_t ms)
{
    struct timespec t;
    t.tv_sec = ms / 1000;
    t.tv_nsec = (long)(ms % 1000) * 1000000;
    while (nanosleep(&t, &t) && errno == EINTR) {
    }
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

void oo_plat_exchange(volatile int32_t *target, int32_t value)
{
    __atomic_exchange_n(target, value, __ATOMIC_SEQ_CST);
}

void oo_plat_debug(const char *text) { (void)text; }

/* the moment ms from now, for a condition that waits by the monotonic clock */
static struct timespec from_now(uint32_t ms)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_sec += ms / 1000;
    t.tv_nsec += (long)(ms % 1000) * 1000000;
    if (t.tv_nsec >= 1000000000) {
        t.tv_nsec -= 1000000000;
        ++t.tv_sec;
    }
    return t;
}

static int condition_init(pthread_cond_t *c)
{
    pthread_condattr_t a;
    int r;
    if (pthread_condattr_init(&a)) return -1;
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    r = pthread_cond_init(c, &a);
    pthread_condattr_destroy(&a);
    return r;
}

/* ---- locks ---- */

/* the owner may take it again, as Windows's critical sections allow */
void *oo_plat_lock_new(void)
{
    pthread_mutex_t *const m = (pthread_mutex_t *)malloc(sizeof *m);
    pthread_mutexattr_t a;
    if (!m) return NULL;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(m, &a);
    pthread_mutexattr_destroy(&a);
    return m;
}

void oo_plat_lock_delete(void *lock)
{
    pthread_mutex_destroy((pthread_mutex_t *)lock);
    free(lock);
}

void oo_plat_lock(void *lock) { pthread_mutex_lock((pthread_mutex_t *)lock); }
void oo_plat_unlock(void *lock) { pthread_mutex_unlock((pthread_mutex_t *)lock); }

typedef struct oo_semaphore {
    pthread_mutex_t lock;
    pthread_cond_t free;
    int count; /* 0 or 1 */
} oo_semaphore;

void *oo_plat_semaphore_new(void)
{
    oo_semaphore *const s = (oo_semaphore *)calloc(1, sizeof *s);
    if (!s) return NULL;
    pthread_mutex_init(&s->lock, NULL);
    condition_init(&s->free);
    return s;
}

int32_t oo_plat_semaphore_release(void *semaphore)
{
    oo_semaphore *const s = (oo_semaphore *)semaphore;
    int32_t r;
    pthread_mutex_lock(&s->lock);
    r = s->count == 0; /* it holds one at most */
    s->count = 1;
    pthread_cond_signal(&s->free);
    pthread_mutex_unlock(&s->lock);
    return r;
}

uint8_t oo_plat_semaphore_wait(void *semaphore, uint32_t ms)
{
    oo_semaphore *const s = (oo_semaphore *)semaphore;
    const struct timespec until = from_now(ms);
    uint8_t taken;
    /* A mute waits for the engine's thread by reading a flag plainly, and what
     * that thread did is read next, under this lock: on ARM the flag must be
     * read first. */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    pthread_mutex_lock(&s->lock);
    while (!s->count)
        if (pthread_cond_timedwait(&s->free, &s->lock, &until)) break;
    taken = (uint8_t)s->count;
    s->count = 0;
    pthread_mutex_unlock(&s->lock);
    return taken;
}

/* ---- the engine thread ---- */

typedef struct oo_message {
    uint32_t message, wparam;
} oo_message;

static struct {
    pthread_mutex_t lock;
    pthread_cond_t wake;  /* an event, a message */
    pthread_cond_t ended; /* the thread is over */
    int ready;            /* the conditions are made */
    pthread_t thread;
    int held;  /* there is a thread, until it is joined */
    int over;  /* it has returned */
    int queue; /* its message queue is open */
    int event_open[2], event_set[2];
    oo_message *messages;
    size_t first, count, room;
} g_engine = {.lock = PTHREAD_MUTEX_INITIALIZER};

static void *engine_thread(void *unused)
{
    (void)unused;
    oo_engine_thread();
    pthread_mutex_lock(&g_engine.lock);
    g_engine.over = 1;
    pthread_cond_broadcast(&g_engine.ended);
    pthread_mutex_unlock(&g_engine.lock);
    return NULL;
}

uint8_t oo_plat_engine_thread_start(void)
{
    pthread_attr_t a;
    uint8_t started = 0;
    pthread_mutex_lock(&g_engine.lock);
    if (!g_engine.ready) {
        condition_init(&g_engine.wake);
        condition_init(&g_engine.ended);
        g_engine.ready = 1;
    }
    if (!g_engine.held && !pthread_attr_init(&a)) {
        pthread_attr_setstacksize(&a, 1024 * 1024); /* Windows's: a C library's own can be less */
        g_engine.over = 0;
        started = (uint8_t)(pthread_create(&g_engine.thread, &a, engine_thread, NULL) == 0);
        g_engine.held = started;
        pthread_attr_destroy(&a);
    }
    pthread_mutex_unlock(&g_engine.lock);
    return started;
}

int oo_linux_engine_running(void)
{
    int r;
    pthread_mutex_lock(&g_engine.lock);
    r = g_engine.held && !g_engine.over;
    pthread_mutex_unlock(&g_engine.lock);
    return r;
}

void oo_plat_engine_thread_open(void)
{
    pthread_mutex_lock(&g_engine.lock);
    g_engine.queue = 1;
    g_engine.first = g_engine.count = 0;
    pthread_mutex_unlock(&g_engine.lock);
}

void oo_plat_engine_windows(void) {}

uint8_t oo_plat_engine_event_new(int32_t k)
{
    pthread_mutex_lock(&g_engine.lock);
    g_engine.event_open[k ? 1 : 0] = 1;
    g_engine.event_set[k ? 1 : 0] = 0;
    pthread_mutex_unlock(&g_engine.lock);
    return 1;
}

/* An event that ends a wait is no longer set. */
uint32_t oo_plat_engine_wait(uint32_t ms)
{
    const struct timespec until = from_now(ms);
    uint32_t woke = 258;
    pthread_mutex_lock(&g_engine.lock);
    for (;;) {
        if (g_engine.event_set[0]) {
            woke = 0;
            g_engine.event_set[0] = 0;
            break;
        }
        if (g_engine.event_set[1]) {
            woke = 1;
            g_engine.event_set[1] = 0;
            break;
        }
        if (g_engine.count) {
            woke = 2;
            break;
        }
        if (pthread_cond_timedwait(&g_engine.wake, &g_engine.lock, &until)) break;
    }
    pthread_mutex_unlock(&g_engine.lock);
    return woke;
}

uint8_t oo_plat_engine_message(uint32_t *message, uint32_t *wparam)
{
    uint8_t taken = 0;
    pthread_mutex_lock(&g_engine.lock);
    if (g_engine.count) {
        *message = g_engine.messages[g_engine.first].message;
        *wparam = g_engine.messages[g_engine.first].wparam;
        g_engine.first = (g_engine.first + 1) % g_engine.room;
        --g_engine.count;
        taken = 1;
    }
    pthread_mutex_unlock(&g_engine.lock);
    return taken;
}

void oo_plat_engine_dispatch(void) {} /* no window to hand it to */

void oo_plat_engine_post(uint32_t message, uint32_t wparam)
{
    pthread_mutex_lock(&g_engine.lock);
    if (g_engine.queue && g_engine.count == g_engine.room) {
        const size_t room = g_engine.room ? g_engine.room * 2 : 64;
        oo_message *const m = (oo_message *)malloc(room * sizeof *m);
        size_t k;
        if (m) {
            for (k = 0; k < g_engine.count; ++k) m[k] = g_engine.messages[(g_engine.first + k) % g_engine.room];
            free(g_engine.messages);
            g_engine.messages = m;
            g_engine.room = room;
            g_engine.first = 0;
        }
    }
    if (g_engine.queue && g_engine.count < g_engine.room) {
        oo_message *const m = &g_engine.messages[(g_engine.first + g_engine.count++) % g_engine.room];
        m->message = message;
        m->wparam = wparam;
        pthread_cond_signal(&g_engine.wake);
    }
    pthread_mutex_unlock(&g_engine.lock);
}

void oo_plat_engine_signal(void)
{
    pthread_mutex_lock(&g_engine.lock);
    if (g_engine.event_open[1]) {
        g_engine.event_set[1] = 1;
        pthread_cond_signal(&g_engine.wake);
    }
    pthread_mutex_unlock(&g_engine.lock);
}

void oo_plat_engine_thread_close(void)
{
    pthread_mutex_lock(&g_engine.lock);
    g_engine.queue = 0;
    free(g_engine.messages);
    g_engine.messages = NULL;
    g_engine.first = g_engine.count = g_engine.room = 0;
    g_engine.event_open[0] = g_engine.event_open[1] = 0;
    g_engine.event_set[0] = g_engine.event_set[1] = 0;
    pthread_mutex_unlock(&g_engine.lock);
    if (oo_global_install_desc()->status) oo_install_desc_init(oo_global_install_desc(), NULL);
}

void oo_plat_engine_kill_timer(void) {}

void oo_plat_engine_join(uint32_t ms)
{
    const struct timespec until = from_now(ms);
    int over;
    pthread_mutex_lock(&g_engine.lock);
    if (!g_engine.held) {
        pthread_mutex_unlock(&g_engine.lock);
        return;
    }
    while (!g_engine.over)
        if (pthread_cond_timedwait(&g_engine.ended, &g_engine.lock, &until)) break;
    over = g_engine.over;
    g_engine.held = 0;
    pthread_mutex_unlock(&g_engine.lock);
    if (over)
        pthread_join(g_engine.thread, NULL);
    else
        pthread_detach(g_engine.thread);
}

/* ---- the install description: an activated copy's, no installer's record ---- */

void oo_plat_install_desc_fill(void) { oo_install_desc_activated(oo_global_install_desc(), NULL); }
void oo_plat_install_watch_start(void) {}
void oo_plat_licence_reset(void) {}
void oo_plat_short_path(uint16_t path[260]) { (void)path; }

void oo_plat_module_path(void *module, uint16_t path[260])
{
    (void)module;
    if (oo_linux_to_utf16(oo_linux_module_file(), path, 260) < 0) path[0] = 0;
}

uint8_t oo_plat_product_read(void *module, struct oo_product *product)
{
    (void)module;
    (void)product;
    return 0;
}

/* ---- what the user is told ---- */

/* The engine's messages (a setting it cannot use) go to the program's error
 * output, which Speech Dispatcher keeps as the module's log. They are the
 * original's English texts: no file of them is made or read. */
void oo_plat_alert(const uint16_t *text, const uint16_t *caption, uint32_t type)
{
    char line[2048];
    (void)caption;
    (void)type;
    if (oo_linux_to_utf8(text, line, sizeof line) >= 0) fprintf(stderr, "OpenOrpheus: %s\n", line);
}

void oo_plat_beep(void) {}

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
    for (; def && def[n] && n + 1 < size; ++n) out[n] = def[n];
    out[n] = 0;
    return n;
}

/* It names the prompts' file, which there is none of. */
uint32_t oo_plat_user_locale(void) { return 0x0809; }

/* Unicode's spaces from 256 up (platform/null.c). */
uint8_t oo_plat_is_space(uint16_t c)
{
    return c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F ||
           c == 0x205F || c == 0x3000;
}

/* ---- one edition, with every voice, and no copy protection ---- */

uint8_t oo_plat_all_voices(void) { return 1; }
uint8_t oo_plat_keeps_voice_keys(void) { return 1; }
int32_t oo_plat_os_platform(void) { return 2; }
uint8_t oo_plat_debugger_seen(void) { return 0; }
void oo_plat_refuse_debugger(int32_t variant) { (void)variant; }

/* Linux has no exceptions for faults such as the original catches. */
int32_t oo_plat_guarded(int32_t (*fn)(void *), void *arg, int32_t failed)
{
    (void)failed;
    return fn(arg);
}

/* No configuration program: OpenOConfig is Windows's. */
uint8_t oo_plat_config_is_host(void) { return 0; }
uint8_t oo_plat_config_raise(void) { return 0; }

void oo_plat_config_run(const char *option, uint32_t *exit_code)
{
    (void)option;
    *exit_code = 0;
}

/* ---- no internal audio device: TTSOpen gives 2 for method 0 ---- */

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

int32_t oo_plat_device_open(int32_t rate)
{
    (void)rate;
    return 2;
}

void oo_plat_device_close(void) {}

int32_t oo_plat_device_write(const int16_t *pcm, int32_t n, const oo_device_mark *marks, int32_t nmarks)
{
    (void)pcm;
    (void)n;
    (void)marks;
    (void)nmarks;
    return 0;
}

void oo_plat_device_status(int32_t status[5]) { (void)status; }
