/* OpenOConfig.exe: the program itself (openoconfig.h). From Oconfig.exe
 * 3.06; every function gives the original's address. What differs: the
 * names (openoconfig.h); the engine, OpenOrpheus.dll, which has no
 * activation, so there is no Activation page, no evaluation or demonstration
 * notice, and no installer's record (Software\Meridian One\Orpheus\306) to
 * require: its install description (TTSGetInstallDesc) gives the product's
 * details instead; the output devices come from devicelist.c, not from
 * OrpABF.dll's and OrpDSF.dll's AudioEnum; and the exceptions editor is
 * OpenOExn.dll (platform/windows/openoexn), the port of OrpExn.dll. */
#include "openoconfig.h"

#include <commctrl.h>
#include <prsht.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string.h>

#include "devicelist.h"
#include "engine/openorpheus.h"

oc_state g_oc;

/* ---- the prompts ---- */

const WCHAR *oc_text(int prompt) { return (const WCHAR *)g_oc.prompts[prompt].text; }

/* 0x23101C70 */
void oc_set_texts(HWND dlg, const oc_text_map *map, int n)
{
    int i;
    for (i = 0; i < n; ++i) {
        if (map[i].control == -1)
            SetWindowTextW(dlg, oc_text(map[i].prompt));
        else
            SetDlgItemTextW(dlg, map[i].control, oc_text(map[i].prompt));
    }
}

/* The prompts' file: the engine's, beside it (src/engine/prompts.c): its
 * number from the product's language when that file is there, else 44.
 * The original takes the installer's language, else 44 (0x23105FF0). */
static void prompts_path(void)
{
    WCHAR name[24];
    int number = g_oc.desc ? g_oc.desc->product.language : 0;
    if (number) {
        wsprintfW(name, L"\\orp%05d.ini", number);
        lstrcpyW(g_oc.prompts_file, g_oc.folder);
        lstrcatW(g_oc.prompts_file, name);
        if (GetFileAttributesW(g_oc.prompts_file) != INVALID_FILE_ATTRIBUTES) return;
    }
    wsprintfW(name, L"\\orp%05d.ini", 44);
    lstrcpyW(g_oc.prompts_file, g_oc.folder);
    lstrcatW(g_oc.prompts_file, name);
}

/* 0x23105EB0: the prompts' file made from the English texts when it is
 * missing (each text without its "x"), then every prompt read from it; a
 * prompt it lacks keeps its English text, "x" and all. */
static void prompts_read(void)
{
    WCHAR *at = g_oc.prompt_buffer;
    int total = 0, k;
    if (GetFileAttributesW(g_oc.prompts_file) == INVALID_FILE_ATTRIBUTES) {
        /* the engine has made it by now, but for a folder of its own */
        static const uint16_t prompts[] = {'p', 'r', 'o', 'm', 'p', 't', 's', 0};
        static const uint16_t language[] = {'l', 'a', 'n', 'g', 'u', 'a', 'g', 'e', 0};
        const uint16_t *const path = (const uint16_t *)g_oc.prompts_file;
        oo_plat_profile_new(path);
        for (k = 0; k < 320; ++k)
            if (g_oc.prompts[k].key && *g_oc.prompts[k].key)
                oo_plat_profile_write(k < 160 ? prompts : language, g_oc.prompts[k].key, g_oc.prompts[k].text + 1, path);
        oo_plat_profile_done(path);
    }
    for (k = 0; k < 160; ++k) {
        if (g_oc.prompts[k].key && *g_oc.prompts[k].key)
            total += (int)GetPrivateProfileStringW(L"prompts", (LPCWSTR)g_oc.prompts[k].key,
                                                   (LPCWSTR)g_oc.prompts[k].text, at, 0x400, g_oc.prompts_file);
        g_oc.prompts[k].text = (const uint16_t *)at;
        at += wcslen(at) + 1;
        if (total + 100 > 16000) break;
    }
}

/* ---- bringing a window forward ---- */

/* 0x23105460: when Windows will not let it come forward, a hot key nothing
 * else uses is pressed for it, which lets it. */
