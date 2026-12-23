/*
 * speaker.c - a message spoken: the engine's channel, the sound it hands over
 * on its own thread, and the thread that sends that sound and the message's
 * events to Speech Dispatcher.
 *
 * The engine's thread only puts each block in a queue, so it never waits for
 * the server, which stops reading while it has enough sound. When the queue
 * holds a second the engine keeps its block and offers it again. The sender's
 * thread takes the blocks out, cuts them at the index marks, and says what is
 * there: a mark, a break's silence, the end.
 *
 * A message is over when its end's mark has come and the engine no longer says
 * it is talking, as it does until it has handed over the last block.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "module.h"

#include "engine/channel.h"
#include "engine/globals.h"

#define METHOD_CALLBACK 1
#define MARK_INDEX 2       /* a mark's type in the callback */
#define ERR_BUSY 15        /* the engine held the channel for 50 ms: ask again */
#define BUSY_TRIES 40
#define QUEUE_MS 1000      /* the sound the queue holds before the engine must wait */
#define START_MS 50        /* the sound there must be before the first is sent */
#define SILENCE 31         /* a sample no louder than this is silence (32767 >> 10, as NVDA's player counts it) */
#define SEND_SAMPLES 4096  /* the most in one event */
#define LOST_MS 3000       /* the engine says nothing of a message it took: it is over */
#define FIRST_GROUP 0x10000

typedef struct block {
    struct block *next;
    int32_t samples, n_marks;
    oo_mark *marks; /* after the samples, in the same memory */
    int16_t pcm[];
} block;

typedef enum ending { GOING_ON, ENDED, STOPPED, PAUSED } ending;

static struct {
    pthread_mutex_t lock;
    pthread_cond_t changed;
    pthread_t sender;
    int open;
    uint32_t channel, rate;
    uint32_t next_group;
    sd_utterance *u; /* the message being said, until its last event is sent */
    int go;          /* the reply is sent: its events may follow */
    int dropping;    /* what the engine hands over is not wanted */
    int stop, pause, quit;
    block *first, **last;
    int32_t queued;
} g = {.lock = PTHREAD_MUTEX_INITIALIZER, .next_group = FIRST_GROUP};

static struct timespec in_ms(int ms)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_nsec += (long)ms * 1000000;
    t.tv_sec += t.tv_nsec / 1000000000;
    t.tv_nsec %= 1000000000;
    return t;
}

static int32_t samples_in(int ms) { return (int32_t)((int64_t)g.rate * ms / 1000); }

/* ---- the engine's thread ---- */

static uint32_t OO_STDCALL on_audio(uint32_t channel, int16_t *pcm, uint32_t n, oo_mark *marks, uint32_t n_marks)
{
    block *b;
    uint32_t k;
    uint32_t kept = 0;
    (void)channel;
    pthread_mutex_lock(&g.lock);
    if (!g.u || g.dropping || g.quit) {
        /* not wanted */
    } else if (g.queued > samples_in(QUEUE_MS)) {
        kept = 1;
    } else if ((b = (block *)malloc(sizeof *b + n * sizeof *pcm + 8 + n_marks * sizeof *marks)) != NULL) {
        b->next = NULL;
        b->samples = (int32_t)n;
        b->n_marks = 0;
        b->marks = (oo_mark *)(((uintptr_t)(b->pcm + n) + 7) & ~(uintptr_t)7);
        if (n) memcpy(b->pcm, pcm, n * sizeof *pcm);
        for (k = 0; k < n_marks; ++k)
            if (marks[k].type == MARK_INDEX) b->marks[b->n_marks++] = marks[k];
        *g.last = b;
        g.last = &b->next;
        g.queued += b->samples;
        pthread_cond_broadcast(&g.changed);
    }
    pthread_mutex_unlock(&g.lock);
    return kept;
}

/* with the lock */
static void queue_clear(void)
{
    while (g.first) {
        block *const b = g.first;
        g.first = b->next;
        free(b);
    }
    g.last = &g.first;
    g.queued = 0;
}

static int engine_talking(void)
{
    int32_t status[2] = {1, 0};
    return oo_tts_read_status(g.channel, status) ? 1 : status[0] != 0;
}

/* ---- the sender's thread ---- */

static int stopping(void)
{
    int r;
    pthread_mutex_lock(&g.lock);
    r = g.stop || g.quit;
    pthread_mutex_unlock(&g.lock);
    return r;
}

/* Sound as an event of the server's: its format in lines, then the samples,
 * with a line's end and the escape itself escaped. */
