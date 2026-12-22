/*
 * windows.c - src/platform.h on Windows, for OpenOrpheus.dll: the engine on
 * its own, without A3s.dll or DNA.dll.
 *
 * What the hybrid takes from the original, this does itself, under
 * OpenOrpheus's own names, so that it never meets a commercial Orpheus
 * installed beside it: its settings key is HKEY_CURRENT_USER\Software\
 * OpenOrpheus, its settings folder %APPDATA%\OpenOrpheus, its windows'
 * class and title "OpenOrpheus", and its configuration program
 * OpenOConfig.exe, whose window is "OpenOConfig". There is no licence and
 * no debugger check: the install description says what an activated copy's
 * does.
 *
 * The time comes from GetSystemTimeAsFileTime and the user's folder from
 * SHGetFolderPathW, both imported, as the original's are, so that the
 * harness can fix the one and move the other the same way for both.
 *
 * The internal audio device (audio method 0) and the audio drivers' lists
 * of devices are audio.c, on WASAPI. Not here yet: OpenOConfig.exe.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "platform.h"

#include "engine/engine.h"
#include "engine/install.h"
#include "engine/pending.h"
#include "windows_platform.h"

#define OO_NAME L"OpenOrpheus"
#define OO_SETTINGS_KEY L"Software\\OpenOrpheus"
#define OO_USER_FOLDER L"\\OpenOrpheus"
#define OO_CONFIG_EXE L"OpenOConfig.exe"
#define OO_CONFIG_WINDOW L"OpenOConfig"

HINSTANCE g_oo_module; /* set by DllMain */

/* ---- the plain Win32 hooks (memory, time, files, the prompts' files, locks)
 * are win32.c's, which OpenOConfig.exe shares ---- */

int32_t oo_plat_guarded(int32_t (*fn)(void *), void *arg, int32_t failed)
{
    __try {
        return fn(arg);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return failed;
    }
}

/* No copy protection. */
uint8_t oo_plat_debugger_seen(void) { return 0; }
void oo_plat_refuse_debugger(int32_t variant) { (void)variant; }

/* ---- the engine's folders, settings and editions ---- */

/* Whether folder\Language is a folder. */
static int has_language_folder(const wchar_t *folder)
{
    wchar_t probe[MAX_PATH + 16];
    DWORD a;
    if (lstrlenW(folder) > MAX_PATH - 10) return 0;
    lstrcpyW(probe, folder);
    lstrcatW(probe, L"\\Language");
    a = GetFileAttributesW(probe);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* 0x23424970's way: the module's file cut at its last backslash. OpenOrpheus's
 * own addition: when that folder has no Language folder and the one above it
 * has, the one above it. The SAPI version installs the 64-bit engine in a
 * folder below the 32-bit one, and both read the one copy of the voices
 * (docs/sapi.md). */
uint8_t oo_plat_engine_folder(uint16_t path[260])
{
    const DWORD n = GetModuleFileNameW(g_oo_module, (LPWSTR)path, 260);
    wchar_t *slash;
    if (n == 260 ? GetLastError() == ERROR_INSUFFICIENT_BUFFER : n == 0) return 0;
    slash = wcsrchr((wchar_t *)path, L'\\');
    if (slash) *slash = 0;
    if (!has_language_folder((const wchar_t *)path)) {
        slash = wcsrchr((wchar_t *)path, L'\\');
        if (slash) {
            *slash = 0;
            if (!has_language_folder((const wchar_t *)path)) *slash = L'\\';
        }
    }
    return 1;
}

uint8_t oo_plat_user_folder(uint16_t path[262])
{
    if (SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, (LPWSTR)path) < 0) return 0;
    lstrcatW((LPWSTR)path, OO_USER_FOLDER);
    CreateDirectoryW((LPCWSTR)path, NULL);
    return 1;
}

void *oo_plat_settings_open(void)
{
    HKEY key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, OO_SETTINGS_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS) return NULL;
    return key;
}

