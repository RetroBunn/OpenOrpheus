/*
 * audio.c - the internal audio device (audio method 0) for OpenOrpheus.dll,
 * on WASAPI.
 *
 * The engine's side (src/engine/device.c) expects the original's audio
 * library, OrpABF.dll (Wave Out) or OrpDSF.dll (DirectSound), and its five
 * functions: version, open, close, write and status (src/platform.h). This
 * is one device for both output types, which does what OrpABF.dll 3.06 does
 * with Wave Out, on a shared-mode WASAPI stream of the default output
 * device:
 *
 * - Its version is OrpABF.dll's, 0x20003.
 * - Samples are turned into stereo as they are written, each side scaled by
 *   the balance (marks of type 1: the left side's percentage in the high
 *   word, the right side's in the low word), into a ring of 0x2B110 bytes:
 *   two seconds at 22050 Hz. A write is refused (18) unless the ring has
 *   room for all of it, counting at most half the ring and no room at all
 *   below 0x5622 bytes; the engine writes it again later.
 * - Marks come with a position in the samples they are written with. An
 *   index mark (type 2) becomes the last mark played (status[2]) once the
 *   device has played up to it; a balance mark takes effect from its sample
 *   on. Written without samples, a mark takes effect at once; one of type 4
 *   stops the device, dropping what it has not played (the engine's stop,
 *   with its muting type for value).
 * - Its status: status[0] the flags (8 open, 4 the stream is there, 0x10
 *   samples not yet played: the engine's "hold"), status[1] the frames
 *   played since the last stop, status[2] the last index mark played,
 *   status[3] the frames a write may have, status[4] the balance.
 *
 * What differs from OrpABF.dll: with muting type 1 the original closes Wave
 * Out after a stop and whenever it has played everything, and opens it
 * again for the next samples. A stopped WASAPI stream costs nothing, so
 * this one only stops: it is made again when the default output device has
 * changed (as Wave Out's mapper follows it) or has gone. With no output
 * device at all, what is written is dropped as if played, so that speech
 * still ends. Marks of type 8 (Wave Out's volume) are taken and ignored: the
 * engine never writes one.
 *
 * The device it plays on is the one the settings name (the output type's:
 * "Wave Out Dev Name" or "DirectSound Dev Name"), as OrpABF.dll plays on the
 * one its registry key names: the default device when the name is the
 * default's, or no active output device has it. The drivers' lists
 * (oo_plat_audio_driver_list, OrpABF.dll's and OrpDSF.dll's AudioEnum;
 * devicelist.c) give the default first, as "Default output device", then
 * the active output devices by their Windows names; WASAPI converts any
 * rate, so each plays 8000 and 16000 Hz.
 *
 * A thread of its own, in the multithreaded apartment, does all the WASAPI
 * calls; the engine's calls only take the lock, so they never touch COM in
 * the caller's apartment.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <stdlib.h>
#include <string.h>

#include "devicelist.h"
#include "engine/pending.h"
#include "engine/settings.h"
#include "platform.h"

/* OrpABF.dll's ring, in bytes of 16-bit stereo, and the least room it counts */
#define RING_BYTES 0x2B110
#define RING_FRAMES (RING_BYTES / 4)
#define LEAST_ROOM_BYTES 0x5622

/* How far ahead the stream is filled (100 ns units), and how often (ms) */
#define STREAM_BUFFER 1000000
#define SERVICE_MS 10

/* How long to wait before trying again for an output device, and at most
 * for the device's clock to show that all was played (ms) */
#define RETRY_MS 1000
#define DRAIN_MS 250

static const GUID iid_client = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
static const GUID iid_render = {0xF294ACFC, 0x3146, 0x4483, {0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2}};
static const GUID iid_clock = {0xCD63314F, 0x3FBA, 0x4A1B, {0x81, 0x2C, 0xEF, 0x96, 0x35, 0x87, 0x28, 0xE7}};
#define NAME_CHARS OO_WIN_NAME_CHARS

/* A mark waiting: its type and value, and where it takes effect (frames,
 * counted from the last stop as written, or as sent to the stream). */
typedef struct mark {
    int32_t type, value;
    uint64_t pos;
} mark;

typedef struct mark_queue {
    mark *v;
    size_t head, n, cap;
} mark_queue;