BOOL oc_raise(HWND window)
{
    UINT vk = 0xC1;
    int i;
    HANDLE dummy;
    INPUT key;
    BOOL r;

    if (SetForegroundWindow(window)) return TRUE;
    for (;;) {
        for (i = 0; i < 16; ++i)
            if (!RegisterHotKey(NULL, i, (UINT)i, vk)) break;
        if (i == 16) break;
        for (--i; i >= 0; --i) UnregisterHotKey(NULL, i);
        if (++vk >= 0xDB) return FALSE;
    }
    memset(&key, 0, sizeof key);
    key.type = INPUT_KEYBOARD;
    key.ki.wVk = (WORD)vk;
    SendInput(1, &key, sizeof key);
    key.ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &key, sizeof key);
    dummy = CreateEventW(NULL, TRUE, TRUE, L"Local\\dummy_event");
    if (dummy) {
        MsgWaitForMultipleObjects(1, &dummy, FALSE, 3000, QS_HOTKEY);
        CloseHandle(dummy);
    }
    r = SetForegroundWindow(window);
    for (i = 15; i >= 0; --i) UnregisterHotKey(NULL, i);
    return r;
}

/* ---- help: orpNNNNN.chm in the product's folder, when there is one ---- */

/* HTML Help's window type (htmlhelp.h's HH_WINTYPE) */
typedef struct oc_hh_wintype {
    int cbStruct;
    BOOL fUniCodeStrings;
    LPCWSTR pszType;
    DWORD fsValidMembers, fsWinProperties;
    LPCWSTR pszCaption;
    DWORD dwStyles, dwExStyles;
    RECT rcWindowPos;
    int nShowState;
    HWND hwndHelp, hwndCaller;
    void *paInfoTypes;
    HWND hwndToolBar, hwndNavigation, hwndHTML;
    int iNavWidth;
    RECT rcHTML;
    LPCWSTR pszToc, pszIndex, pszFile, pszHome;
    DWORD fsToolBarFlags;
    BOOL fNotExpanded;
    int curNavType, tabpos, idNotify;
    BYTE tabOrder[20];
    int cHistory;
    LPCWSTR pszJump1, pszJump2, pszUrlJump1, pszUrlJump2;
    RECT rcMinSize;
    int cbInfoTypes;
    LPCWSTR pszCustomTabs;
} oc_hh_wintype;

/* 0x231061A0 */
static int help_load(void)
{
    g_oc.hhctrl = LoadLibraryA("hhctrl.ocx");
    if (!g_oc.hhctrl) return 0;
    g_oc.html_help = (HWND(WINAPI *)(HWND, LPCWSTR, UINT, DWORD_PTR))(void *)GetProcAddress(g_oc.hhctrl, "HtmlHelpW");
    if (g_oc.html_help) return 1;
    FreeLibrary(g_oc.hhctrl);
    g_oc.hhctrl = NULL;
    return 0;
}

/* 0x23106200: its window closed, if it is the program's own */
static int help_close(void)
{
    WCHAR cls[12];
    DWORD process;
    if (!g_oc.hhctrl || !g_oc.help_window) return 0;
    if (GetClassNameW(g_oc.help_window, cls, 12)) {
        GetWindowThreadProcessId(g_oc.help_window, &process);
        if (!lstrcmpW(cls, L"HH Parent") && process == GetCurrentProcessId()) PostMessageW(g_oc.help_window, WM_CLOSE, 0, 0);
    }
    g_oc.help_window = NULL;
    return 1;
}

/* 0x23106340: a topic of the help file */
int oc_help(DWORD_PTR topic)
{
    static const WCHAR type[5] = {'B', 'O', 'D', 'Y', 0};
    WCHAR file[MAX_PATH], name[16], toc[MAX_PATH + 16], index[MAX_PATH + 16], home[MAX_PATH + 16];
    RECT work;
    oc_hh_wintype w;
    HWND h;

    if (!g_oc.hhctrl || !g_oc.desc) return 0;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    lstrcpynW(file, (LPCWSTR)g_oc.desc->product.location, MAX_PATH);
    wsprintfW(name, L"orp%05d.chm", g_oc.desc->product.language);
    lstrcatW(file, name);
    wsprintfW(toc, L"%s::/toc.hhc", file);
    wsprintfW(index, L"%s::/index.hhk", file);
    wsprintfW(home, L"%s::/Welcome.htm", file);
    memset(&w, 0, sizeof w);
    w.cbStruct = sizeof w;
    w.pszType = type;
    w.fsValidMembers = 0x512;
    w.fsWinProperties = 0x1520;
    w.rcWindowPos = work;
    w.hwndHelp = g_oc.help_window;
    w.pszToc = toc;
    w.pszIndex = index;
    w.pszFile = home;
    w.pszHome = home;
    w.fsToolBarFlags = 0x304C;
    g_oc.help_window = g_oc.html_help(NULL, NULL, 4 /* HH_SET_WIN_TYPE */, (DWORD_PTR)&w);
    h = g_oc.html_help(NULL, file, 0xF /* HH_HELP_CONTEXT */, topic);
    if (!g_oc.help_window) g_oc.help_window = h;
    return 1;
}

