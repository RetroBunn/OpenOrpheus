/* OpenOConfig.exe: OpenOrpheus's configuration program, a port of Orpheus
 * 3.06's Oconfig.exe (ImageBase 0x23100000; each function gives its
 * address), with OpenOrpheus's names and without the original's activation:
 * the engine is OpenOrpheus.dll beside it, its settings HKEY_CURRENT_USER\
 * Software\OpenOrpheus, its folder %APPDATA%\OpenOrpheus, its window
 * "OpenOConfig". The dialogs are the original's (dialogs.rc, from
 * tools/extract_dialogs.py); their texts are the prompts the engine shares
 * (orpNNNNN.ini beside it). */
#ifndef OO_OPENOCONFIG_H
#define OO_OPENOCONFIG_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "engine/install.h"
#include "engine/pending.h"
#include "engine/settings.h"
#include "engine/voicedata.h"

/* OpenOrpheus's names, distinct from Meridian One's and Dolphin's */
#define OC_WINDOW L"OpenOConfig"
#define OC_ENGINE L"OpenOrpheus.dll"
#define OC_ENGINE_WINDOW L"OpenOrpheus"
#define OC_SETTINGS_KEY L"Software\\OpenOrpheus"
#define OC_USER_FOLDER L"\\OpenOrpheus"

/* The prompts the program uses, by their place in the table (src/engine/data.c) */
enum {
    P_OK = 0, P_CONFIG_TITLE = 4, P_ADVNC_TITLE = 7, P_AUDIO_TITLE = 20, P_AUDIO_WO = 22, P_AUDIO_DS = 23,
    P_ABOUT_TITLE = 30, P_ABOUT_VERSION = 32, P_ABOUT_BUILD = 39, P_LANGS_TITLE = 40, P_LANG_UNKNOWN = 44,
    P_LANG_VERSION = 45, P_CONFIRM_TITLE = 56, P_CONFIRM_RESTORE = 57, P_ERR_TITLE = 60, P_ERR_INVALIDINST = 65,
    P_ERR_SAVESET = 66, P_ERR_BADSAMP_RATE = 68, P_ERR_DXWIN = 69, P_ERR_DXNT = 70, P_ERR_DXNOTINST = 71,
    P_ERR_LEXICON = 74, P_ERR_NOVOICES = 75, P_VOICE_TITLE = 85, P_VOICE_REM = 88, P_INFO_NAME = 102,
    P_INFO_METHOD = 103, P_EDIT_UNITS = 94, P_VPAR_PITCH = 110, P_VPAR_NEUTRAL = 118, P_VPAR_BABY = 121,
    P_WARN_TITLE = 150
};

/* A control's text from a prompt; control -1 is the window's title. */
typedef struct oc_text_map {
    short control, prompt;
} oc_text_map;

typedef DWORD(WINAPI *oc_startup_fn)(void);
typedef DWORD(WINAPI *oc_closedown_fn)(void);
typedef DWORD(WINAPI *oc_open_fn)(DWORD *channel, DWORD method, void *callback);
typedef DWORD(WINAPI *oc_close_fn)(DWORD channel);
typedef DWORD(WINAPI *oc_get_params_fn)(DWORD channel, LONG *values);
typedef DWORD(WINAPI *oc_get_langs_fn)(LONG *count, const oo_language_rec **langs);
typedef DWORD(WINAPI *oc_get_install_desc_fn)(const oo_install_desc **desc);
typedef DWORD(WINAPI *oc_mute_fn)(DWORD channel);
typedef DWORD(WINAPI *oc_speak_fn)(DWORD channel, DWORD count, const void *params, DWORD length, const WCHAR *text);
typedef DWORD(WINAPI *oc_get_voices_fn)(DWORD channel, LONG language, LONG *count, const BYTE **infos);

/* A parameter for TTSSpeak (16 bytes) */
typedef struct oc_param {
    DWORD text_index, phoneme_index, number;
    LONG value;
} oc_param;