static struct {
    CRITICAL_SECTION lock;
    uint8_t lock_made;
    HANDLE thread, wake, ready;
    int32_t rate;
    WCHAR wanted[NAME_CHARS]; /* the device the settings name; empty for the default */
    uint8_t open;  /* between open and close (OrpABF.dll's flag 8) */
    uint8_t quit;  /* the thread is to end */
    uint8_t flush; /* the thread is to stop the stream and start it again from 0 */
    int32_t open_result;

    /* the ring of stereo frames, written by the engine's calls, read by the thread */
    int16_t *ring;
    uint32_t ring_read, ring_count;
    uint64_t written;  /* frames taken since the last stop */
    uint64_t consumed; /* of those, frames sent to the stream */
    float left, right; /* the balance, as OrpABF.dll keeps it */
    mark_queue balance; /* balance marks by written position */
    mark_queue index;   /* index marks by written position, not yet sent */
    int32_t last_mark;

    /* the thread's: the stream, and the frames sent to it and played */
    IMMDeviceEnumerator *enumerator;
    IAudioClient *client;
    IAudioRenderClient *render;
    IAudioClock *clock;
    WCHAR *device_id;
    uint8_t on_wanted; /* the stream is on the device the settings name */
    UINT32 stream_frames;
    uint8_t started, draining;
    DWORD drain_until;
    uint64_t submitted, played;
    mark_queue scheduled; /* index marks by stream position */
    DWORD retry_at;
    uint8_t retry_wait;
} g;

/* ---- the mark queues ---- */

static int queue_push(mark_queue *q, int32_t type, int32_t value, uint64_t pos)
{
    if (q->head == q->n) q->head = q->n = 0;
    if (q->n == q->cap) {
        size_t cap = q->cap ? q->cap * 2 : 64;
        mark *v;
        if (q->head) { /* room at the front first */
            memmove(q->v, q->v + q->head, (q->n - q->head) * sizeof *q->v);
            q->n -= q->head;
            q->head = 0;
        }
        if (q->n == q->cap) {
            v = (mark *)realloc(q->v, cap * sizeof *v);
            if (!v) return 0;
            q->v = v;
            q->cap = cap;
        }
    }
    q->v[q->n].type = type;
    q->v[q->n].value = value;
    q->v[q->n].pos = pos;
    q->n++;
    return 1;
}

static const mark *queue_front(const mark_queue *q) { return q->head < q->n ? &q->v[q->head] : NULL; }
static void queue_pop(mark_queue *q) { q->head++; }
static void queue_clear(mark_queue *q) { q->head = q->n = 0; }

static void queue_free(mark_queue *q)
{
    free(q->v);
    memset(q, 0, sizeof *q);
}

/* ---- marks taking effect ---- */

/* OrpABF.dll 0x23201A10: the balance, left side in the high word */
static void set_balance(int32_t value)
{
    g.right = (float)((double)(value & 0xFFFF) / 100.0);
    g.left = (float)((double)((uint32_t)value >> 16) / 100.0);
}

/* Stop: drop what has not been played, the marks waiting with it, and start
 * counting again from 0 (OrpABF.dll 0x232019C0). The stream itself is the
 * thread's to stop. */
static void stop(void)
{
    g.ring_read = g.ring_count = 0;
    g.written = g.consumed = 0;
    queue_clear(&g.balance);
    queue_clear(&g.index);
    g.flush = 1;
    SetEvent(g.wake);
}

/* A mark written without samples (OrpABF.dll 0x23201900) */
static int32_t mark_now(const oo_device_mark *m)
{
    switch (m->type) {
    case 1:
        set_balance(m->value);
        return 0;
    case 2:
        g.last_mark = m->value;
        return 0;
    case 4: /* the muting type (m->value) chooses whether Wave Out also closes */
        stop();
        return 0;
    case 8: /* Wave Out's volume: the engine never writes one */
        return 0;
    default:
        return 21;
    }
}

/* ---- the stream (the thread's) ---- */

static void stream_release(void)
{
    if (g.clock) IAudioClock_Release(g.clock);
    if (g.render) IAudioRenderClient_Release(g.render);
    if (g.client) {
        if (g.started) IAudioClient_Stop(g.client);
        IAudioClient_Release(g.client);
    }
    g.clock = NULL;
    g.render = NULL;
    g.client = NULL;
    g.started = g.draining = 0;
    g.submitted = g.played = 0;
    queue_clear(&g.scheduled);
    if (g.device_id) CoTaskMemFree(g.device_id);
    g.device_id = NULL;
}