/* ---- the settings ---- */

/* The record's defaults (0x23124640, the same as the engine's, A3s.dll
 * 0x234513F0): every byte past the names' terminators is 0. */
static const oo_settings k_defaults = {
    1, 22050, 40, 100, 1, 0, 0,
    {'P', 'r', 'i', 'm', 'a', 'r', 'y', ' ', 'S', 'o', 'u', 'n', 'd', ' ', 'D', 'r', 'i', 'v', 'e', 'r', 0},
    {'M', 'i', 'c', 'r', 'o', 's', 'o', 'f', 't', ' ', 'S', 'o', 'u', 'n', 'd', ' ', 'M', 'a', 'p', 'p', 'e', 'r', 0},
};

/* 0x23106EF0: the defaults, with each driver's first device (DirectSound's
 * only when it works) */
void oc_settings_defaults(oo_settings *s)
{
    *s = k_defaults;
    lstrcpyW((LPWSTR)s->wave_device, (LPCWSTR)g_oc.wave.names[0]);
    if (g_oc.direct_sound)
        lstrcpyW((LPWSTR)s->ds_device, (LPCWSTR)g_oc.ds.names[0]);
    else
        s->ds_device[0] = 0;
}

/* 0x23106840: the settings key's values over the record's. The room of each
 * is the size the one before it gave, from 2: the values are 2 bytes, as
 * settings_save writes them. */
static void settings_read(void)
{
    oo_settings *const s = &g_oc.settings;
    HKEY key;
    DWORD size = 2, room;
    g_oc.direct_sound = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, OC_SETTINGS_KEY, 0, KEY_READ, &key)) return;
    RegQueryValueExW(key, L"Speech On/Off", NULL, NULL, (LPBYTE)&s->speech_on, &size);
    RegQueryValueExW(key, L"Sample Rate", NULL, NULL, (LPBYTE)&s->rate, &size);
    RegQueryValueExW(key, L"Sound Effects Volume", NULL, NULL, (LPBYTE)&s->sfx_volume, &size);
    RegQueryValueExW(key, L"Synthesis Threshold", NULL, NULL, (LPBYTE)&s->threshold, &size);
    RegQueryValueExW(key, L"Muting Type", NULL, NULL, (LPBYTE)&s->muting, &size);
    RegQueryValueExW(key, L"Output Type", NULL, NULL, (LPBYTE)&s->output, &size);
    RegQueryValueExW(key, L"DS Muting Type", NULL, NULL, (LPBYTE)&s->ds_muting, &size);
    room = 512;
    RegQueryValueExW(key, L"Wave Out Dev Name", NULL, NULL, (LPBYTE)s->wave_device, &room);
    room = 512;
    RegQueryValueExW(key, L"DirectSound Dev Name", NULL, NULL, (LPBYTE)s->ds_device, &room);
    RegCloseKey(key);
}

/* 0x23106DF0: whether the record is one the engine can use; DirectSound
 * asked for when it does not work becomes Wave Out, with a message. As the
 * engine (src/engine/settings.c), it takes OpenOrpheus's own 44100 Hz too. */
static BOOL settings_valid(void)
{
    oo_settings *const s = &g_oc.settings;
    if ((uint32_t)s->speech_on > 1) return FALSE;
    if (s->rate != 22050 && s->rate != 11025 && s->rate != 8000 && s->rate != 16000 && s->rate != 44100)
        return FALSE;
    if ((uint32_t)s->sfx_volume > 100 || (uint32_t)s->threshold > 100) return FALSE;
    if ((uint32_t)s->muting > 1 || (uint32_t)s->ds_muting > 1) return FALSE;
    if (s->output == 1) {
        if (!g_oc.direct_sound) {
            s->output = 0;
            MessageBoxW(NULL, oc_text(P_ERR_DXNOTINST), oc_text(P_ERR_TITLE), 0x10030);
        }
        if (s->output == 1) return s->ds_device[0] != 0;
    } else if (s->output != 0) {
        return FALSE;
    }
    return s->wave_device[0] != 0;
}

