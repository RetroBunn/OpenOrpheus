/* OpenOExn.dll: its exports, its start, its prompts and options, help and
 * error messages (openoexn.h). From OrpExn.dll 3.06; every function gives
 * the original's address. What differs: the names (OpenOrpheus.dll, the
 * folder %APPDATA%\OpenOrpheus); no installer's record, which the original
 * reads for its About box and requires (OpenOrpheus has none); the previews
 * play on the engine's own device (speech.c); and its prompts: the file
 * the engine and OpenOConfig share, which the engine makes without the
 * editor's section, so a prompt the file lacks is written to it, where the
 * original shows the English text with its "x". */
#include "openoexn.h"

#include <commctrl.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>

ox_state g_ox;

/* ---- the prompts ---- */

const WCHAR *ox_text(int prompt) { return g_ox.prompts[prompt].text; }

/* 0x23806DC0: a dialog's texts, each cut at "..." */
void ox_set_texts(HWND dlg, const ox_text_map *map, int n)
{
    WCHAR text[1024];
    WCHAR *dots;
    int i;
    for (i = 0; i < n; ++i) {
        lstrcpynW(text, ox_text(map[i].prompt), 1024);
        dots = wcsstr(text, L"...");
        if (dots) *dots = 0;
        if (map[i].control == -1)
            SetWindowTextW(dlg, text);
        else
            SetDlgItemTextW(dlg, map[i].control, text);
    }
}

/* 0x23806E80: a popup's and its items' texts */
static void menu_texts(const ox_text_map *map, int position, int n)
{
    MENUITEMINFOW mii;
    int i;
    for (i = 0; i < n; ++i) {
        memset(&mii, 0, sizeof mii);
        mii.cbSize = sizeof mii;
        mii.fMask = MIIM_TYPE;
        mii.dwTypeData = (LPWSTR)ox_text(map[i].prompt);
        mii.cch = (UINT)lstrlenW(mii.dwTypeData);
        if (map[i].control == -1)
            SetMenuItemInfoW(g_ox.menu, (UINT)position, TRUE, &mii);
        else
            SetMenuItemInfoW(g_ox.menu, (UINT)map[i].control, FALSE, &mii);
    }
}

/* 0x23803200: the help files, the prompts' file and the language folder
 * beside the DLL; the prompts' number the caller's, 44 when it gives none.
 * Here the number is the prompts' file the engine reads (src/engine/
 * prompts.c): its own when that file is there, else 44's. */
static void paths(int number)
{
    WCHAR name[32];
    if (!number) number = 44;
    wsprintfW(name, L"orp%05d.ini", number);
    lstrcpyW(g_ox.prompts_file, g_ox.folder);
    lstrcatW(g_ox.prompts_file, name);
    if (GetFileAttributesW(g_ox.prompts_file) == INVALID_FILE_ATTRIBUTES && number != 44) {
        number = 44;
        wsprintfW(g_ox.prompts_file, L"%sorp%05d.ini", g_ox.folder, number);
    }
    wsprintfW(g_ox.hlp, L"%sorp%05d.hlp", g_ox.folder, number);
    wsprintfW(g_ox.chm, L"%sorp%05d.chm", g_ox.folder, number);
    wsprintfW(g_ox.language_folder, L"%slanguage\\", g_ox.folder);
}

/* 0x23806CD0: the prompts' file made when it is missing (each English text
 * without its "x"), then the editor's prompts read from its [exnedit]
 * section. A prompt the file lacks is written to it (not in the original,
 * which keeps the English text, "x" and all). */