/* The active output device with this name, or NULL. */
static IMMDevice *device_named(IMMDeviceEnumerator *e, const WCHAR *wanted)
{
    IMMDeviceCollection *all;
    IMMDevice *found = NULL;
    UINT n, i;
    WCHAR name[NAME_CHARS];
    if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(e, eRender, DEVICE_STATE_ACTIVE, &all))) return NULL;
    if (SUCCEEDED(IMMDeviceCollection_GetCount(all, &n)))
        for (i = 0; i < n && !found; ++i) {
            IMMDevice *d;
            if (FAILED(IMMDeviceCollection_Item(all, i, &d))) continue;
            if (oo_win_device_name(d, name, NAME_CHARS) && wcscmp(name, wanted) == 0)
                found = d;
            else
                IMMDevice_Release(d);
        }
    IMMDeviceCollection_Release(all);
    return found;
}

/* The device to play on, and its id: the one the settings name if it is
 * there, else the default (*named says which): S_OK, or why there is none. */
static HRESULT chosen_device(IMMDevice **device, WCHAR **id, uint8_t *named)
{
    HRESULT hr;
    *device = NULL;
    *id = NULL;
    *named = 0;
    if (!g.enumerator) {
        hr = CoCreateInstance(&oo_win_clsid_enumerator, NULL, CLSCTX_ALL, &oo_win_iid_enumerator, (void **)&g.enumerator);
        if (FAILED(hr)) return hr;
    }
    if (g.wanted[0] && (*device = device_named(g.enumerator, g.wanted)) != NULL)
        *named = 1;
    else {
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(g.enumerator, eRender, eConsole, device);
        if (FAILED(hr)) return hr;
    }
    hr = IMMDevice_GetId(*device, id);
    if (FAILED(hr)) {
        IMMDevice_Release(*device);
        *device = NULL;
    }
    return hr;
}

/* Make the stream on the default device, 16-bit stereo at the engine's
 * rate, which WASAPI converts to the device's: 0, 3 when there is no
 * device, 4 when it cannot be opened (OrpABF.dll's codes). */
static int32_t stream_make(void)
{
    IMMDevice *device;
    WCHAR *id;
    WAVEFORMATEX wf;
    HRESULT hr;
    uint8_t named;

    stream_release();
    if (FAILED(chosen_device(&device, &id, &named))) return 3;
    hr = IMMDevice_Activate(device, &iid_client, CLSCTX_ALL, NULL, (void **)&g.client);
    IMMDevice_Release(device);
    if (FAILED(hr)) {
        g.client = NULL;
        CoTaskMemFree(id);
        return 4;
    }
    g.device_id = id;
    g.on_wanted = named;
    memset(&wf, 0, sizeof wf);
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 2;
    wf.nSamplesPerSec = (DWORD)g.rate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4;
    wf.nAvgBytesPerSec = wf.nSamplesPerSec * 4;
    hr = IAudioClient_Initialize(g.client, AUDCLNT_SHAREMODE_SHARED,
                                 AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                 STREAM_BUFFER, 0, &wf, NULL);
    if (SUCCEEDED(hr)) hr = IAudioClient_GetBufferSize(g.client, &g.stream_frames);
    if (SUCCEEDED(hr)) hr = IAudioClient_GetService(g.client, &iid_render, (void **)&g.render);
    if (SUCCEEDED(hr)) hr = IAudioClient_GetService(g.client, &iid_clock, (void **)&g.clock);
    if (FAILED(hr)) {
        stream_release();
        return 4;
    }
    return 0;
}

/* Whether the stream is still on the device it should be: the one the
 * settings name, while it is there; otherwise the default, while it stays
 * the default. */
static int same_device(void)
{
    IMMDevice *device;
    WCHAR *id;
    int same;
    if (g.on_wanted) {
        DWORD state = 0;
        if (!g.device_id || FAILED(IMMDeviceEnumerator_GetDevice(g.enumerator, g.device_id, &device))) return 0;
        same = SUCCEEDED(IMMDevice_GetState(device, &state)) && state == DEVICE_STATE_ACTIVE;
        IMMDevice_Release(device);
        return same;
    }
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(g.enumerator, eRender, eConsole, &device))) return 0;
    same = SUCCEEDED(IMMDevice_GetId(device, &id));
    IMMDevice_Release(device);
    if (!same) return 0;
    same = g.device_id && wcscmp(id, g.device_id) == 0;
    CoTaskMemFree(id);
    return same;
}