/* The record's device's place in a driver's list, or -1 (0x23106AE0) */
static int device_find(const oo_device_list *list, const uint16_t *name)
{
    int k;
    for (k = 0; k < list->count; ++k)
        if (!wcscmp((const WCHAR *)list->names[k], (const WCHAR *)name)) return k;
    return -1;
}

/* 0x23106B40: the drivers' lists of devices; the record checked against
 * them (its defaults when it does not check out), and its rate against its
 * device: 8000 Hz becomes 11025 and 16000 Hz 22050 when it cannot play
 * them, with a message. */
static void settings_check_devices(void)
{
    oo_settings *const s = &g_oc.settings;
    OSVERSIONINFOW os;
    BYTE plays_8000 = 0;
    int k, caps;

    memset(&os, 0, sizeof os);
    os.dwOSVersionInfoSize = sizeof os;
#pragma warning(suppress : 4996) /* only the platform's id, as the original asks it */
    GetVersionExW(&os);
    oo_win_device_list(0, &g_oc.wave);
    oo_win_device_list(1, &g_oc.ds);
    if (g_oc.ds.count == 102 || g_oc.ds.count == 103) /* OrpDSF.dll's: DirectX too old */
        MessageBoxW(NULL, oc_text(os.dwPlatformId == 2 ? P_ERR_DXNT : P_ERR_DXWIN), oc_text(P_ERR_TITLE), 0x10030);
    else
        g_oc.direct_sound = 1;
    if (!settings_valid()) oc_settings_defaults(s);
    g_oc.plays_8000 = g_oc.plays_16000 = 0;
    k = s->output ? device_find(&g_oc.ds, s->ds_device) : device_find(&g_oc.wave, s->wave_device);
    if (k >= 0) {
        caps = s->output ? g_oc.ds.caps[k] : g_oc.wave.caps[k];
        if (caps & 1) plays_8000 = g_oc.plays_8000 = 1;
        if (caps & 2) g_oc.plays_16000 = 1;
    }
    if (s->rate == 8000) {
        if (!plays_8000) {
            MessageBoxW(NULL, oc_text(P_ERR_BADSAMP_RATE), oc_text(P_ERR_TITLE), 0x10030);
            s->rate = 11025;
        }
    } else if (s->rate == 16000 && !g_oc.plays_16000) {
        MessageBoxW(NULL, oc_text(P_ERR_BADSAMP_RATE), oc_text(P_ERR_TITLE), 0x10030);
        s->rate = 22050;
    }
}

/* 0x23106800: once */
static void settings_load(void)
{
    if (g_oc.settings_loaded) return;
    oc_settings_defaults(&g_oc.settings);
    settings_read();
    settings_check_devices();
    if (!settings_valid()) oc_settings_defaults(&g_oc.settings);
    g_oc.settings_loaded = 1;
}

/* 0x23106F50: as 2-byte values, which the engine's reader takes */
static void settings_save(void)
{
    const oo_settings *const s = &g_oc.settings;
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, OC_SETTINGS_KEY, 0, (LPWSTR)L"", 0, KEY_ALL_ACCESS, NULL, &key, NULL)) {
        MessageBoxW(NULL, oc_text(P_ERR_SAVESET), oc_text(P_ERR_TITLE), 0x10030);
        return;
    }
    RegSetValueExW(key, L"Speech On/Off", 0, REG_BINARY, (const BYTE *)&s->speech_on, 2);
    RegSetValueExW(key, L"Sample Rate", 0, REG_BINARY, (const BYTE *)&s->rate, 2);
    RegSetValueExW(key, L"Sound Effects Volume", 0, REG_BINARY, (const BYTE *)&s->sfx_volume, 2);
    RegSetValueExW(key, L"Synthesis Threshold", 0, REG_BINARY, (const BYTE *)&s->threshold, 2);
    RegSetValueExW(key, L"Muting Type", 0, REG_BINARY, (const BYTE *)&s->muting, 2);
    RegSetValueExW(key, L"Output Type", 0, REG_BINARY, (const BYTE *)&s->output, 2);
    RegSetValueExW(key, L"DS Muting Type", 0, REG_BINARY, (const BYTE *)&s->ds_muting, 2);
    RegSetValueExW(key, L"DirectSound Dev Name", 0, REG_SZ, (const BYTE *)s->ds_device,
                   (DWORD)(2 * wcslen((const WCHAR *)s->ds_device) + 2));
    RegSetValueExW(key, L"Wave Out Dev Name", 0, REG_SZ, (const BYTE *)s->wave_device,
                   (DWORD)(2 * wcslen((const WCHAR *)s->wave_device) + 2));
    RegCloseKey(key);
}