int32_t oo_plat_settings_query(void *store, const uint16_t *name, void *data, uint32_t *size)
{
    DWORD n = *size;
    const LSTATUS r = RegQueryValueExW((HKEY)store, (LPCWSTR)name, NULL, NULL, (LPBYTE)data, &n);
    *size = n;
    return (int32_t)r;
}

void oo_plat_settings_close(void *store) { RegCloseKey((HKEY)store); }

/* OpenOrpheus's improvements to the synthesis, unless the settings key's
 * ExactSynthesis is not 0 (a 2-byte binary value, as the configuration
 * program writes its numbers, or a DWORD). */
uint8_t oo_plat_keeps_voice_keys(void) { return 1; }

uint8_t oo_plat_exact_synthesis(void)
{
    HKEY key = NULL;
    DWORD value = 0, size = sizeof value;
    LSTATUS r;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, OO_SETTINGS_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS) return 0;
    r = RegQueryValueExW(key, L"ExactSynthesis", NULL, NULL, (LPBYTE)&value, &size);
    RegCloseKey(key);
    return (uint8_t)(r == ERROR_SUCCESS && value != 0);
}

/* One edition, with every voice. */
uint8_t oo_plat_all_voices(void) { return 1; }

int32_t oo_plat_os_platform(void)
{
    OSVERSIONINFOW v;
    memset(&v, 0, sizeof v);
    v.dwOSVersionInfoSize = sizeof v;
#pragma warning(suppress : 4996) /* only the platform's id, which is 2 on every Windows NT */
    if (!GetVersionExW(&v)) return VER_PLATFORM_WIN32_NT;
    return (int32_t)v.dwPlatformId;
}

void oo_plat_alert(const uint16_t *text, const uint16_t *caption, uint32_t type)
{
    MessageBoxW(NULL, (LPCWSTR)text, (LPCWSTR)caption, type);
}

void oo_plat_beep(void) { MessageBeep(MB_ICONEXCLAMATION); }

/* The audio drivers' lists of devices are audio.c's. */

/* ---- the install description: an activated copy's, no installer's record ---- */

void oo_plat_install_desc_fill(void) { oo_install_desc_activated(oo_global_install_desc(), g_oo_module); }
void oo_plat_install_watch_start(void) {}
void oo_plat_licence_reset(void) {}
void oo_plat_module_path(void *module, uint16_t path[260]) { GetModuleFileNameW((HMODULE)module, (LPWSTR)path, 260); }
void oo_plat_short_path(uint16_t path[260]) { GetShortPathNameW((LPCWSTR)path, (LPWSTR)path, 260); }

uint8_t oo_plat_product_read(void *module, struct oo_product *product)
{
    (void)module;
    (void)product;
    return 0;
}

/* The internal audio device (audio method 0) is audio.c's. */

/* ---- the engine thread ---- */

static HANDLE g_thread, g_events[2];
static DWORD g_thread_id;
static HWND g_windows[2];
static MSG g_msg; /* the thread's last message */

/* Windows 11 runs the threads of a process in the background (a screen
 * reader's, say: its windows are seldom in front) at "EcoQoS": on the
 * efficiency cores, at a low clock. The engine thread makes the audio a
 * player waits for, and the formant voices' synthesis needs the speed: in
 * NVDA, at EcoQoS, it made audio no faster than real time, and the speech
 * broke up. So the thread asks never to be throttled
 * (THREAD_POWER_THROTTLING_EXECUTION_SPEED, controlled and off: Windows 10
 * 1709 and later; before, nothing to ask). Between utterances it only
 * waits. */
typedef struct {
    ULONG Version, ControlMask, StateMask;
} oo_power_throttling_state;

