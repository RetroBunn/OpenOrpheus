/* OpenOExn.dll: OpenOrpheus's exceptions editor, a port of Orpheus 3.06's
 * OrpExn.dll (ImageBase 0x23800000; each function gives its address). It
 * edits a language's exceptions (%APPDATA%\OpenOrpheus\Lexicon\NNNNN.exc):
 * rules that make the engine say a word, or part of one, as the user writes
 * it, in the language's phonemes (its .phm: names such as _AE, Arpabet-like
 * for English). Its exports are the original's: TTS_ExnInit, TTS_ExnEdit,
 * TTS_ExnUninit. The engine is OpenOrpheus.dll beside it, whose own audio
 * device plays the previews. The dialogs, menu and keys are the original's
 * (dialogs.rc, from tools/extract_dialogs.py); the texts are its prompts,
 * in the [exnedit] section of the prompts' file the engine shares. */
#ifndef OO_OPENOEXN_H
#define OO_OPENOEXN_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

#define OX_ENGINE L"OpenOrpheus.dll"

/* A prompt: its key and its text (the English one starts with "x") */
typedef struct ox_prompt {
    const WCHAR *key;
    const WCHAR *text;
} ox_prompt;

extern const ox_prompt ox_default_prompts[100];   /* prompts.c, from the original */
extern const ox_prompt ox_default_languages[98];

/* The prompts used, by their place in the table */
enum {
    X_OK = 0, X_MAIN_TITLE = 22, X_MAIN_CONFNEWDATA = 29, X_MAIN_CONFDEL = 30, X_EDIT_TYPE_ANY = 37,
    X_ABOUT_VERSION = 44, X_LANG_UNKNOWN = 56, X_IMPORT_TITLE = 61, X_EXPORT_TITLE = 62, X_ERR_TITLE = 70,
    X_ERR_MEMORY = 73, X_ERR_BADCHAR = 74, X_ERR_DUPRULE = 75, X_ERR_BADTARG = 76, X_ERR_NOTFOUND = 77,
    X_ERR_NOFIND = 78, X_ERR_BADVALUE = 79, X_ERR_BADFILE = 80, X_ERR_NOTEXCFILE = 81
};

/* A control's text from a prompt; control -1 is the window's title, or
 * for a menu, the popup at a position */
typedef struct ox_text_map {
    short control, prompt;
} ox_text_map;

/* A rule: what is replaced, by what, and where: 0 anywhere, 1 at the
 * beginning of a word, 2 at its end, 3 the whole word (0x23801840) */
typedef struct ox_rule {
    WCHAR *target, *replacement;
    int type;
} ox_rule;

/* A phoneme of the language's .phm: its name, as rules write it, the
 * engine's code for it, and an example (0x23801940) */
typedef struct ox_phoneme {
    WCHAR *name, *code, *example;
} ox_phoneme;

/* A parameter for TTSSpeak (16 bytes) */
typedef struct ox_param {
    DWORD text_index, phoneme_index, number;
    LONG value;
} ox_param;

/* A growable buffer (0x23801AB0): its bytes, their length, room, and where
 * the next write goes */
typedef struct ox_buffer {
    BYTE *data;
    DWORD length, room, at;
} ox_buffer;

typedef DWORD(WINAPI *ox_open_fn)(DWORD *channel, DWORD method, void *callback);
typedef DWORD(WINAPI *ox_channel_fn)(DWORD channel);
typedef DWORD(WINAPI *ox_speak_fn)(DWORD channel, DWORD count, const ox_param *params, DWORD length, const WCHAR *text);
typedef DWORD(WINAPI *ox_read_status_fn)(DWORD channel, LONG status[2]);
typedef DWORD(WINAPI *ox_ttp_fn)(DWORD channel, DWORD count, const ox_param *params, DWORD length, const WCHAR *text,
                                 WCHAR **grammar, WCHAR **phonemes, WCHAR **prosody);
typedef DWORD(WINAPI *ox_desc_params_fn)(DWORD channel, LONG *count, const BYTE **descs);
typedef DWORD(WINAPI *ox_param_value_fn)(DWORD channel, DWORD number, LONG index, LONG *value);
typedef DWORD(WINAPI *ox_char_set_fn)(DWORD channel, LONG *count, const WCHAR **chars, DWORD which);
typedef DWORD(WINAPI *ox_voices_fn)(DWORD channel, LONG language, LONG *count, const BYTE **infos);