static void prompts_read(void)
{
    static const WCHAR missing[2] = {1, 0};
    WCHAR *at = g_ox.prompt_buffer;
    int total = 0, k;
    memcpy(g_ox.prompts, ox_default_prompts, sizeof g_ox.prompts);
    if (GetFileAttributesW(g_ox.prompts_file) == INVALID_FILE_ATTRIBUTES) {
        for (k = 0; k < 100; ++k)
            if (g_ox.prompts[k].key && *g_ox.prompts[k].key)
                WritePrivateProfileStringW(L"exnedit", g_ox.prompts[k].key, g_ox.prompts[k].text + 1, g_ox.prompts_file);
        for (k = 0; k < 98; ++k)
            if (ox_default_languages[k].key && *ox_default_languages[k].key)
                WritePrivateProfileStringW(L"language", ox_default_languages[k].key, ox_default_languages[k].text + 1,
                                           g_ox.prompts_file);
    }
    for (k = 0; k < 100; ++k) {
        const WCHAR *const key = g_ox.prompts[k].key, *const english = g_ox.prompts[k].text;
        if (key && *key) {
            DWORD n = GetPrivateProfileStringW(L"exnedit", key, missing, at, 1024, g_ox.prompts_file);
            if (n == 1 && at[0] == 1) {
                WritePrivateProfileStringW(L"exnedit", key, english + 1, g_ox.prompts_file);
                lstrcpynW(at, english + 1, 1024);
                n = (DWORD)lstrlenW(at);
            }
            total += (int)n;
        } else {
            *at = 0;
        }
        g_ox.prompts[k].text = at;
        at += wcslen(at) + 1;
        if (total + 100 > 10000) break;
    }
}

/* ---- the options: OrpTTS.ini's [ExnEdit] in the settings folder ---- */

static const struct {
    const WCHAR *name;
    int *value;
    int fallback;
} k_options[5] = {{L"Exnedit Speed", &g_ox.speed, 100},
                  {L"ExnEdit Volume", &g_ox.volume, 90},
                  {L"ExnEdit Voice", &g_ox.voice, 0},
                  {L"ExnEdit Confdel", &g_ox.confirm_delete, 1},
                  {L"ExnEdit Confcsr", &g_ox.speak_cursor, 0}};

static void options_path(WCHAR *path)
{
    lstrcpyW(path, g_ox.settings_folder);
    lstrcatW(path, L"\\OrpTTS.ini");
}

/* 0x23804160, 0x238071F0 */
void ox_options_save(void)
{
    WCHAR path[MAX_PATH + 16], value[16];
    int k;
    options_path(path);
    if (GetFileAttributesW(g_ox.settings_folder) == INVALID_FILE_ATTRIBUTES &&
        SHCreateDirectoryExW(NULL, g_ox.settings_folder, NULL))
        return;
    for (k = 0; k < 5; ++k) {
        wsprintfW(value, L"%d", *k_options[k].value);
        WritePrivateProfileStringW(L"ExnEdit", k_options[k].name, value, path);
    }
}

/* 0x238040A0, 0x238070E0: the file made with the options as they are when
 * it is missing (as they start, the defaults: 0x2381B070), then each read */
static void options_load(void)
{
    static BOOL started;
    WCHAR path[MAX_PATH + 16];
    int k;
    if (!started)
        for (k = 0; k < 5; ++k) *k_options[k].value = k_options[k].fallback;
    started = TRUE;
    options_path(path);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) ox_options_save();
    for (k = 0; k < 5; ++k)
        *k_options[k].value = (int)GetPrivateProfileIntW(L"ExnEdit", k_options[k].name, k_options[k].fallback, path);
}

/* ---- folders ---- */

/* 0x23807350, 0x23806F20: the DLL's folder; the user's folder with its
 * settings (PlusSettings, as the engine's) and lexicons, made */
static void folders(void)
{
    WCHAR base[MAX_PATH + 16];
    WCHAR *slash;
    DWORD n = GetModuleFileNameW(g_ox.instance, g_ox.folder, MAX_PATH);
    if (n && !(n == MAX_PATH && GetLastError() == ERROR_INSUFFICIENT_BUFFER)) {
        slash = wcsrchr(g_ox.folder, L'\\');
        if (slash) slash[1] = 0;
    }
    if (SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, base) >= 0) {
        lstrcatW(base, L"\\OpenOrpheus");
        CreateDirectoryW(base, NULL);
        lstrcpyW(g_ox.settings_folder, base);
        lstrcatW(g_ox.settings_folder, L"\\PlusSettings");
        lstrcpyW(g_ox.lexicon_folder, base);
        lstrcatW(g_ox.lexicon_folder, L"\\Lexicon");
    }
    CreateDirectoryW(g_ox.settings_folder, NULL);
    CreateDirectoryW(g_ox.lexicon_folder, NULL);
}