static void never_throttled(void)
{
    typedef BOOL(WINAPI * set_info_fn)(HANDLE, int, LPVOID, DWORD);
    const HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    set_info_fn set_info = k32 ? (set_info_fn)(void *)GetProcAddress(k32, "SetThreadInformation") : NULL;
    oo_power_throttling_state state;
    if (!set_info) return;
    state.Version = 1;     /* THREAD_POWER_THROTTLING_CURRENT_VERSION */
    state.ControlMask = 1; /* THREAD_POWER_THROTTLING_EXECUTION_SPEED */
    state.StateMask = 0;   /* not throttled */
    set_info(GetCurrentThread(), 3 /* ThreadPowerThrottling */, &state, sizeof state);
}

static DWORD WINAPI engine_thread(LPVOID unused)
{
    (void)unused;
    never_throttled();
    return oo_engine_thread();
}

uint8_t oo_plat_engine_thread_start(void)
{
    if (g_thread) return 0;
    g_thread = CreateThread(NULL, 0, engine_thread, NULL, 0, &g_thread_id);
    return (uint8_t)(g_thread != NULL);
}

/* The thread's message queue made, and its windows' class (0x23406470's, without the licence's messages). */
void oo_plat_engine_thread_open(void)
{
    WNDCLASSW wc;
    MSG m;
    PeekMessageW(&m, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = g_oo_module;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = OO_NAME;
    if (!RegisterClassW(&wc)) MessageBeep(MB_ICONEXCLAMATION);
}

void oo_plat_engine_windows(void)
{
    int k;
    for (k = 0; k < 2; ++k)
        if (!g_windows[k])
            g_windows[k] = CreateWindowExW(0, OO_NAME, OO_NAME, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                           CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, g_oo_module, NULL);
}

uint8_t oo_plat_engine_event_new(int32_t k)
{
    g_events[k ? 1 : 0] = CreateEventW(NULL, FALSE, FALSE, NULL);
    return (uint8_t)(g_events[k ? 1 : 0] != NULL);
}

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

/* The engine thread's timer, high-resolution (Windows 10 1803 and later; NULL
 * before, or when it could not be made). */
static HANDLE g_wait_timer;
static int g_wait_timer_tried;

/* A wait of ms that lasts ms. The engine waits 5 ms between ticks while a
 * channel talks and makes at most one output buffer (1379 samples) a tick;
 * a plain timeout lasts until the system clock's next tick, 15.6 ms unless
 * some program in the process asked for a finer one, and a formant voice,
 * whose synthesis is slow through the software x87 model, then made audio
 * at less than twice real time: too close to the edge for a screen reader's
 * player. The timer ends the wait as the timeout would: it reports as one. */
uint32_t oo_plat_engine_wait(uint32_t ms)
{
    DWORD woke;
    if (!g_wait_timer_tried) {
        g_wait_timer_tried = 1;
        g_wait_timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }
    if (g_wait_timer && ms != INFINITE) {
        HANDLE handles[3];
        LARGE_INTEGER due;
        handles[0] = g_events[0];
        handles[1] = g_events[1];
        handles[2] = g_wait_timer;
        due.QuadPart = -(LONGLONG)ms * 10000; /* relative, in 100 ns */
        if (SetWaitableTimer(g_wait_timer, &due, 0, NULL, NULL, FALSE)) {
            woke = MsgWaitForMultipleObjects(3, handles, FALSE, ms + 50, QS_ALLINPUT);
            if (woke == WAIT_OBJECT_0 + 2)
                woke = WAIT_TIMEOUT; /* the timer */
            else if (woke == WAIT_OBJECT_0 + 3)
                woke = WAIT_OBJECT_0 + 2; /* a message */
            else
                CancelWaitableTimer(g_wait_timer);
            if (InSendMessage()) ReplyMessage(1);
            return woke;
        }
    }
    woke = MsgWaitForMultipleObjects(2, g_events, FALSE, ms, QS_ALLINPUT);
    if (InSendMessage()) ReplyMessage(1);
    return woke;
}

uint8_t oo_plat_engine_message(uint32_t *message, uint32_t *wparam)
{
    if (!PeekMessageW(&g_msg, NULL, 0, 0, PM_REMOVE | PM_NOYIELD)) return 0;
    *message = g_msg.message;
    *wparam = (uint32_t)g_msg.wParam;
    return 1;
}

void oo_plat_engine_dispatch(void)
{
    TranslateMessage(&g_msg);
    DispatchMessageW(&g_msg);
}

void oo_plat_engine_post(uint32_t message, uint32_t wparam)
{
    if (g_thread_id) PostThreadMessageW(g_thread_id, message, wparam, 0);
}

void oo_plat_engine_signal(void)
{
    if (g_events[1]) SetEvent(g_events[1]);
}

/* As the thread ends: its messages dropped, its events closed, the record
 * set up afresh when the licence's state was set (as the original does), its
 * windows and their class gone. */
void oo_plat_engine_thread_close(void)
{
    MSG m;
    int k;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE | PM_NOYIELD)) {
    }
    for (k = 0; k < 2; ++k)
        if (g_events[k]) {
            CloseHandle(g_events[k]);
            g_events[k] = NULL;
        }
    if (g_wait_timer) {
        CloseHandle(g_wait_timer);
        g_wait_timer = NULL;
    }
    g_wait_timer_tried = 0;
    if (oo_global_install_desc()->status) oo_install_desc_init(oo_global_install_desc(), g_oo_module);
    for (k = 1; k >= 0; --k)
        if (g_windows[k]) {
            DestroyWindow(g_windows[k]);
            g_windows[k] = NULL;
        }
    UnregisterClassW(OO_NAME, g_oo_module);
}

