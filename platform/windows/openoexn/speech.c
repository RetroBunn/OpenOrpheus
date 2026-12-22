/* OpenOExn.dll's speech (openoexn.h): the engine beside it, the channel
 * the previews play on, the language's characters and voices, the default
 * phonemes of a word, and the languages. From OrpExn.dll 3.06; every
 * function gives the original's address.
 *
 * The original opens its channel on the callback method and plays what it
 * gets through Wave Out itself, on the default device (0x23806780 to
 * 0x23806C70), telling the engine whether it still plays (TTSSetStatus).
 * OpenOExn opens it on the engine's own audio device (audio method 0), the
 * user's choice, so the previews play as all OpenOrpheus speech does, on the
 * output device its settings name, and the device reports when they end.
 * That device is channel 0's: when the program the editor runs in has
 * channel 0 open already, there are no previews, as the original has none
 * when it cannot open its channel. */
#include "openoexn.h"

#include <stdlib.h>
#include <string.h>

/* 0x23801060, 0x23801130: OpenOrpheus.dll beside the DLL (the original
 * looks for OrpheusPlus.dll, then Orpheus.dll), with the functions the
 * editor uses, each by its name or, failing that, the name with "Ex" */
BOOL ox_engine_load(void)
{
    static const char *const names[10] = {"TTSOpen",       "TTSClose",         "TTSMute",       "TTSSpeak",
                                          "TTSReadStatus", "TTSTTP",           "TTSDescParams", "TTSGetParamValue",
                                          "TTSGetCharSet", "TTSGetVoices"};
    FARPROC fn[10];
    WCHAR path[MAX_PATH + 32];
    char ex[32];
    int k;

    if (g_ox.engine) ox_engine_free();
    lstrcpyW(path, g_ox.folder);
    lstrcatW(path, OX_ENGINE);
    g_ox.engine = LoadLibraryW(path);
    if (!g_ox.engine) return FALSE;
    for (k = 0; k < 10; ++k) {
        fn[k] = GetProcAddress(g_ox.engine, names[k]);
        if (!fn[k]) {
            lstrcpyA(ex, names[k]);
            lstrcatA(ex, "Ex");
            fn[k] = GetProcAddress(g_ox.engine, ex);
        }
        if (!fn[k]) {
            ox_engine_free();
            return FALSE;
        }
    }
    g_ox.open = (ox_open_fn)(void *)fn[0];
    g_ox.close = (ox_channel_fn)(void *)fn[1];
    g_ox.mute = (ox_channel_fn)(void *)fn[2];
    g_ox.speak = (ox_speak_fn)(void *)fn[3];
    g_ox.read_status = (ox_read_status_fn)(void *)fn[4];
    g_ox.ttp = (ox_ttp_fn)(void *)fn[5];
    g_ox.desc_params = (ox_desc_params_fn)(void *)fn[6];
    g_ox.param_value = (ox_param_value_fn)(void *)fn[7];
    g_ox.char_set = (ox_char_set_fn)(void *)fn[8];
    g_ox.get_voices = (ox_voices_fn)(void *)fn[9];
    return TRUE;
}

/* 0x238015A0 */
void ox_engine_free(void)
{
    if (g_ox.engine) FreeLibrary(g_ox.engine);
    g_ox.engine = NULL;
    g_ox.open = NULL;
    g_ox.close = g_ox.mute = NULL;
    g_ox.speak = NULL;
    g_ox.read_status = NULL;
    g_ox.ttp = NULL;
    g_ox.desc_params = NULL;
    g_ox.param_value = NULL;
    g_ox.char_set = NULL;
    g_ox.get_voices = NULL;
}

/* 0x23805B90: 0, or what TTSOpen gives; 1 (the internal device is open
 * already) leaves the editor without previews */
int ox_channel_open(void)
{
    DWORD r;
    if (!g_ox.engine) return 18;
    if (g_ox.channel_state) return 1;
    r = g_ox.open(&g_ox.channel, 0, NULL);
    if (r) {
        g_ox.channel = (DWORD)-1;
        if (r == 1) {
            g_ox.channel_state = 2;
            return 0;
        }
        return (int)r;
    }
    g_ox.channel_state = 1;
    return 0;
}