/* ---- help: orpNNNNN.chm beside the DLL, when there is one ---- */

typedef struct ox_hh_wintype {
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
} ox_hh_wintype;

/* 0x238064A0 */
static void help_load(void)
{
    g_ox.hhctrl = LoadLibraryA("hhctrl.ocx");
    if (!g_ox.hhctrl) return;
    g_ox.html_help = (HWND(WINAPI *)(HWND, LPCWSTR, UINT, DWORD_PTR))(void *)GetProcAddress(g_ox.hhctrl, "HtmlHelpW");
    if (g_ox.html_help) return;
    FreeLibrary(g_ox.hhctrl);
    g_ox.hhctrl = NULL;
}

/* 0x238064F0, 0x238065A0 */
static void help_free(void)
{
    WCHAR cls[12];
    DWORD process;
    if (!g_ox.hhctrl) return;
    if (g_ox.help_window && GetClassNameW(g_ox.help_window, cls, 12)) {
        GetWindowThreadProcessId(g_ox.help_window, &process);
        if (!lstrcmpW(cls, L"HH Parent") && process == GetCurrentProcessId()) PostMessageW(g_ox.help_window, WM_CLOSE, 0, 0);
    }
    g_ox.help_window = NULL;
    FreeLibrary(g_ox.hhctrl);
    g_ox.hhctrl = NULL;
}

/* 0x238065D0: a topic. The original formats the file's wide path with
 * wsprintfA, so it names only the path's first letter; here the path is
 * whole, and nothing happens when there is no help file. */
int ox_help(DWORD_PTR topic)
{
    static const WCHAR type[5] = {'B', 'O', 'D', 'Y', 0};
    WCHAR toc[MAX_PATH + 16], index[MAX_PATH + 16], home[MAX_PATH + 16];
    RECT work;
    ox_hh_wintype w;
    HWND h;
    if (!g_ox.hhctrl || GetFileAttributesW(g_ox.chm) == INVALID_FILE_ATTRIBUTES) return 0;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    wsprintfW(toc, L"%s::/toc.hhc", g_ox.chm);
    wsprintfW(index, L"%s::/index.hhk", g_ox.chm);
    wsprintfW(home, L"%s::/4123.htm", g_ox.chm);
    memset(&w, 0, sizeof w);
    w.cbStruct = sizeof w;
    w.pszType = type;
    w.fsValidMembers = 0x512;
    w.fsWinProperties = 0x1520;
    w.rcWindowPos = work;
    w.hwndHelp = g_ox.help_window;
    w.pszToc = toc;
    w.pszIndex = index;
    w.pszFile = home;
    w.pszHome = home;
    w.fsToolBarFlags = 0x304C;
    g_ox.help_window = g_ox.html_help(NULL, NULL, 4 /* HH_SET_WIN_TYPE */, (DWORD_PTR)&w);
    h = g_ox.html_help(NULL, g_ox.chm, 0xF /* HH_HELP_CONTEXT */, topic);
    if (!g_ox.help_window) g_ox.help_window = h;
    return 1;
}

/* ---- error messages ---- */

/* 0x23803EB0: the system's message for an error of Windows, or a prompt */
void ox_error(HWND owner, int prompt, DWORD system_error)
{
    if (system_error) {
        WCHAR *text = NULL;
        FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER, NULL, system_error, 1024,
                       (LPWSTR)&text, 0, NULL);
        MessageBoxW(owner, text, ox_text(X_ERR_TITLE), 0x10010);
        LocalFree(text);
    } else {
        MessageBoxW(owner, ox_text(prompt), ox_text(X_ERR_TITLE), 0x14030);
    }
}

/* ---- the start ---- */

/* 0x238032E0: the window's title, the caller's when it gives one, and the
 * menu's texts */
