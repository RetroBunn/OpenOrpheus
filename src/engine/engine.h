/* The engine thread and its start: the thread reads the settings and the
 * installed languages, then waits for its events and messages, ticking the
 * open channels every 25 milliseconds (5 while one is talking). */
#ifndef OO_ENGINE_ENGINE_H
#define OO_ENGINE_ENGINE_H

#include <stdint.h>

/* The engine thread's messages (PostThreadMessageW in the original). */
enum {
    OO_MSG_QUIT = 0x800A,  /* leave the loop and end */
    OO_MSG_CLOSED = 0x8014, /* wparam: a channel TTSClose is closing, to tick no more */
    OO_MSG_MUTED = 0x801E,  /* wparam: a channel TTSMute silenced, to reset */
    OO_MSG_TICK = 0x8028    /* tick the channels now */
};

/* Start the engine thread, wait for it to read its settings, then make the
 * voice list: 0, or 18 (no thread), 14 (the original's licence refused it)
 * or 8 (no languages or no voices). Once it runs, 0 at once. When the thread
 * never gets ready the original leaves its handle, so every later start
 * fails with 18; when it refuses, the thread goes on. A3s.dll 0x23406940. */
int32_t oo_engine_start(void);

/* The engine thread itself (the platform runs it): its exit code, 0, or
 * 1001 when its events cannot be made. A3s.dll 0x234064F0. */
uint32_t oo_engine_thread(void);

/* Tick the open channels from `first` up to `limit`, each whose lock is
 * free at once and which TTSClose has not let go; *ms becomes the next
 * wait: 25, or 5 when one of them is talking. A3s.dll 0x23406280. */
void oo_engine_tick(uint32_t first, uint32_t limit, uint32_t *ms);

#endif