static void send_samples(const int16_t *pcm, int32_t n)
{
    static char out[256 + 4 * SEND_SAMPLES];
    while (n > 0 && !stopping()) {
        const int32_t part = n > SEND_SAMPLES ? SEND_SAMPLES : n;
        const uint8_t *p = (const uint8_t *)pcm, *const end = p + part * 2;
        const uint16_t one = 1;
        size_t at = (size_t)snprintf(out, 256,
                                     "705-bits=16\n705-num_channels=1\n705-sample_rate=%u\n705-num_samples=%d\n"
                                     "705-big_endian=%d\n705-AUDIO",
                                     (unsigned)g.rate, (int)part, *(const uint8_t *)&one ? 0 : 1);
        out[at++] = 0;
        for (; p < end; ++p) {
            if (*p == '\n' || *p == 0x7D) {
                out[at++] = 0x7D;
                out[at++] = (char)(*p ^ 0x20);
            } else {
                out[at++] = (char)*p;
            }
        }
        memcpy(out + at, "\n705 AUDIO\n", 11);
        sd_send_bytes(out, at + 11);
        pcm += part;
        n -= part;
    }
}

static void send_silence(int ms)
{
    static const int16_t silence[SEND_SAMPLES];
    int32_t n = samples_in(ms);
    while (n > 0 && !stopping()) {
        send_samples(silence, n > SEND_SAMPLES ? SEND_SAMPLES : n);
        n -= SEND_SAMPLES;
    }
}

/* What the engine's mark `group` stands for. A pause comes at a mark of the
 * server's own, after a sentence: from there it goes on later. */
static ending actions(const sd_utterance *u, uint32_t *next, uint32_t group, int *end_seen)
{
    while (*next < u->n_actions && u->actions[*next].group <= group) {
        const sd_action *const a = &u->actions[(*next)++];
        if (stopping()) return STOPPED;
        if (a->kind == SD_END) {
            *end_seen = 1;
        } else if (a->kind == SD_BREAK) {
            send_silence(a->ms);
        } else {
            int pause;
            sd_send("700-%s\n700 INDEX MARK\n", a->name);
            pthread_mutex_lock(&g.lock);
            pause = g.pause;
            pthread_mutex_unlock(&g.lock);
            if (pause && !strncmp(a->name, "__spd_", 6)) return PAUSED;
        }
    }
    return GOING_ON;
}

/* The sound's start, without the silence before it. */
static int32_t silence_before(const int16_t *pcm, int32_t n)
{
    int32_t k = 0;
    while (k < n && pcm[k] <= SILENCE && pcm[k] >= -SILENCE) ++k;
    return k;
}

static ending say(const sd_utterance *u)
{
    uint32_t next = 0;
    int end_seen = 0, started = 0, audible = 0, idle_ms = 0;

    for (;;) {
        ending e = GOING_ON;
        block *b;
        int32_t from = 0, k;

        pthread_mutex_lock(&g.lock);
        while (!g.stop && !g.quit) {
            struct timespec until;
            int r;
            if (g.first && (started || end_seen || g.queued >= samples_in(START_MS))) break;
            until = in_ms(5);
            r = pthread_cond_timedwait(&g.changed, &g.lock, &until);
            if (!r) continue;
            idle_ms += 5;
            if (idle_ms % 10) continue;
            /* nothing came for a while: is there more to come? */
            pthread_mutex_unlock(&g.lock);
            r = engine_talking();
            pthread_mutex_lock(&g.lock);
            if (r) {
                idle_ms = 0;
                continue;
            }
            if (g.first) {
                started = 1; /* a message shorter than what is waited for */
            } else if (end_seen || idle_ms >= LOST_MS) {
                pthread_mutex_unlock(&g.lock);
                return ENDED;
            }
        }
        if (g.stop || g.quit) {
            pthread_mutex_unlock(&g.lock);
            return STOPPED;
        }
        b = g.first;
        g.first = b->next;
        if (!g.first) g.last = &g.first;
        g.queued -= b->samples;
        pthread_mutex_unlock(&g.lock);
        started = 1;
        idle_ms = 0;

        for (k = 0; k <= b->n_marks && e == GOING_ON; ++k) {
            int32_t to = k < b->n_marks ? b->marks[k].pos : b->samples;
            if (to > b->samples) to = b->samples;
            if (to > from) {
                if (!audible) from += silence_before(b->pcm + from, to - from);
                if (to > from) {
                    audible = 1;
                    send_samples(b->pcm + from, to - from);
                }
                from = to;
            }
            if (k < b->n_marks) e = actions(u, &next, (uint32_t)b->marks[k].value, &end_seen);
        }
        free(b);
        if (e != GOING_ON) return e;
    }
}