/* ---- the engine ---- */

/* 0x23101110: the engine beside the program, OpenOrpheus.dll (the original
 * looks for OrpheusPlus.dll, then Orpheus.dll), and the functions the
 * original takes, each by its name or, failing that, the name with "Ex":
 * all of them, or none. */
static BOOL engine_load(void)
{
    static const char *const names[28] = {
        "TTSStartUp", "TTSCloseDown", "TTSOpen", "TTSMute", "TTSClose", "TTSConfig", "TTSVersion",
        "TTSDialog", "TTSGetParams", "TTSGetCharSet", "TTSDescParams", "TTSGetParamValue", "TTSSpeak",
        "TTSSpeakAppend", "TTSReadStatus", "TTSAppend", "TTSAppendInContext", "TTSInjectParams", "TTSTTP",
        "TTSPTS", "TTSGetPros", "TTSGetWaveFormat", "TTSSetWaveFormat", "TTSGetAudioMethod",
        "TTSSetAudioMethod", "TTSSetStatus", "TTSGetLangs", "TTSGetVoices"};
    FARPROC fn[28];
    char ex[32];
    int k;

    g_oc.engine = LoadLibraryW(g_oc.engine_path);
    if (!g_oc.engine) return FALSE;
    for (k = 0; k < 28; ++k) {
        fn[k] = GetProcAddress(g_oc.engine, names[k]);
        if (!fn[k]) {
            lstrcpyA(ex, names[k]);
            lstrcatA(ex, "Ex");
            fn[k] = GetProcAddress(g_oc.engine, ex);
        }
        if (!fn[k]) {
            FreeLibrary(g_oc.engine);
            g_oc.engine = NULL;
            return FALSE;
        }
    }
    g_oc.startup = (oc_startup_fn)(void *)fn[0];
    g_oc.closedown = (oc_closedown_fn)(void *)fn[1];
    g_oc.open = (oc_open_fn)(void *)fn[2];
    g_oc.close = (oc_close_fn)(void *)fn[4];
    g_oc.mute = (oc_mute_fn)(void *)fn[3];
    g_oc.get_params = (oc_get_params_fn)(void *)fn[8];
    g_oc.speak = (oc_speak_fn)(void *)fn[12];
    g_oc.get_langs = (oc_get_langs_fn)(void *)fn[26];
    g_oc.get_voices = (oc_get_voices_fn)(void *)fn[27];
    return TRUE;
}

/* 0x23101620 */
static void engine_free(void)
{
    if (g_oc.engine) FreeLibrary(g_oc.engine);
    g_oc.engine = NULL;
    g_oc.startup = NULL;
    g_oc.closedown = NULL;
    g_oc.open = NULL;
    g_oc.close = NULL;
    g_oc.get_params = NULL;
    g_oc.get_langs = NULL;
    g_oc.get_install_desc = NULL;
    g_oc.mute = NULL;
    g_oc.speak = NULL;
    g_oc.get_voices = NULL;
}

/* ---- folders ---- */

/* 0x23106600: the program's folder; the user's folder, its settings
 * (PlusSettings: every voice, as the engine's) and lexicons, made */
