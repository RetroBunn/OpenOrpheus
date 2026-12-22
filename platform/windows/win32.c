/*
 * win32.c - the hooks of src/platform.h that are plain Win32: memory, time,
 * files, the prompts' files and the locale, locks and semaphores. Shared by
 * OpenOrpheus.dll (windows.c has the rest) and OpenOConfig.exe, which
 * compiles the engine's voice lists (src/engine/voicedata.c) as the
 * original's configuration program carries its own copy of them.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"

/* ---- memory, time, debugging ---- */

void *oo_plat_new(uint32_t size) { return malloc(size); }
void *oo_plat_malloc(uint32_t size) { return malloc(size); }
void *oo_plat_realloc(void *p, uint32_t size) { return realloc(p, size); }
void oo_plat_free(void *p) { free(p); }

int64_t oo_plat_time(void)
{
    FILETIME ft;
    ULARGE_INTEGER t;
    GetSystemTimeAsFileTime(&ft);
    t.LowPart = ft.dwLowDateTime;
    t.HighPart = ft.dwHighDateTime;
    return (int64_t)((t.QuadPart - 116444736000000000ULL) / 10000000ULL);
}

uint32_t oo_plat_ticks(void) { return GetTickCount(); }
void oo_plat_sleep(uint32_t ms) { Sleep(ms); }
void oo_plat_debug(const char *text) { OutputDebugStringA(text); }
void oo_plat_exchange(volatile int32_t *target, int32_t value) { InterlockedExchange((volatile LONG *)target, value); }

/* ---- files ---- */

void *oo_plat_find(const uint16_t *path, uint8_t *is_dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((LPCWSTR)path, &fd);
    *is_dir = (uint8_t)(h != INVALID_HANDLE_VALUE && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY));
    return h == INVALID_HANDLE_VALUE ? OO_NO_HANDLE : (void *)h;
}

void oo_plat_find_close(void *find) { FindClose((HANDLE)find); }

void *oo_plat_find_first(const uint16_t *pattern, uint32_t *attributes, uint16_t name[260])
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((LPCWSTR)pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return OO_NO_HANDLE;
    *attributes = fd.dwFileAttributes;
    memcpy(name, fd.cFileName, sizeof fd.cFileName);
    return (void *)h;
}

uint8_t oo_plat_find_next(void *find, uint32_t *attributes, uint16_t name[260])
{
    WIN32_FIND_DATAW fd;
    if (!FindNextFileW((HANDLE)find, &fd)) return 0;
    *attributes = fd.dwFileAttributes;
    memcpy(name, fd.cFileName, sizeof fd.cFileName);
    return 1;
}