/* No licence timer to kill. */
void oo_plat_engine_kill_timer(void) {}

void oo_plat_engine_join(uint32_t ms)
{
    if (!g_thread) return;
    WaitForSingleObject(g_thread, ms);
    CloseHandle(g_thread);
    g_thread = NULL;
    g_thread_id = 0;
}

/* ---- the configuration program: OpenOConfig.exe beside the engine ---- */

uint8_t oo_plat_config_is_host(void)
{
    WCHAR name[MAX_PATH];
    const wchar_t *slash;
    if (!GetModuleFileNameW(NULL, name, MAX_PATH)) return 0;
    slash = wcsrchr(name, L'\\');
    return (uint8_t)(_wcsicmp(OO_CONFIG_EXE, slash ? slash + 1 : name) == 0);
}

uint8_t oo_plat_config_raise(void)
{
    const HWND w = FindWindowW(OO_CONFIG_WINDOW, OO_CONFIG_WINDOW);
    if (!w) return 0;
    SetForegroundWindow(w);
    return 1;
}

/* 0x23424B90's way: the program in the engine's folder with the option,
 * waited for, its exit code; 0 when it cannot be started. */
void oo_plat_config_run(const char *option, uint32_t *exit_code)
{
    WCHAR line[MAX_PATH + 32];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wchar_t *slash;
    size_t n;
    int k;
    *exit_code = 0;
    if (!GetModuleFileNameW(g_oo_module, line, MAX_PATH)) line[0] = 0;
    slash = wcsrchr(line, L'\\');
    if (slash) *slash = 0;
    lstrcatW(line, L"\\" OO_CONFIG_EXE L" ");
    n = wcslen(line);
    for (k = 0; option[k] && n + 1 < sizeof line / sizeof line[0]; ++k) line[n++] = (WCHAR)(uint8_t)option[k];
    line[n] = 0;
    memset(&si, 0, sizeof si);
    memset(&pi, 0, sizeof pi);
    si.cb = sizeof si;
    if (!CreateProcessW(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return;
    for (;;) {
        MSG m;
        if (WaitForSingleObject(pi.hProcess, 1) != WAIT_TIMEOUT) break;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE | PM_NOYIELD)) DispatchMessageW(&m);
    }
    GetExitCodeProcess(pi.hProcess, (DWORD *)exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
}