typedef struct ox_state {
    HINSTANCE instance;  /* 0x2383679C */
    int language;        /* 0x2381B048: the language edited, its number */
    HWND window;         /* the main dialog */
    HMENU menu;
    HACCEL keys;
    HFONT font;          /* "Arial Unicode MS", 10 points, for the rules' texts */
    WNDPROC list_proc;   /* 0x2381D874 */
    BOOL in_menu;        /* 0x23837B28 */
    BOOL changed;        /* 0x238375EC: rules not saved */
    WCHAR *chars;        /* 0x238375E0: the language's characters (TTSGetCharSet) */
    BYTE *voices;        /* TTSGetVoices's records, 148 bytes each */
    int voice_count;     /* 0x238375E8 */

    /* the options, kept in OrpTTS.ini's [ExnEdit] */
    int speed, volume, voice, confirm_delete, speak_cursor;
    int type;            /* 0x2381B060: the Rule Editor's type, 3 at first */
    WCHAR target[64], replacement[252];       /* 0x238375F8, 0x23837678 */
    WCHAR find_target[64], find_replacement[252];
    BOOL find_whole;     /* 0x238375F4 */

    /* folders and files */
    WCHAR folder[MAX_PATH];                    /* the DLL's own */
    WCHAR settings_folder[MAX_PATH], lexicon_folder[MAX_PATH];
    WCHAR hlp[MAX_PATH], chm[MAX_PATH], prompts_file[MAX_PATH], language_folder[MAX_PATH];
    ox_prompt prompts[100];
    WCHAR prompt_buffer[10000];

    /* the engine */
    HMODULE engine;
    ox_open_fn open;
    ox_channel_fn close, mute;
    ox_speak_fn speak;
    ox_read_status_fn read_status;
    ox_ttp_fn ttp;
    ox_desc_params_fn desc_params;
    ox_param_value_fn param_value;
    ox_char_set_fn char_set;
    ox_voices_fn get_voices;
    DWORD channel;       /* 0x2381B020: -1 when none */
    int channel_state;   /* 0x23837B04: 0 none, 1 open, 2 the device is another's */

    /* help */
    HMODULE hhctrl;
    HWND(WINAPI *html_help)(HWND, LPCWSTR, UINT, DWORD_PTR);
    HWND help_window;
} ox_state;

extern ox_state g_ox;

/* main.c */
const WCHAR *ox_text(int prompt);
void ox_set_texts(HWND dlg, const ox_text_map *map, int n);
void ox_error(HWND owner, int prompt, DWORD system_error);
int ox_help(DWORD_PTR topic);
void ox_options_save(void);

/* rules.c */
ox_rule *ox_rule_new(const WCHAR *target, const WCHAR *replacement, int type);
void ox_rule_free(ox_rule *r);
BOOL ox_rule_list(HWND dlg, ox_rule *r);
void ox_rules_clear(HWND dlg);
void ox_rule_insert(HWND dlg);
void ox_rule_edit(HWND dlg);
void ox_rule_delete(HWND dlg);
void ox_buttons(HWND dlg, BOOL on);
BOOL ox_chars_valid(const WCHAR *s);
void ox_find(HWND dlg);
void ox_find_next(HWND dlg);
int ox_search(HWND dlg, int after, const WCHAR *target, const WCHAR *replacement, int type, BOOL whole);
void ox_language_change(void);
BOOL ox_save(void);
void ox_import(void);
void ox_export(void);
BOOL ox_confirm_save(HWND owner);
BOOL ox_rules_read(void);
DWORD ox_file_read(const WCHAR *path, char **data, DWORD *size);

/* speech.c */
BOOL ox_engine_load(void);
void ox_engine_free(void);
int ox_channel_open(void);
int ox_channel_close(void);
int ox_stop(void);
int ox_play(const WCHAR *text);
int ox_language_chars(void);
int ox_language_voices(void);
int ox_default_phonemes(HWND dlg);
void ox_languages_fill(HWND dlg);

/* dialogs.c */
INT_PTR CALLBACK ox_main_box(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK ox_edit_box(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK ox_phonemes_box(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK ox_language_box(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK ox_find_box(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK ox_options_box(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK ox_about_box(HWND, UINT, WPARAM, LPARAM);
void ox_font_make(HWND w);

#endif