/* Index marks sent to the stream with frames [consumed, consumed + k), now
 * at stream positions from `submitted` on. */
static void schedule_marks(uint32_t k)
{
    const mark *m;
    while ((m = queue_front(&g.index)) != NULL && m->pos <= g.consumed + k) {
        queue_push(&g.scheduled, m->type, m->value, g.submitted + (m->pos - g.consumed));
        queue_pop(&g.index);
    }
}

/* The ring's next k frames, gone. */
static void ring_take(int16_t *to, uint32_t k)
{
    while (k) {
        uint32_t run = RING_FRAMES - g.ring_read;
        if (run > k) run = k;
        if (to) {
            memcpy(to, g.ring + 2 * (size_t)g.ring_read, (size_t)run * 4);
            to += 2 * (size_t)run;
        }
        g.ring_read = (g.ring_read + run) % RING_FRAMES;
        g.ring_count -= run;
        k -= run;
    }
}

/* With no device, what is written plays into nothing: it is gone at once,
 * and so are its index marks, in order. */
static void drop_all(void)
{
    const mark *m;
    uint32_t k = g.ring_count;
    while ((m = queue_front(&g.index)) != NULL && m->pos <= g.consumed + k) {
        g.last_mark = m->value;
        queue_pop(&g.index);
    }
    ring_take(NULL, k);
    g.consumed += k;
}

/* The stream lost: made again when there is something to play. */
static void lost(void)
{
    stream_release();
    g.retry_wait = 0;
}

/* One round of the thread's work, under the lock. */
static void service(void)
{
    UINT32 padding, room, k;
    BYTE *buf;
    UINT64 pos, freq;
    HRESULT hr;
    const mark *m;
    int finished;

    if (g.flush) {
        g.flush = 0;
        if (g.client) {
            if (g.started) IAudioClient_Stop(g.client);
            IAudioClient_Reset(g.client);
        }
        g.started = g.draining = 0;
        g.submitted = g.played = 0;
        queue_clear(&g.scheduled);
    }

    if (g.ring_count && !g.started) {
        /* a new start: on the default device, which may have changed or gone */
        if (g.client && !same_device()) stream_release();
        if (!g.client && (!g.retry_wait || (int32_t)(GetTickCount() - g.retry_at) >= 0)) {
            if (stream_make()) {
                g.retry_wait = 1;
                g.retry_at = GetTickCount() + RETRY_MS;
            } else {
                g.retry_wait = 0;
            }
        }
    }
    if (!g.client) {
        drop_all();
        return;
    }

    hr = IAudioClient_GetCurrentPadding(g.client, &padding);
    if (FAILED(hr)) {
        lost();
        return;
    }
    room = g.stream_frames - padding;
    k = g.ring_count < room ? g.ring_count : room;
    if (k) {
        hr = IAudioRenderClient_GetBuffer(g.render, k, &buf);
        if (FAILED(hr)) {
            lost();
            return;
        }
        schedule_marks(k);
        ring_take((int16_t *)buf, k);
        IAudioRenderClient_ReleaseBuffer(g.render, k, 0);
        g.consumed += k;
        g.submitted += k;
    }
    if (!g.started && (k || padding)) {
        if (FAILED(IAudioClient_Start(g.client))) {
            lost();
            return;
        }
        g.started = 1;
    }

    if (SUCCEEDED(IAudioClock_GetFrequency(g.clock, &freq)) && freq &&
        SUCCEEDED(IAudioClock_GetPosition(g.clock, &pos, NULL)))
        g.played = (uint64_t)((double)pos * (double)g.rate / (double)freq);
    if (g.played > g.submitted) g.played = g.submitted;

    /* All sent: once the clock shows it played (or after DRAIN_MS), the
     * stream stops and starts again from 0 for the next samples, so that
     * its clock and what was sent never drift apart. */
    finished = 0;
    if (g.started && !g.ring_count && !padding) {
        if (!g.draining) {
            g.draining = 1;
            g.drain_until = GetTickCount() + DRAIN_MS;
        }
        if (g.played >= g.submitted || (int32_t)(GetTickCount() - g.drain_until) >= 0) {
            g.played = g.submitted;
            finished = 1;
        }
    } else {
        g.draining = 0;
    }
    while ((m = queue_front(&g.scheduled)) != NULL && m->pos <= g.played) {
        g.last_mark = m->value;
        queue_pop(&g.scheduled);
    }
    if (finished) {
        IAudioClient_Stop(g.client);
        IAudioClient_Reset(g.client);
        g.started = g.draining = 0;
        g.submitted = g.played = 0;
        queue_clear(&g.scheduled);
    }
}