static void title_set(const WCHAR *title)
{
    static const ox_text_map file_menu[6] = {{-1, 5}, {401, 6}, {402, 7}, {403, 8}, {404, 9}, {405, 10}};
    static const ox_text_map edit_menu[7] = {{-1, 11}, {406, 12}, {407, 13}, {408, 14}, {409, 15}, {410, 16}, {411, 17}};
    static const ox_text_map help_menu[3] = {{-1, 18}, {412, 19}, {414, 21}};
    if (title) {
        if (wcslen(title)) SetWindowTextW(g_ox.window, title);
    } else {
        SetWindowTextW(g_ox.window, ox_text(X_MAIN_TITLE));
    }
    menu_texts(file_menu, 0, 6);
    menu_texts(edit_menu, 1, 7);
    menu_texts(help_menu, 2, 3);
    DrawMenuBar(g_ox.window);
}

/* 0x23801CF0. The original first refuses when its installer's record gives
 * no language: OpenOrpheus has no such record. */
static BOOL start(const WCHAR *title)
{
    InitCommonControls();
    folders();
    help_load();
    if (!g_ox.language_folder[0]) {
        MessageBoxW(NULL, L"Failed to Initialise: No Language Filepath", L"ExnEdit", 0x10030);
        help_free();
        return FALSE;
    }
    if (!ox_engine_load()) {
        MessageBoxW(NULL, L"Failed to Initialise: Error loading OpenOrpheus", L"ExnEdit", 0x10030);
        help_free();
        return FALSE;
    }
    options_load();
    ox_channel_open();
    g_ox.window = CreateDialogParamW(g_ox.instance, L"MainBox", NULL, ox_main_box, 0);
    if (!g_ox.window) {
        ox_channel_close();
        ox_engine_free();
        help_free();
        return FALSE;
    }
    g_ox.menu = LoadMenuW(g_ox.instance, L"MainMenu");
    SetMenu(g_ox.window, g_ox.menu);
    g_ox.keys = LoadAcceleratorsW(g_ox.instance, L"PROGRAMACCELERATORS");
    title_set(title);
    ox_language_chars();
    ox_language_voices();
    ox_rules_read();
    g_ox.changed = FALSE;
    g_ox.voice = 0; /* the original sets the test voice back to the first */
    ox_buttons(g_ox.window, SendDlgItemMessageW(g_ox.window, 1000, LB_GETCOUNT, 0, 0) > 0);
    return TRUE;
}

/* ---- the exports ---- */

/* 0x23801B60 */
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) g_ox.instance = instance;
    return TRUE;
}

/* 0x23801CE0: TTS_ExnInit and TTS_ExnUninit are one function, which does
 * nothing */
int WINAPI ox_init(void) { return 1; }

/* 0x23801B80: the editor, for the language `language`, until it is closed:
 * `title` its window's title (NULL for its own), `prompts_language` the
 * number of its prompts' file (0 for 44's); the first argument is not
 * read. Returns 0 when it cannot start. */
int WINAPI ox_edit(HWND parent, const WCHAR *title, int prompts_language, int language)
{
    MSG msg;
    BOOL got;
    (void)parent;
    g_ox.language = language;
    g_ox.channel = (DWORD)-1;
    g_ox.type = 3;
    folders();
    paths(prompts_language);
    prompts_read();
    if (!start(title)) return 0;
    msg.wParam = 0;
    while ((got = GetMessageW(&msg, NULL, 0, 0)) != 0) {
        if (got == -1) {
            GetLastError();
            break;
        }
        if (!TranslateAcceleratorW(g_ox.window, g_ox.keys, &msg) && (!g_ox.window || !IsDialogMessageW(g_ox.window, &msg))) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    ox_channel_close();
    ox_engine_free();
    help_free();
    DestroyMenu(g_ox.menu);
    DestroyAcceleratorTable(g_ox.keys);
    free(g_ox.voices);
    g_ox.voices = NULL;
    free(g_ox.chars);
    g_ox.chars = NULL;
    return (int)msg.wParam;
}