static void folders(void)
{
    WCHAR base[MAX_PATH + 16];
    WCHAR *slash;
    DWORD n = GetModuleFileNameW(g_oc.instance, g_oc.folder, MAX_PATH);
    if (n && !(n == MAX_PATH && GetLastError() == ERROR_INSUFFICIENT_BUFFER)) {
        slash = wcsrchr(g_oc.folder, L'\\');
        if (slash) *slash = 0;
    }
    if (SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, base) >= 0) {
        lstrcatW(base, OC_USER_FOLDER);
        CreateDirectoryW(base, NULL);
        lstrcpyW(g_oc.settings_folder, base);
        lstrcatW(g_oc.settings_folder, L"\\PlusSettings");
        lstrcpyW(g_oc.lexicon_folder, base);
        lstrcatW(g_oc.lexicon_folder, L"\\Lexicon");
    }
    CreateDirectoryW(g_oc.settings_folder, NULL);
    CreateDirectoryW(g_oc.lexicon_folder, NULL);
}

/* 0x23108D70: not for the SYSTEM account. The original also opens Meridian
 * One's key, but asks GetLastError, which RegOpenKeyExW does not set: so
 * does this, with OpenOrpheus's. */
static BOOL refused(void)
{
    WCHAR user[258];
    DWORD size = 256, key_error = 0, user_error = 0;
    int system = 0;
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, OC_SETTINGS_KEY, 0, KEY_ALL_ACCESS, &key))
        key_error = GetLastError();
    else
        RegCloseKey(key);
    if (GetUserNameW(user, &size)) {
        if (!wcscmp(user, L"SYSTEM")) system = 255;
    } else {
        user_error = GetLastError();
    }
    return key_error || user_error || system;
}

/* ---- the property sheet ---- */

/* 0x23101840: the pages the page mask asks for (About, Audio, Languages,
 * Advanced, Voices; the Activation page is not OpenOrpheus's), its first
 * page the mask's; the installed languages and the voice lists made (the
 * engine's code, voices.c, state.c); the users' voices and the settings
 * saved when it ends with OK. The original first gives the evaluation's or
 * demonstration's notice when there is one: OpenOrpheus has none. */
static BOOL property_sheet(void)
{
    static const struct {
        DWORD bit, first;
        WORD dialog;
        int title;
        DLGPROC proc;
    } kinds[5] = {{1, 0x10000, 3112, P_ABOUT_TITLE, oc_about_page},
                  {2, 0x20000, 3114, P_AUDIO_TITLE, oc_audio_page},
                  {4, 0x40000, 3113, P_LANGS_TITLE, oc_languages_page},
                  {8, 0x80000, 3115, P_ADVNC_TITLE, oc_advanced_page},
                  {0x10, 0x100000, 3116, P_VOICE_TITLE, oc_voices_page}};
    PROPSHEETPAGEW pages[6];
    PROPSHEETHEADERW sheet;
    DWORD mask = g_oc.pages;
    UINT n = 0, first = 0;
    INT_PTR r;
    int k;

    if (refused() || g_oc.in_sheet || g_oc.in_exceptions) return FALSE;
    g_oc.owner = NULL;
    g_oc.in_sheet = 1;
    settings_load();
    oo_language_list_build(&g_oc.language_list); /* 0x23109190 */
    if (!oo_voice_list_build(&g_oc.saved, &g_oc.language_list)) /* 0x23109B80 */
        MessageBoxW(g_oc.owner, oc_text(P_ERR_NOVOICES), oc_text(P_WARN_TITLE), 0x10030);
    if (mask == 0x8000) { /* the exceptions editor alone, for the product's language */
        g_oc.in_sheet = 0;
        if (!oc_exn_load()) {
            MessageBoxW(g_oc.owner, oc_text(P_ERR_LEXICON), oc_text(P_ERR_TITLE), 0x10030);
            return FALSE;
        }
        oc_exn_edit(g_oc.owner, 0, g_oc.desc->product.language);
        return TRUE;
    }
    if (!(mask & 0x3F)) mask |= 0x3F;
    memset(pages, 0, sizeof pages);
    for (k = 0; k < 5; ++k) {
        if (!(mask & kinds[k].bit)) continue;
        pages[n].dwSize = sizeof pages[n];
        pages[n].dwFlags = PSP_USETITLE | PSP_HASHELP;
        pages[n].hInstance = g_oc.instance;
        pages[n].pszTemplate = MAKEINTRESOURCEW(kinds[k].dialog);
        pages[n].pszTitle = oc_text(kinds[k].title);
        pages[n].pfnDlgProc = kinds[k].proc;
        if (mask & kinds[k].first) first = n;
        ++n;
    }
    memset(&sheet, 0, sizeof sheet);
    sheet.dwSize = sizeof sheet;
    sheet.dwFlags = PSH_NOAPPLYNOW | PSH_PROPSHEETPAGE | PSH_USEHICON;
    sheet.hwndParent = g_oc.owner;
    sheet.hInstance = g_oc.instance;
    sheet.hIcon = NULL; /* the original's PROGRAMICON is Orpheus's */
    sheet.pszCaption = oc_text(P_CONFIG_TITLE);
    sheet.nPages = n;
    sheet.nStartPage = first;
    sheet.ppsp = pages;
    help_load();
    r = PropertySheetW(&sheet);
    if (r > 0) {
        memcpy(g_oc.saved.folder, g_oc.working.folder, sizeof g_oc.saved.folder);
        oc_voices_copy(&g_oc.saved, &g_oc.working);
        oo_voice_list_write(0, &g_oc.saved);
        settings_save();
    }
    if (g_oc.hhctrl) {
        help_close();
        if (g_oc.hhctrl) FreeLibrary(g_oc.hhctrl);
        g_oc.hhctrl = NULL;
    }
    oo_language_list_release(&g_oc.language_list); /* 0x23107F20 */
    oc_state_list_done(&g_oc.installed);
    oc_state_release_files();
    g_oc.in_sheet = 0;
    return r > 0;
}