/* 0x23805C20 */
int ox_channel_close(void)
{
    if (!g_ox.channel_state) return 4;
    if (g_ox.channel_state == 1) g_ox.close(g_ox.channel);
    g_ox.channel_state = 0;
    g_ox.channel = (DWORD)-1;
    return 0;
}

/* 0x23805F60: what plays, stopped */
int ox_stop(void)
{
    if (g_ox.channel_state != 1) return 4;
    g_ox.mute(g_ox.channel);
    return 0;
}

/* The engine's description of a parameter (TTSDescParams): its type, range and
 * name. The original reads them 16 bytes apart, their size in the 32-bit engine;
 * in the 64-bit one the name's pointer makes them 24. */
typedef struct ox_desc {
    DWORD kind;
    LONG min;
    LONG max;
    const WCHAR *name;
} ox_desc;

/* the range of parameter 12, the language */
static void language_range(const BYTE *descs, LONG *first, LONG *last)
{
    const ox_desc *d = (const ox_desc *)(const void *)descs + 12;
    *first = d->min;
    *last = d->max;
}

/* 0x23806000: the parameter that chooses the language `language` (number
 * 12, its place among the languages): 0, 8 when it is not installed, or
 * the engine's error */
static int language_param(ox_param *p, int language)
{
    LONG count = 0, value = -1, k, last;
    const BYTE *descs = NULL;
    DWORD r = g_ox.desc_params(g_ox.channel, &count, &descs);
    if (r) return (int)r;
    language_range(descs, &k, &last);
    for (; k <= last; ++k) {
        r = g_ox.param_value(g_ox.channel, 12, k, &value);
        if (r) return (int)r;
        if (value == language) {
            p->text_index = p->phoneme_index = 0;
            p->number = 12;
            p->value = k;
            return 0;
        }
    }
    return 8;
}

/* 0x23805C60: the options as parameters (spelling, skim, exceptions and
 * anomalies off; the speed, the test voice and the volume), set by
 * speaking a space with them, then stopped */
static int options_params(ox_param p[7])
{
    static const DWORD numbers[7] = {2, 3, 15, 16, 0, 7, 8};
    int k;
    DWORD r;
    for (k = 0; k < 7; ++k) {
        p[k].text_index = p[k].phoneme_index = 0;
        p[k].number = numbers[k];
        p[k].value = 0;
    }
    p[4].value = g_ox.speed;
    p[5].value = g_ox.voice;
    p[6].value = g_ox.volume;
    r = g_ox.speak(g_ox.channel, 7, p, 1, L" ");
    if (r) return (int)r;
    ox_stop();
    return 0;
}

/* 0x23805F80: a text spoken in the language edited with the options */
int ox_play(const WCHAR *text)
{
    ox_param p[8];
    int r;
    if (g_ox.channel_state != 1) return 4;
    r = language_param(&p[0], g_ox.language);
    if (r) return r;
    r = options_params(&p[1]);
    if (r) return r;
    return (int)g_ox.speak(g_ox.channel, 8, p, (DWORD)wcslen(text), text);
}

/* The channel's language set by speaking a space in it, and its speech
 * waited for (0x238062E0, 0x23805D20) */
static int language_set(void)
{
    ox_param p;
    LONG status[2] = {0, 0};
    int r = language_param(&p, g_ox.language);
    if (r) return r;
    r = (int)g_ox.speak(g_ox.channel, 1, &p, 1, L" ");
    if (r) return r;
    do {
        Sleep(100);
        g_ox.read_status(g_ox.channel, status);
    } while (status[0]);
    ox_stop();
    return 0;
}

/* 0x238062E0: the language's characters (TTSGetCharSet's, all four
 * kinds), which rules may use */
int ox_language_chars(void)
{
    LONG count = 0;
    const WCHAR *chars = NULL;
    int r;
    if (g_ox.channel_state != 1) return 4;
    r = language_set();
    if (r) return r;
    r = (int)g_ox.char_set(g_ox.channel, &count, &chars, 15);
    if (r) return r;
    free(g_ox.chars);
    g_ox.chars = (WCHAR *)malloc(2 * ((size_t)count + 1));
    if (!g_ox.chars) return 6;
    memcpy(g_ox.chars, chars, 2 * ((size_t)count + 1));
    return 0;
}