static void *sender(void *unused)
{
    (void)unused;
    for (;;) {
        ending e;
        sd_utterance *u;
        pthread_mutex_lock(&g.lock);
        while (!g.quit && !(g.u && g.go)) pthread_cond_wait(&g.changed, &g.lock);
        if (g.quit) {
            pthread_mutex_unlock(&g.lock);
            return NULL;
        }
        u = g.u;
        pthread_mutex_unlock(&g.lock);

        sd_send("701 BEGIN\n");
        e = say(u);

        pthread_mutex_lock(&g.lock);
        if (g.stop) e = STOPPED;
        g.dropping = 1; /* until the next message */
        queue_clear();
        pthread_mutex_unlock(&g.lock);
        /* a stop's mute is the reader's (sd_speaker_stop) */
        if (e == PAUSED) oo_tts_mute(g.channel);

        pthread_mutex_lock(&g.lock);
        queue_clear();
        g.u = NULL;
        g.go = g.stop = g.pause = 0;
        pthread_cond_broadcast(&g.changed);
        pthread_mutex_unlock(&g.lock);
        sd_utterance_free(u);
        sd_send(e == ENDED ? "702 END\n" : e == PAUSED ? "704 PAUSE\n" : "703 STOP\n");
    }
}

/* ---- the reader's thread: the server's commands ---- */

const char *sd_speaker_open(void)
{
    oo_wave_format f;
    pthread_condattr_t a;
    int32_t r;

    oo_engine_load();
    r = oo_tts_open(&g.channel, METHOD_CALLBACK, on_audio);
    if (r == 8) return "There are no voices: OpenOrpheus's share/openorpheus folder is not where it looks for it";
    if (r) return "The engine did not start";
    memset(&f, 0, sizeof f);
    if (oo_tts_get_wave_format(g.channel, &f) || !f.rate) f.rate = 22050;
    g.rate = f.rate;
    if (!sd_voices_load(g.channel)) return "The engine has no voices";
    g.last = &g.first;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&g.changed, &a);
    pthread_condattr_destroy(&a);
    if (pthread_create(&g.sender, NULL, sender, NULL)) return "No thread for the sound";
    g.open = 1;
    return NULL;
}

int sd_speaker_say(const char *data, sd_type type, const sd_settings *settings)
{
    sd_utterance *u;
    int32_t r = ERR_BUSY;
    int k;

    if (g.next_group > 0x7F000000) g.next_group = FIRST_GROUP;
    u = sd_utterance_new(data, type, settings, g.next_group);
    if (!u) return -1;
    g.next_group = u->actions[u->n_actions - 1].group + 1;

    pthread_mutex_lock(&g.lock);
    while (g.u) pthread_cond_wait(&g.changed, &g.lock); /* the last message's end */
    queue_clear();
    g.u = u;
    g.go = g.stop = g.pause = g.dropping = 0;
    pthread_mutex_unlock(&g.lock);

    for (k = 0; k < BUSY_TRIES && r == ERR_BUSY; ++k)
        r = oo_tts_append(g.channel, u->n_params, u->params, u->count, u->text ? u->text : (const uint16_t *)u"");
    if (!r) {
        r = ERR_BUSY;
        for (k = 0; k < BUSY_TRIES && r == ERR_BUSY; ++k) r = oo_tts_speak_append(g.channel);
    }
    if (r) {
        sd_log("the engine refused a message (error %d)", (int)r);
        pthread_mutex_lock(&g.lock);
        g.u = NULL;
        g.dropping = 1;
        queue_clear();
        pthread_mutex_unlock(&g.lock);
        oo_tts_mute(g.channel);
        sd_utterance_free(u);
        return -1;
    }
    return 0;
}

void sd_speaker_go(void)
{
    pthread_mutex_lock(&g.lock);
    g.go = 1;
    pthread_cond_broadcast(&g.changed);
    pthread_mutex_unlock(&g.lock);
}

void sd_speaker_stop(void)
{
    pthread_mutex_lock(&g.lock);
    if (!g.u) {
        pthread_mutex_unlock(&g.lock);
        return;
    }
    g.stop = g.dropping = 1;
    pthread_cond_broadcast(&g.changed);
    pthread_mutex_unlock(&g.lock);
    oo_tts_mute(g.channel);
}

void sd_speaker_pause(void)
{
    pthread_mutex_lock(&g.lock);
    if (g.u) g.pause = 1;
    pthread_mutex_unlock(&g.lock);
}

void sd_speaker_close(void)
{
    struct timespec until;
    if (!g.open) return;
    pthread_mutex_lock(&g.lock);
    g.quit = 1;
    pthread_cond_broadcast(&g.changed);
    pthread_mutex_unlock(&g.lock);
    /* the sender's thread asks the channel things until it ends; if it is held
     * up by a server that reads no more, there is nobody to close it for */
    clock_gettime(CLOCK_REALTIME, &until);
    ++until.tv_sec;
    if (pthread_timedjoin_np(g.sender, NULL, &until)) _exit(0);
    oo_tts_close(g.channel);
    oo_tts_close_down();
    g.open = 0;
}
