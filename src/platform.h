/*
 * platform.h - services the engine needs from its host.
 *
 * Everything in src/ is portable C; anything that touches the operating
 * system goes through these functions. They are implemented outside src/:
 *   - hybrid/hybrid.c: on Windows, calling the same things the original
 *     does (including the original's audio libraries);
 *   - platform/null.c: no audio device, no timer, no debug output; enough
 *     for the callback audio method, which is what the corpus uses.
 * Only oo_plat_time affects the samples a client receives through the
 * callback: it seeds the formant voices' noise.
 */
#ifndef OO_PLATFORM_H
#define OO_PLATFORM_H

#include <stdint.h>

#include "engine/channel.h"

/* "No handle" for file handles (the operating system's -1). */
#define OO_NO_HANDLE ((void *)(intptr_t)-1)

#ifdef __cplusplus
extern "C" {
#endif

struct oo_product;

/* Millisecond tick counter (GetTickCount): a debug message, and the time
 * text arrived (TTSAppendInContext). */
uint32_t oo_plat_ticks(void);

/* Debug output (OutputDebugString). */
void oo_plat_debug(const char *text);

/* The clock, seconds since 1970 (the runtime's time()). The formant
 * synthesiser seeds rand() with it when a channel opens. The hybrid calls
 * the original's own time(), which the harness fixes during TTSOpen. */
int64_t oo_plat_time(void);

/* Memory for an engine object (the runtime's operator new), NULL if there
 * is none. The hybrid takes it from the original's heap, which frees it. */
void *oo_plat_new(uint32_t size);

/* The runtime's malloc and realloc, which the engine's growable buffer
 * uses (src/common/buffer.c). NULL when there is no memory. */
void *oo_plat_malloc(uint32_t size);
void *oo_plat_realloc(void *p, uint32_t size);

/* Give back memory from oo_plat_new (the original frees its objects with
 * the runtime's free). The hybrid returns it to the original's heap. */
void oo_plat_free(void *p);

/* Files, as the engine reads them: mapped into memory, read only.
 *   find: look a path up (FindFirstFileW); a handle for find_close, or
 *         OO_NO_HANDLE when there is nothing; *is_dir set for a directory.
 *   open: open a file to read, shared for reading (CreateFileW), or
 *         OO_NO_HANDLE.
 *   map:  a read-only mapping of all of an open file (CreateFileMappingW),
 *         or NULL.
 *   view: all of a mapping in memory (MapViewOfFile), or NULL.
 *   unmap, close: UnmapViewOfFile, CloseHandle.
 *   file_size: an open file's size, its low 32 bits (GetFileSize).
 * Paths are wide-character strings. */
void *oo_plat_find(const uint16_t *path, uint8_t *is_dir);
void oo_plat_find_close(void *find);
void *oo_plat_open(const uint16_t *path);
void *oo_plat_map(void *file);
const void *oo_plat_view(void *mapping);
void oo_plat_unmap(const void *view);
void oo_plat_close(void *handle);
uint32_t oo_plat_file_size(void *file);

/* A folder's entries (FindFirstFileW, FindNextFileW): the first matching
 * a pattern with wildcards (? and *, the system's rules), and the next.
 * Each gives the entry's attributes (0x10 a directory) and its name, up to
 * 260 characters with the terminator. find_first: a handle for find_next
 * and find_close, or OO_NO_HANDLE; find_next: 0 when there are no more. */
void *oo_plat_find_first(const uint16_t *pattern, uint32_t *attributes, uint16_t name[260]);
uint8_t oo_plat_find_next(void *find, uint32_t *attributes, uint16_t name[260]);

/* Read up to n bytes from an open file (ReadFile): 0 when the read fails;
 * *got the bytes read. */
uint8_t oo_plat_read(void *file, void *buf, uint32_t n, uint32_t *got);

/* Files the engine writes: create one to write, replacing any (CreateFileW
 * with GENERIC_WRITE, no sharing, CREATE_ALWAYS), or OO_NO_HANDLE; write
 * to it (WriteFile: 0 when it fails, *written the bytes written); delete
 * one (DeleteFileW). */
void *oo_plat_create(const uint16_t *path);
uint8_t oo_plat_write(void *file, const void *buf, uint32_t n, uint32_t *written);
void oo_plat_delete(const uint16_t *path);

/* The voice data's lock made (operator new and InitializeCriticalSection)
 * or NULL, and deleted (DeleteCriticalSection and free). */
void *oo_plat_lock_new(void);
void oo_plat_lock_delete(void *lock);

/* 0 when a file Orpheus.dll beside the engine marks the formant-only
 * edition, whose voice list leaves out the natural voices; 1 otherwise
 * (A3s.dll 0x234249C0). The standalone engine has no editions: 1. */
uint8_t oo_plat_all_voices(void);

/* The languages' folders (folder, ending in a backslash) are about to be
 * listed, and each language and voice file in them opened, one after
 * another. OpenOrpheus's own, a chance to have them opened sooner; nothing
 * the engine reads or the order it reads it in depends on it. */
void oo_plat_languages_ahead(const uint16_t *folder);

/* 1 for the original's synthesis exactly (Orpheus 3.06, sample for sample),
 * 0 for OpenOrpheus's improvements to it, which change samples: a formant
 * voice's pitch period never ends in a chunk of one sample, which buzzed
 * (src/synth/fsynth.c, oo_fs_source), and an utterance whose first pitch is
 * below 64 Hz speaks, where the original says it talks and is silent for ever
 * (src/engine/output.c, oo_channel_emit), and the natural voices join their
 * recordings over several pitch periods (src/synth/smooth.c). The hybrid and
 * the test tools are exact; the standalone engine improves unless its settings
 * ask for the exact synthesis. */
uint8_t oo_plat_exact_synthesis(void);

/* 1 to give the installed voices in the users' list their own numbers back
 * (restore_keys, src/engine/voicedata.c); 0 to leave them, as the original does. */
uint8_t oo_plat_keeps_voice_keys(void);

/* 1 for a space character from 256 up, as the system classes it
 * (GetStringTypeW, C1_SPACE): the C runtime's wcstoul skips them. */
uint8_t oo_plat_is_space(uint16_t c);

/* The store the engine reads its settings from at start-up, once: open it
 * (NULL when there is none), read a value as RegQueryValueExW does (into
 * data, with *size bytes of room: a value that fits is read and *size
 * becomes its size, one that does not is not read, *size becomes its size
 * and the result is 234; a missing one leaves both and gives 2), close it.
 * The original's is the registry key HKEY_CURRENT_USER itself: it opens it
 * by a name it never sets (A3s.dll 0x2347D6EC, NULL). OpenOrpheus's own
 * store must be distinct from any commercial Orpheus's, so as never to
 * read or change theirs. */
void *oo_plat_settings_open(void);
int32_t oo_plat_settings_query(void *store, const uint16_t *name, void *data, uint32_t *size);
void oo_plat_settings_close(void *store);

/* The engine's own folder, without a final backslash (GetModuleFileNameW
 * cut at its last backslash, A3s.dll 0x23424970): 0, the path unchanged
 * or cut short, when there is none. */
uint8_t oo_plat_engine_folder(uint16_t path[260]);

/* The folder the engine keeps its settings and the users' lexicons under,
 * made if it is missing: 0 when there is none. The original's is
 * %APPDATA%\Orpheus (SHGetFolderPathW, then CreateDirectoryW).
 * OpenOrpheus's own must be distinct from any commercial Orpheus's.
 * Make a folder (CreateDirectoryW: nothing when it is there or cannot be). */
uint8_t oo_plat_user_folder(uint16_t path[262]);
void oo_plat_make_folder(const uint16_t *path);

/* The audio driver of one kind (0 Wave Out, 1 DirectSound): load it,
 * unloading the one loaded before (0 when it cannot be); have it list its
 * devices (0 when it cannot: it stays loaded); unload it. The original's
 * are OrpABF.dll and OrpDSF.dll beside the engine, and their AudioEnum. */
uint8_t oo_plat_audio_driver_open(int32_t kind);
uint8_t oo_plat_audio_driver_list(int32_t kind, void *list);
void oo_plat_audio_driver_close(int32_t kind);

/* The prompts' files (src/engine/prompts.c): whether a file is there
 * (GetFileAttributesW); make one that holds only a UTF-16 byte-order mark,
 * which the original asks for even when it cannot be made (CreateFileW,
 * refused when it is there; WriteFile; CloseHandle); write a key's value
 * into a section of one (WritePrivateProfileStringW); read a key's value
 * into out, at most size characters with its end, or def when there is
 * none: the characters given (GetPrivateProfileStringW). And the user's
 * locale, a Windows LCID (GetUserDefaultLCID). */
uint8_t oo_plat_file_exists(const uint16_t *path);
void oo_plat_profile_new(const uint16_t *path);
void oo_plat_profile_write(const uint16_t *section, const uint16_t *key, const uint16_t *value, const uint16_t *path);
/* Every value of the file oo_plat_profile_new made is written.
 * OpenOrpheus's own: a platform may keep them until then. */
void oo_plat_profile_done(const uint16_t *path);
uint32_t oo_plat_profile_read(const uint16_t *section, const uint16_t *key, const uint16_t *def, uint16_t *out,
                              uint32_t size, const uint16_t *path);
uint32_t oo_plat_user_locale(void);

/* The system's platform (GetVersionExW's dwPlatformId: 2 for Windows NT),
 * which picks one of two messages. */
int32_t oo_plat_os_platform(void);

/* Tell the user something (MessageBoxW with no owner, of this type). */
void oo_plat_alert(const uint16_t *text, const uint16_t *caption, uint32_t type);
void oo_plat_beep(void); /* MessageBeep(MB_ICONEXCLAMATION) */

/* The engine thread (src/engine/engine.c): start it (CreateThread, running
 * oo_engine_thread) unless it has a handle already: 0 when it has one or
 * cannot be started. The handle stays until oo_plat_engine_join. */
uint8_t oo_plat_engine_thread_start(void);

/* On the engine thread: its message queue and its windows' class made
 * (PeekMessageW, RegisterClassW); its two windows (CreateWindowExW, the
 * second titled after the install description); its two events, 0 and 1
 * (CreateEventW: 0 when one cannot be made); everything let go at its end,
 * the messages left dropped first. The original's class and windows are
 * "Orpheus TTS"; OpenOrpheus's own must be distinct from any commercial
 * Orpheus's. */
void oo_plat_engine_thread_open(void);
void oo_plat_engine_windows(void);
uint8_t oo_plat_engine_event_new(int32_t k);
void oo_plat_engine_thread_close(void);

/* Wait at most ms for either event or a message (MsgWaitForMultipleObjects:
 * 0 or 1 for an event, 2 for a message, 258 when the time is up, anything
 * else when the wait fails), then answer a message another thread is
 * sending (InSendMessage, ReplyMessage); take the next message (PeekMessageW:
 * 0 when there is none); hand the last one taken to its window
 * (TranslateMessage, DispatchMessageW). */
uint32_t oo_plat_engine_wait(uint32_t ms);
uint8_t oo_plat_engine_message(uint32_t *message, uint32_t *wparam);
void oo_plat_engine_dispatch(void);

/* The install description (what TTSGetInstallDesc gives, A3s.dll
 * 0x2347FAB8, src/engine/install.h), filled when the engine thread starts.
 * The original checks its licence there (A3s.dll 0x23422AC0) and from then
 * on watches it (a timer, and its configuration program's activation when it
 * is not activated, 0x23428790); oo_plat_engine_thread_close stops the watch.
 * OpenOrpheus has no licence: its platforms fill the record with
 * oo_install_desc_activated, as the activated original's is (mode 1, state
 * 3, the settings store read), and keep no watch. */
void oo_plat_install_desc_fill(void);
void oo_plat_install_watch_start(void);

/* What the record is filled from. A module's file, the full path
 * (GetModuleFileNameW, 260 characters); a path in its short form, in place
 * (GetShortPathNameW, 260); the product's details as its installer recorded
 * them, 0 when it did not (the original reads Meridian One's key under
 * HKEY_CURRENT_USER, the one for the edition the module is: A3s.dll
 * 0x234249C0, 0x234011C0; OpenOrpheus reads none); and the licence's library
 * let go (0x234281E0; OpenOrpheus has none). */
void oo_plat_module_path(void *module, uint16_t path[260]);
void oo_plat_short_path(uint16_t path[260]);
uint8_t oo_plat_product_read(void *module, struct oo_product *product);
void oo_plat_licence_reset(void);

/* Take and drop a lock (EnterCriticalSection and LeaveCriticalSection).
 * The voice data's lock is the original's (src/engine/pending.h). */
void oo_plat_lock(void *lock);
void oo_plat_unlock(void *lock);

/* The channel's lock: a semaphore made taken (CreateSemaphoreW, count 0
 * of 1) and released (ReleaseSemaphore; returns its result). */
void *oo_plat_semaphore_new(void);
int32_t oo_plat_semaphore_release(void *semaphore);

/* Wait up to `ms` milliseconds for the semaphore (WaitForSingleObject): 1
 * when it was taken. */
uint8_t oo_plat_semaphore_wait(void *semaphore, uint32_t ms);

/* The engine thread (still the original's): a message to its message
 * loop (PostThreadMessageW, when the thread exists), and its event set
 * (SetEvent, when there is one). */
void oo_plat_engine_post(uint32_t message, uint32_t wparam);
void oo_plat_engine_signal(void);

/* Store a value where another thread reads it (InterlockedExchange), and
 * wait (Sleep). */
void oo_plat_exchange(volatile int32_t *target, int32_t value);
void oo_plat_sleep(uint32_t ms);

/* The original's checks for a debugger (copy protection): whether one is
 * seen (TTSReadStatus then fails with 18), and refusing to run under one,
 * which ends the process; `variant` 0 is TTSDescParams's and
 * TTSGetInstallDesc's (A3s.dll 0x2342AA10), 1 TTSReadStatus's
 * (0x234027F0). The hybrid runs the original's; elsewhere there is none. */
uint8_t oo_plat_debugger_seen(void);
void oo_plat_refuse_debugger(int32_t variant);

/* Closing: the engine thread's timer killed (0x23407980, the original's),
 * and the engine thread waited for, at most `ms` milliseconds, and its
 * handle closed. */
void oo_plat_engine_kill_timer(void);
void oo_plat_engine_join(uint32_t ms);

/* The configuration program, which TTSConfig and TTSDialog open: whether
 * this process is that program (A3s.dll 0x23424DB0); bringing its window
 * forward when one is open (FindWindowW "OCONFIG", then 0x23402570), and
 * whether one was; and running it from the engine's folder with a switch
 * such as "-about", waiting for it to end, with its exit code (0x23424B90;
 * 0 when it did not start). The original's is Oconfig.exe, whose window's
 * class and title are both "OCONFIG"; the hybrid still runs it.
 * OpenOrpheus's own will be OpenOConfig.exe, and its window's class and
 * title "OpenOConfig", so that it never clashes with a commercial
 * release's Oconfig.exe installed beside it: neither raises the other's
 * window or takes the other's file. */
uint8_t oo_plat_config_is_host(void);
uint8_t oo_plat_config_raise(void);
void oo_plat_config_run(const char *option, uint32_t *exit_code);

/* Run fn(arg) and return what it returns, or `failed` when it raises an
 * exception: the original's API functions catch any (__try/__except) and
 * return an error. Where there are no such exceptions, fn just runs. */
int32_t oo_plat_guarded(int32_t (*fn)(void *), void *arg, int32_t failed);

/* The internal audio device's library (audio method 0; the engine's side
 * is src/engine/device.c). Load the library of one kind (0 Wave Out, 1
 * DirectSound), letting go of the one loaded before: 0 when it cannot be.
 * Keep the system's error when no library could be loaded (the original
 * keeps it, and nothing reads it). Take its five functions (version, open,
 * close, write, status): 0 when one is missing, and then none is kept
 * (with the system's error, likewise). Let go of its functions; let go
 * of the library. The original's are OrpABF.dll and OrpDSF.dll in the
 * engine's folder, with their AudioVersion, AudioOpen, AudioClose,
 * AudioOut and AudioQuery (A3s.dll 0x234012D0, 0x23401210, 0x234248F0).
 * OpenOrpheus's own device needs neither library. */
uint8_t oo_plat_device_library_load(int32_t kind);
void oo_plat_device_library_error(void);
uint8_t oo_plat_device_library_bind(void);
void oo_plat_device_library_unbind(void);
void oo_plat_device_library_free(void);

/* The library's functions, called only while they are held. Its version
 * (0x0002xxxx for the engine to take it). Open the device at a rate (0
 * when it is open); close it. Write n samples with their marks (0 when it
 * took them; no samples and one mark of type 4 stop it). Its status:
 * status[0..4]; status[0] bit 4 = hold, status[2] = last index mark played. */
uint32_t oo_plat_device_version(void);
int32_t oo_plat_device_open(int32_t rate);
void oo_plat_device_close(void);
int32_t oo_plat_device_write(const int16_t *pcm, int32_t n, const oo_device_mark *marks, int32_t nmarks);
void oo_plat_device_status(int32_t status[5]);

#ifdef __cplusplus
}
#endif

#endif /* OO_PLATFORM_H */