static DWORD WINAPI audio_thread(void *arg)
{
    HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    (void)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

    EnterCriticalSection(&g.lock);
    g.open_result = FAILED(co) ? 4 : stream_make();
    LeaveCriticalSection(&g.lock);
    SetEvent(g.ready);

    for (;;) {
        WaitForSingleObject(g.wake, g.started || g.ring_count ? SERVICE_MS : INFINITE);
        EnterCriticalSection(&g.lock);
        if (g.quit) {
            stream_release();
            if (g.enumerator) IMMDeviceEnumerator_Release(g.enumerator);
            g.enumerator = NULL;
            LeaveCriticalSection(&g.lock);
            break;
        }
        service();
        LeaveCriticalSection(&g.lock);
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return 0;
}

/* ---- src/platform.h: the drivers' lists of devices (devicelist.c) ---- */

/* Both output types are this file's device: there is nothing to load. */
uint8_t oo_plat_audio_driver_open(int32_t kind)
{
    (void)kind;
    return 1;
}

uint8_t oo_plat_audio_driver_list(int32_t kind, void *list)
{
    oo_win_device_list(kind, (oo_device_list *)list);
    return 1;
}

void oo_plat_audio_driver_close(int32_t kind) { (void)kind; }

/* ---- src/platform.h: the library ---- */

/* Both output types are this device: there is nothing to load. */
uint8_t oo_plat_device_library_load(int32_t kind)
{
    (void)kind;
    return 1;
}

void oo_plat_device_library_error(void) {}
uint8_t oo_plat_device_library_bind(void) { return 1; }
void oo_plat_device_library_unbind(void) {}
void oo_plat_device_library_free(void) {}

/* OrpABF.dll 0x23201EC0 */
uint32_t oo_plat_device_version(void) { return 0x20003u; }

/* OrpABF.dll 0x23201ED0: 0, 17 when it is open already, 3 when there is no
 * output device, 4 when it cannot be opened. */
int32_t oo_plat_device_open(int32_t rate)
{
    int32_t r;
    const oo_settings *const set = oo_global_settings();
    const int ds = set->output == 1;
    if (!g.lock_made) {
        InitializeCriticalSection(&g.lock);
        g.lock_made = 1;
    }
    EnterCriticalSection(&g.lock);
    if (g.open) {
        LeaveCriticalSection(&g.lock);
        return 17;
    }
    LeaveCriticalSection(&g.lock);

    g.ring = (int16_t *)malloc(RING_BYTES);
    g.wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    g.ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g.ring || !g.wake || !g.ready) goto failed;
    g.rate = rate ? rate : 22050;
    /* the device the settings name, read now as OrpABF.dll reads its key */
    lstrcpynW(g.wanted, (const WCHAR *)(ds ? set->ds_device : set->wave_device), NAME_CHARS);
    if (wcscmp(g.wanted, oo_win_default_device[ds]) == 0) g.wanted[0] = 0;
    g.ring_read = g.ring_count = 0;
    g.written = g.consumed = 0;
    g.left = g.right = 1.0f;
    g.last_mark = 0;
    g.quit = g.flush = 0;
    g.retry_wait = 0;
    g.thread = CreateThread(NULL, 0, audio_thread, NULL, 0, NULL);
    if (!g.thread) goto failed;
    WaitForSingleObject(g.ready, INFINITE);
    r = g.open_result;
    if (r) {
        oo_plat_device_close();
        g.open = 0;
        return r;
    }
    g.open = 1;
    return 0;

failed:
    if (g.wake) CloseHandle(g.wake);
    if (g.ready) CloseHandle(g.ready);
    free(g.ring);
    g.wake = g.ready = NULL;
    g.ring = NULL;
    return 4;
}