typedef struct oc_state {
    HINSTANCE instance;
    DWORD pages;      /* the pages (bits 0..5) and the first one (bits 16..21): 0x2312463C */
    BYTE exit_code;   /* 0x23125AD0: 1, 0 with -install */
    HWND window;      /* the hidden window "OpenOConfig" (0x23136128) */
    HWND owner;       /* the message boxes' owner (0x23136110), never set */

    /* the engine (0x23101110) */
    HMODULE engine;
    WCHAR engine_path[MAX_PATH];
    oc_startup_fn startup;
    oc_closedown_fn closedown;
    oc_open_fn open;
    oc_close_fn close;
    oc_get_params_fn get_params;
    oc_get_langs_fn get_langs;
    oc_get_install_desc_fn get_install_desc;
    oc_mute_fn mute;
    oc_speak_fn speak;
    oc_get_voices_fn get_voices;
    const oo_install_desc *desc; /* 0x23136130 */
    DWORD channel;               /* 0x23125AD4: -1 when none */

    /* folders (0x23106600) and the prompts' file (0x23105FF0) */
    WCHAR folder[MAX_PATH];      /* the program's own: Str */
    WCHAR settings_folder[MAX_PATH], lexicon_folder[MAX_PATH];
    WCHAR prompts_file[MAX_PATH];
    oo_prompt prompts[320];
    WCHAR prompt_buffer[16000];

    /* the settings (0x23133E08) and the drivers' lists (0x23132290, 0x23134228) */
    oo_settings settings;
    BYTE settings_loaded;        /* 0x2313614B */
    BYTE direct_sound;           /* 0x23135A72 */
    BYTE plays_8000, plays_16000; /* 0x23135A73, 0x23136148 */
    oo_device_list wave, ds;

    /* the engine's code for the languages and the voice lists, with the
     * program's own state (state.c), as the original carries its own copy */
    uint16_t tts_folder[260], exc_folder[260];
    void *data_lock;                                  /* the original's lpCriticalSection */
    oo_cached_file voice_files[68], tts_files[68], exc_files[68]; /* 0x23139E18, 0x23142FA8, 0x2314C138 */
    oo_language_list language_list;                   /* 0x23136764 */
    uint8_t without_orpheus_dll;
    /* the voice lists: as saved (UserVoices.vcn), as the Voices page has
     * them, as Edit Voice has them, and the voices installed, which a
     * user's voice is based on */
    oo_voice_list saved, working, edited, installed;  /* 0x23125E10, 0x23126038, 0x23126260, 0x23125BE8 */
    int32_t voices_language;                          /* 0x23136100: the Voices page's language */
    int32_t edited_voice;                             /* 0x23125B2C: Edit Voice's entry in `edited` */

    /* help (0x2313613C, 0x23136140) */
    HMODULE hhctrl;
    HWND(WINAPI *html_help)(HWND, LPCWSTR, UINT, DWORD_PTR);
    HWND help_window;

    BYTE in_sheet, in_exceptions; /* 0x23136149, 0x2313614A */

    /* the exceptions editor, OpenOExn.dll (0x2313610C to 0x2313611C) */
    HMODULE exn;
    int(WINAPI *exn_init)(void);
    int(WINAPI *exn_edit)(HWND parent, const WCHAR *title, int prompts_language, int language);
    int(WINAPI *exn_uninit)(void);
} oc_state;

extern oc_state g_oc;

/* main.c */
const WCHAR *oc_text(int prompt);
void oc_set_texts(HWND dlg, const oc_text_map *map, int n);
BOOL oc_raise(HWND window);
int oc_help(DWORD_PTR topic);
BOOL oc_exn_load(void);
void oc_exn_free(void);
void oc_exn_edit(HWND owner, int prompts_language, int language);
void oc_settings_defaults(oo_settings *s);

/* state.c */
void oc_state_init(void);
void oc_state_release_files(void);
void oc_state_list_done(oo_voice_list *l);
void oc_voices_copy(oo_voice_list *to, const oo_voice_list *from);

/* pages.c: the pages' dialog procedures */
INT_PTR CALLBACK oc_about_page(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK oc_audio_page(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK oc_languages_page(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK oc_advanced_page(HWND, UINT, WPARAM, LPARAM);
LRESULT oc_languages_list(HWND dlg, int control, DWORD channel, BOOL combo);

/* voices.c: the Voices page and Edit Voice */
INT_PTR CALLBACK oc_voices_page(HWND, UINT, WPARAM, LPARAM);
void oc_test_end(void);

#endif