void *oo_plat_open(const uint16_t *path)
{
    return CreateFileW((LPCWSTR)path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
}

void *oo_plat_create(const uint16_t *path)
{
    return CreateFileW((LPCWSTR)path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

uint8_t oo_plat_read(void *file, void *buf, uint32_t n, uint32_t *got)
{
    DWORD read = 0;
    const BOOL ok = ReadFile((HANDLE)file, buf, n, &read, NULL);
    *got = read;
    return (uint8_t)(ok != 0);
}

uint8_t oo_plat_write(void *file, const void *buf, uint32_t n, uint32_t *written)
{
    DWORD done = 0;
    const BOOL ok = WriteFile((HANDLE)file, buf, n, &done, NULL);
    *written = done;
    return (uint8_t)(ok != 0);
}

void oo_plat_delete(const uint16_t *path) { DeleteFileW((LPCWSTR)path); }
void *oo_plat_map(void *file) { return CreateFileMappingW((HANDLE)file, NULL, PAGE_READONLY, 0, 0, NULL); }
const void *oo_plat_view(void *mapping) { return MapViewOfFile((HANDLE)mapping, FILE_MAP_READ, 0, 0, 0); }
void oo_plat_unmap(const void *view) { UnmapViewOfFile(view); }
void oo_plat_close(void *handle) { CloseHandle(handle); }
uint32_t oo_plat_file_size(void *file) { return GetFileSize((HANDLE)file, NULL); }
uint8_t oo_plat_file_exists(const uint16_t *path) { return GetFileAttributesW((LPCWSTR)path) != INVALID_FILE_ATTRIBUTES; }
void oo_plat_make_folder(const uint16_t *path) { CreateDirectoryW((LPCWSTR)path, NULL); }

/* ---- the languages' files opened ahead ---- */

/* An antivirus checks each file the first time anything opens it, which
 * takes several milliseconds a file, most of them waiting: 2 or 3 seconds
 * for the 270 files of the languages and voices opened one after another,
 * before the first word or OpenOConfig's window, and a third of a second
 * for eight at a time. Files already checked cost next to nothing. */
#define AHEAD_THREADS 8

typedef struct ahead_files {
    WCHAR (*paths)[MAX_PATH];
    LONG count, room;
    volatile LONG next;
} ahead_files;

static DWORD WINAPI ahead_thread(void *arg)
{
    ahead_files *const a = (ahead_files *)arg;
    for (;;) {
        const LONG k = InterlockedIncrement(&a->next) - 1;
        HANDLE file, mapping;
        if (k >= a->count) return 0;
        file = CreateFileW(a->paths[k], GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE) continue;
        mapping = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL); /* as the engine opens it */
        if (mapping) CloseHandle(mapping);
        CloseHandle(file);
    }
}

/* the files of <folder><language>\\<pattern> added */
static void ahead_add(ahead_files *a, const WCHAR *folder, const WCHAR *language, const WCHAR *pattern)
{
    WCHAR path[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if (wcslen(folder) + wcslen(language) + wcslen(pattern) + 2 > MAX_PATH) return;
    wsprintfW(path, L"%s%s\\%s", folder, language, pattern);
    h = FindFirstFileW(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (wcslen(folder) + wcslen(language) + wcslen(fd.cFileName) + 2 > MAX_PATH) continue;
        if (a->count == a->room) {
            const LONG room = a->room ? a->room * 2 : 512;
            void *const p = realloc(a->paths, (size_t)room * sizeof a->paths[0]);
            if (!p) break;
            a->paths = (WCHAR(*)[MAX_PATH])p;
            a->room = room;
        }
        wsprintfW(a->paths[a->count++], L"%s%s\\%s", folder, language, fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

void oo_plat_languages_ahead(const uint16_t *folder)
{
    const WCHAR *const base = (const WCHAR *)folder;
    ahead_files a;
    WCHAR pattern[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h, threads[AHEAD_THREADS];
    DWORD n = 0, k;

    if (wcslen(base) + 6 > MAX_PATH) return;
    memset(&a, 0, sizeof a);
    wsprintfW(pattern, L"%s?????", base);
    h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        ahead_add(&a, base, fd.cFileName, L"*.tts");
        ahead_add(&a, base, fd.cFileName, L"*.vcx");
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (k = 0; k < AHEAD_THREADS && (LONG)k < a.count; ++k) {
        threads[n] = CreateThread(NULL, 0, ahead_thread, &a, 0, NULL);
        if (threads[n]) ++n;
    }
    if (n) WaitForMultipleObjects(n, threads, TRUE, INFINITE);
    for (k = 0; k < n; ++k) CloseHandle(threads[k]);
    free(a.paths);
}

/* ---- the prompts' files and the locale ---- */

/* The original writes a new prompts file a message at a time with
 * WritePrivateProfileStringW, which opens the file and writes it anew each
 * time: some 200 times, and an antivirus looks at each, 2 seconds in all the
 * first time the engine starts after an install. Here the file is made in
 * memory and written once, the same bytes. */
static struct {
    HANDLE file;    /* the file being made; NULL when none is */
    WCHAR *text;
    size_t count, room;
    WCHAR section[32];
} g_profile;

static void profile_add(const WCHAR *s)
{
    const size_t n = wcslen(s);
    if (g_profile.count + n > g_profile.room) {
        const size_t room = (g_profile.count + n) * 2 + 8192;
        WCHAR *const p = (WCHAR *)realloc(g_profile.text, room * sizeof *p);
        if (!p) return;
        g_profile.text = p;
        g_profile.room = room;
    }
    memcpy(g_profile.text + g_profile.count, s, n * sizeof *s);
    g_profile.count += n;
}

void oo_plat_profile_new(const uint16_t *path)
{
    const HANDLE file = CreateFileW((LPCWSTR)path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    memset(&g_profile, 0, sizeof g_profile);
    if (file == INVALID_HANDLE_VALUE) return;
    g_profile.file = file;
    profile_add(L"\xFEFF");
}

void oo_plat_profile_write(const uint16_t *section, const uint16_t *key, const uint16_t *value, const uint16_t *path)
{
    (void)path;
    if (!g_profile.file) return;
    if (wcscmp(g_profile.section, (LPCWSTR)section)) {
        /* a blank line before the first section only, as Windows writes them */
        profile_add(g_profile.section[0] ? L"[" : L"\r\n[");
        profile_add((LPCWSTR)section);
        profile_add(L"]\r\n");
        lstrcpynW(g_profile.section, (LPCWSTR)section, 32);
    }
    profile_add((LPCWSTR)key);
    profile_add(L"=");
    profile_add((LPCWSTR)value);
    profile_add(L"\r\n");
}

void oo_plat_profile_done(const uint16_t *path)
{
    DWORD written = 0;
    (void)path;
    if (!g_profile.file) return;
    WriteFile(g_profile.file, g_profile.text, (DWORD)(g_profile.count * sizeof *g_profile.text), &written, NULL);
    CloseHandle(g_profile.file);
    free(g_profile.text);
    memset(&g_profile, 0, sizeof g_profile);
}

uint32_t oo_plat_profile_read(const uint16_t *section, const uint16_t *key, const uint16_t *def, uint16_t *out,
                              uint32_t size, const uint16_t *path)
{
    return GetPrivateProfileStringW((LPCWSTR)section, (LPCWSTR)key, (LPCWSTR)def, (LPWSTR)out, size, (LPCWSTR)path);
}

uint32_t oo_plat_user_locale(void) { return GetUserDefaultLCID(); }

uint8_t oo_plat_is_space(uint16_t c)
{
    WORD type = 0;
    if (!GetStringTypeW(CT_CTYPE1, (LPCWCH)&c, 1, &type)) type = 0;
    return (uint8_t)((type & C1_SPACE) != 0);
}

/* ---- locks ---- */

void *oo_plat_lock_new(void)
{
    CRITICAL_SECTION *cs = (CRITICAL_SECTION *)malloc(sizeof *cs);
    if (cs) InitializeCriticalSection(cs);
    return cs;
}

void oo_plat_lock_delete(void *lock)
{
    DeleteCriticalSection((CRITICAL_SECTION *)lock);
    free(lock);
}

void oo_plat_lock(void *lock) { EnterCriticalSection((CRITICAL_SECTION *)lock); }
void oo_plat_unlock(void *lock) { LeaveCriticalSection((CRITICAL_SECTION *)lock); }
void *oo_plat_semaphore_new(void) { return CreateSemaphoreW(NULL, 0, 1, NULL); }
int32_t oo_plat_semaphore_release(void *semaphore) { return ReleaseSemaphore((HANDLE)semaphore, 1, NULL); }

uint8_t oo_plat_semaphore_wait(void *semaphore, uint32_t ms)
{
    return WaitForSingleObject((HANDLE)semaphore, ms) == WAIT_OBJECT_0;
}