/* OrpABF.dll 0x23202090: stop, let the stream go and end the thread. */
void oo_plat_device_close(void)
{
    if (!g.thread) return;
    EnterCriticalSection(&g.lock);
    g.quit = 1;
    g.open = 0;
    LeaveCriticalSection(&g.lock);
    SetEvent(g.wake);
    WaitForSingleObject(g.thread, INFINITE);
    CloseHandle(g.thread);
    CloseHandle(g.wake);
    CloseHandle(g.ready);
    g.thread = g.wake = g.ready = NULL;
    free(g.ring);
    g.ring = NULL;
    queue_free(&g.balance);
    queue_free(&g.index);
    queue_free(&g.scheduled);
}

/* The frames a write may have now (OrpABF.dll 0x232010C0, in frames). */
static uint32_t room(void)
{
    uint32_t free_frames = RING_FRAMES - g.ring_count;
    if (free_frames > RING_FRAMES / 2) free_frames = RING_FRAMES / 2;
    if (free_frames * 4u < LEAST_ROOM_BYTES) free_frames = 0;
    return free_frames;
}

/* OrpABF.dll 0x23201F60 (and 0x23201660, 0x232016F0, 0x232017A0): 0, 16
 * when it is not open, 18 when the ring has no room for the samples, or
 * what a mark written without samples gives. */
int32_t oo_plat_device_write(const int16_t *pcm, int32_t n, const oo_device_mark *marks, int32_t nmarks)
{
    int32_t i, r = 0;
    uint32_t at, k;
    size_t balance_n, index_n;

    if (!g.lock_made) return 16;
    EnterCriticalSection(&g.lock);
    if (!g.open) {
        LeaveCriticalSection(&g.lock);
        return 16;
    }
    if (n <= 0) {
        for (i = 0; i < nmarks && !r; ++i) r = mark_now(&marks[i]);
        LeaveCriticalSection(&g.lock);
        return r;
    }
    if ((uint32_t)n > room()) {
        LeaveCriticalSection(&g.lock);
        return 18;
    }

    /* the marks, at their places among what has been written */
    balance_n = g.balance.n;
    index_n = g.index.n;
    for (i = 0; i < nmarks; ++i) {
        mark_queue *q = marks[i].type == 2 ? &g.index : &g.balance;
        if (!queue_push(q, marks[i].type, marks[i].value, g.written + (uint32_t)marks[i].pos)) {
            g.balance.n = balance_n; /* what this write queued, gone again */
            g.index.n = index_n;
            LeaveCriticalSection(&g.lock);
            return 18;
        }
    }

    /* the samples, in stereo, the balance changing at its marks */
    at = (g.ring_read + g.ring_count) % RING_FRAMES;
    for (k = 0; k < (uint32_t)n; ++k) {
        const mark *m;
        int16_t *frame = g.ring + 2 * (size_t)at;
        while ((m = queue_front(&g.balance)) != NULL && m->pos <= g.written + k) {
            if (m->type == 1) set_balance(m->value);
            queue_pop(&g.balance);
        }
        frame[0] = (int16_t)(int32_t)((double)pcm[k] * g.left);
        frame[1] = (int16_t)(int32_t)((double)pcm[k] * g.right);
        at = at + 1 == RING_FRAMES ? 0 : at + 1;
    }
    g.ring_count += (uint32_t)n;
    g.written += (uint32_t)n;
    LeaveCriticalSection(&g.lock);
    SetEvent(g.wake);
    return 0;
}

/* OrpABF.dll 0x23202010 (0x23201A40) */
void oo_plat_device_status(int32_t status[5])
{
    memset(status, 0, 5 * sizeof status[0]);
    if (!g.lock_made) return;
    EnterCriticalSection(&g.lock);
    if (g.open) {
        status[0] = 8;
        if (g.client) status[0] |= 4;
        if (g.ring_count || g.started || g.flush) status[0] |= 0x10;
        status[1] = (int32_t)g.played;
        status[3] = (int32_t)room();
    }
    status[2] = g.last_mark;
    status[4] = (int32_t)(((uint32_t)(int32_t)(g.left * 100.0f) << 16) | ((uint32_t)(int32_t)(g.right * 100.0f) & 0xFFFF));
    LeaveCriticalSection(&g.lock);
}