/* 0x238063F0: the language's voices, for the test voice's lists */
int ox_language_voices(void)
{
    LONG count = 0;
    const BYTE *infos = NULL;
    DWORD r;
    if (g_ox.channel_state != 1) return 4;
    r = g_ox.get_voices(g_ox.channel, g_ox.language, &count, &infos);
    if (r) return (int)r;
    free(g_ox.voices);
    g_ox.voices = (BYTE *)malloc(148 * (size_t)count + 1);
    if (!g_ox.voices) return 6;
    g_ox.voice_count = (int)count;
    memcpy(g_ox.voices, infos, 148 * (size_t)count);
    return 0;
}

/* 0x238060B0: spaces taken off both ends */
static void trim(WCHAR *s)
{
    WCHAR *end, *from;
    if (!wcslen(s)) return;
    for (end = s + wcslen(s) - 1; end > s && *end == L' '; --end) *end = 0;
    for (from = s; *from == L' '; ++from) {
    }
    if (from != s) memmove(s, from, (wcslen(from) + 1) * sizeof *s);
}

/* 0x23805D20: the target's phonemes as the engine says it (TTSTTP), in
 * the phonemes' names (the .phm's), as the replacement. A code no phoneme
 * has is left out; with none known the replacement stays as it was. */
int ox_default_phonemes(HWND dlg)
{
    WCHAR *grammar = NULL, *phonemes = NULL, *prosody = NULL;
    WCHAR codes[512];
    WCHAR *at = g_ox.replacement;
    LRESULT count, k;
    int r;
    const WCHAR *c;

    if (g_ox.channel_state != 1) return 4;
    r = language_set();
    if (r) return r;
    r = (int)g_ox.ttp(g_ox.channel, 0, NULL, (DWORD)wcslen(g_ox.target), g_ox.target, &grammar, &phonemes, &prosody);
    if (r) return r;
    lstrcpynW(codes, phonemes ? phonemes : L"", 512);
    trim(codes);
    count = SendDlgItemMessageW(dlg, 1041, LB_GETCOUNT, 0, 0);
    if (!count || count == LB_ERR) {
        g_ox.replacement[0] = 0;
        return 0;
    }
    for (c = codes; *c; ++c) {
        const ox_phoneme *found = NULL;
        for (k = 0; k < count && !found; ++k) {
            const ox_phoneme *const p = (const ox_phoneme *)SendDlgItemMessageW(dlg, 1041, LB_GETITEMDATA, (WPARAM)k, 0);
            if (p && p->code[0] == *c) found = p;
        }
        if (found && (size_t)(at - g_ox.replacement) + wcslen(found->name) < 251) {
            lstrcpyW(at, found->name);
            at += wcslen(at);
        }
    }
    return 0;
}

/* 0x23806130: the languages (parameter 12's), each by its name (the
 * prompts' [language] section) and number; the one edited chosen */
void ox_languages_fill(HWND dlg)
{
    LONG count = 0, value = 0, k, first, last;
    const BYTE *descs = NULL;
    WCHAR key[10], name[260], line[300];
    LRESULT at, chosen = -1;
    if (g_ox.desc_params(g_ox.channel, &count, &descs)) return;
    language_range(descs, &first, &last);
    for (k = first; k <= last; ++k) {
        if (g_ox.param_value(g_ox.channel, 12, k, &value)) return;
        wsprintfW(key, L"L%05d", value);
        GetPrivateProfileStringW(L"language", key, ox_text(X_LANG_UNKNOWN), name, 260, g_ox.prompts_file);
        wsprintfW(line, L"%s\t%05d", name, value);
        at = SendDlgItemMessageW(dlg, 1051, LB_ADDSTRING, 0, (LPARAM)line);
        if (at != LB_ERR) SendDlgItemMessageW(dlg, 1051, LB_SETITEMDATA, (WPARAM)at, value);
    }
    for (k = first; k <= last; ++k)
        if (SendDlgItemMessageW(dlg, 1051, LB_GETITEMDATA, (WPARAM)k, 0) == g_ox.language) chosen = k;
    if (chosen != -1) SendDlgItemMessageW(dlg, 1051, LB_SETCURSEL, (WPARAM)chosen, 0);
}