/* ---- the exceptions editor ---- */

/* 0x231055A0: OpenOExn.dll beside the program (the original's OrpExn.dll)
 * and its three functions */
BOOL oc_exn_load(void)
{
    WCHAR path[MAX_PATH + 16];
    if (g_oc.exn) return TRUE;
    lstrcpyW(path, g_oc.folder);
    lstrcatW(path, L"\\OpenOExn.dll");
    g_oc.exn = LoadLibraryW(path);
    if (!g_oc.exn) return FALSE;
    g_oc.exn_init = (int(WINAPI *)(void))(void *)GetProcAddress(g_oc.exn, "TTS_ExnInit");
    g_oc.exn_edit = (int(WINAPI *)(HWND, const WCHAR *, int, int))(void *)GetProcAddress(g_oc.exn, "TTS_ExnEdit");
    g_oc.exn_uninit = (int(WINAPI *)(void))(void *)GetProcAddress(g_oc.exn, "TTS_ExnUninit");
    if (g_oc.exn_init && g_oc.exn_edit && g_oc.exn_uninit) return TRUE;
    oc_exn_free();
    return FALSE;
}

/* 0x23105710 */
void oc_exn_free(void)
{
    if (g_oc.exn) FreeLibrary(g_oc.exn);
    g_oc.exn = NULL;
    g_oc.exn_init = NULL;
    g_oc.exn_edit = NULL;
    g_oc.exn_uninit = NULL;
}

/* The editor run for a language until it is closed (0x231030E0,
 * 0x23105460's caller), then let go */
void oc_exn_edit(HWND owner, int prompts_language, int language)
{
    g_oc.in_exceptions = 1;
    g_oc.exn_init();
    g_oc.exn_edit(owner, NULL, prompts_language, language);
    g_oc.exn_uninit();
    oc_exn_free();
    g_oc.in_exceptions = 0;
}

/* ---- the hidden window and WinMain ---- */

/* 0x23105B30 */
static LRESULT CALLBACK window_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        PostMessageW(w, 0x800D, 0, 0);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    case 0x800D:
        property_sheet();
        PostMessageW(w, WM_CLOSE, 0, 0);
        return 0;
    default:
        return DefWindowProcW(w, msg, wp, lp);
    }
}

/* 0x23105A50 */
static void window_make(void)
{
    WNDCLASSEXW c;
    memset(&c, 0, sizeof c);
    c.cbSize = sizeof c;
    c.style = CS_OWNDC;
    c.lpfnWndProc = window_proc;
    c.hInstance = g_oc.instance;
    c.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    c.lpszClassName = OC_WINDOW;
    g_oc.window = NULL;
    if (RegisterClassExW(&c))
        g_oc.window = CreateWindowExW(WS_EX_APPWINDOW, OC_WINDOW, OC_WINDOW, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                      CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, g_oc.instance, NULL);
}

/* 0x23105BA0: the switches choose the pages' first; -install makes the exit
 * code 0. The first switch not known ends them. WinMain sets the page mask
 * again before the pages are made, so in 3.06, and here, only -install
 * counts. */
static void switches(void)
{
    static const struct {
        const WCHAR *name;
        DWORD pages;
    } known[] = {{L"-a", 0x1003F},        {L"-about", 0x1003F},      {L"-u", 0x2003F},
                 {L"-aud", 0x2003F},      {L"-audio", 0x2003F},      {L"-l", 0x4003F},
                 {L"-lang", 0x4003F},     {L"-language", 0x4003F},   {L"-languages", 0x4003F},
                 {L"-d", 0x8003F},        {L"-advanced", 0x8003F},   {L"-v", 0x10003F},
                 {L"-voice", 0x10003F},   {L"-voices", 0x10003F},    {L"-c", 0x20003F},
                 {L"-act", 0x20003F},     {L"-active", 0x20003F},    {L"-activate", 0x20003F},
                 {L"-activation", 0x20003F}};
    int argc, i, k;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return;
    if (argc == 1) g_oc.pages = 0x1003F;
    for (i = 1; i < argc; ++i) {
        for (k = 0; k < (int)(sizeof known / sizeof known[0]); ++k)
            if (!_wcsicmp(known[k].name, argv[i])) break;
        if (k < (int)(sizeof known / sizeof known[0])) {
            g_oc.pages = known[k].pages;
        } else if (!_wcsicmp(argv[i], L"-install")) { /* the original's three spellings, each without case */
            g_oc.exit_code = 0;
        } else {
            break;
        }
    }
    LocalFree(argv);
}

/* 0x23105750 */
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR command, int show)
{
    INITCOMMONCONTROLSEX icc;
    HWND running;
    MSG msg;
    BOOL got;
    WCHAR *slash;

    (void)previous;
    (void)command;
    (void)show;
    running = FindWindowW(OC_WINDOW, OC_WINDOW);
    if (running) {
        oc_raise(running);
        return 0;
    }
    g_oc.instance = instance;
    g_oc.pages = 0x1003F;
    g_oc.exit_code = 1;
    g_oc.channel = (DWORD)-1;
    oc_state_init();
    icc.dwSize = sizeof icc;
    icc.dwICC = ICC_BAR_CLASSES | ICC_UPDOWN_CLASS;
    InitCommonControlsEx(&icc);
    switches();
    oo_openorpheus_prompts(g_oc.prompts);

    /* the engine beside the program (0x23101060) */
    GetModuleFileNameW(instance, g_oc.engine_path, MAX_PATH);
    slash = wcsrchr(g_oc.engine_path, L'\\');
    if (slash) slash[1] = 0;
    lstrcatW(g_oc.engine_path, OC_ENGINE);
    folders();
    if (!engine_load()) {
        /* before the prompts are read: the English text, "x" and all, as in the original */
        MessageBoxW(NULL, oc_text(P_ERR_INVALIDINST), oc_text(P_ERR_TITLE), 0x10030);
        engine_free();
        return 0;
    }
    g_oc.get_install_desc = (oc_get_install_desc_fn)(void *)GetProcAddress(g_oc.engine, "TTSGetInstallDesc");
    if (g_oc.startup() || !g_oc.get_install_desc || g_oc.get_install_desc(&g_oc.desc) ||
        !FindWindowW(OC_ENGINE_WINDOW, OC_ENGINE_WINDOW)) {
        MessageBoxW(NULL, oc_text(P_ERR_INVALIDINST), oc_text(P_ERR_TITLE), 0x10030);
        g_oc.closedown();
        engine_free();
        return 0;
    }
    prompts_path();
    prompts_read();
    /* every page, About first; the original gives only the Activation page to a copy not activated */
    g_oc.pages = 0x1003F;
    window_make();
    while ((got = GetMessageW(&msg, NULL, 0, 0)) != 0) {
        if (got == -1) break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_oc.close) g_oc.close(g_oc.channel);
    if (g_oc.closedown) g_oc.closedown();
    engine_free();
    oc_state_list_done(&g_oc.saved);
    oc_state_list_done(&g_oc.working);
    oc_state_list_done(&g_oc.edited);
    oc_state_list_done(&g_oc.installed);
    UnregisterClassW(OC_WINDOW, g_oc.instance);
    return g_oc.exit_code != 0;
}
