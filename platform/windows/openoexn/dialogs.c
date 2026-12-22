/* OpenOExn.dll's windows (openoexn.h): the main dialog with its menu, the
 * Rule Editor, the phonemes, the language, Find Rule, the options and
 * About. From OrpExn.dll 3.06; every function gives the original's
 * address. */
#include "openoexn.h"

#include <commctrl.h>
#include <stdlib.h>
#include <string.h>

#include "engine/openorpheus.h"

/* 0x23804210: the font of the rules' texts, Arial Unicode MS at 10 points
 * (Lucida Sans Unicode when it cannot be made) */
void ox_font_make(HWND w)
{
    HDC dc = GetDC(w);
    LOGFONTW lf;
    if (!dc) return;
    if (g_ox.font) {
        DeleteObject(g_ox.font);
        g_ox.font = NULL;
    }
    memset(&lf, 0, sizeof lf);
    lf.lfHeight = -MulDiv(10, GetDeviceCaps(dc, LOGPIXELSY), 72);
    lf.lfCharSet = DEFAULT_CHARSET;
    lstrcpyW(lf.lfFaceName, L"Arial Unicode MS");
    g_ox.font = CreateFontIndirectW(&lf);
    if (!g_ox.font) {
        lstrcpyW(lf.lfFaceName, L"Lucida Sans Unicode");
        g_ox.font = CreateFontIndirectW(&lf);
    }
    ReleaseDC(w, dc);
}

/* ---- the main dialog ---- */

/* 0x23802550: a key in the list told to the dialog first, which takes
 * Insert and Delete */
static LRESULT CALLBACK list_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN) SendMessageW(GetParent(w), WM_VKEYTOITEM, LOWORD(wp), (LPARAM)w);
    return CallWindowProcW(g_ox.list_proc, w, msg, wp, lp);
}

/* Exit, or the dialog closed: once the changes are saved or the user lets
 * them go */
static void main_close(HWND dlg)
{
    ox_stop();
    if (!g_ox.changed || ox_confirm_save(dlg)) DestroyWindow(dlg);
}

/* 0x23801FD0 */
INT_PTR CALLBACK ox_main_box(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    static const ox_text_map texts[6] = {{1001, 23}, {1002, 24}, {1003, 25}, {1004, 26}, {1005, 27}, {1006, 28}};
    static const UINT with_rules[4] = {407, 408, 409, 0}; /* 0x2381B174: off with no rules */
    INT tab = 100;
    LRESULT count, at;
    int k;
    (void)lp;
    switch (msg) {
    case WM_INITMENU:
        count = SendDlgItemMessageW(dlg, 1000, LB_GETCOUNT, 0, 0);
        for (k = 0; with_rules[k]; ++k) EnableMenuItem(g_ox.menu, with_rules[k], count == 0 ? MF_GRAYED : MF_ENABLED);
        return FALSE;
    case WM_ENTERMENULOOP:
        g_ox.in_menu = TRUE;
        return FALSE;
    case WM_EXITMENULOOP:
        g_ox.in_menu = FALSE;
        return FALSE;
    case WM_INITDIALOG:
        ox_font_make(dlg);
        SendDlgItemMessageW(dlg, 1000, WM_SETFONT, (WPARAM)g_ox.font, 0);
        ox_set_texts(dlg, texts, 6);
        SendDlgItemMessageW(dlg, 1000, LB_SETTABSTOPS, 1, (LPARAM)&tab);
        g_ox.list_proc = (WNDPROC)SetWindowLongPtrW(GetDlgItem(dlg, 1000), GWLP_WNDPROC, (LONG_PTR)list_proc);
        return TRUE;
    case WM_HELP:
        if (!g_ox.in_menu) ox_help(501);
        return TRUE;
    case WM_DESTROY:
        SetWindowLongPtrW(GetDlgItem(dlg, 1000), GWLP_WNDPROC, (LONG_PTR)g_ox.list_proc);
        if (g_ox.font) {
            DeleteObject(g_ox.font);
            g_ox.font = NULL;
        }
        ox_rules_clear(dlg);
        if (GetFileAttributesW(g_ox.hlp) != INVALID_FILE_ATTRIBUTES) WinHelpW(dlg, g_ox.hlp, HELP_QUIT, 0);
        PostQuitMessage(0);
        return FALSE;
    case WM_VKEYTOITEM:
        if (LOWORD(wp) == VK_INSERT) {
            SendMessageW(dlg, WM_COMMAND, 1001, 0);
            return -2;
        }
        if (LOWORD(wp) == VK_DELETE) {
            SendMessageW(dlg, WM_COMMAND, 1003, 0);
            return -2;
        }
        return -1;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case 401: /* Open: another language */
            if (!g_ox.changed || ox_confirm_save(dlg)) ox_language_change();
            return FALSE;
        case IDOK:
        case IDCANCEL:
        case 405:
        case 1006:
            main_close(dlg);
            return FALSE;
        case 402:
        case 1004:
            ox_save();
            return FALSE;
        case 403:
            ox_import();
            return FALSE;
        case 404:
            ox_export();
            return FALSE;
        case 406:
            PostMessageW(dlg, WM_COMMAND, 1001, 0);
            return FALSE;
        case 407:
            PostMessageW(dlg, WM_COMMAND, 1002, 0);
            return FALSE;
        case 408:
            PostMessageW(dlg, WM_COMMAND, 1003, 0);
            return FALSE;
        case 409:
            ox_find(dlg);
            return FALSE;
        case 410:
            ox_find_next(dlg);
            return FALSE;
        case 411:
            DialogBoxParamW(g_ox.instance, L"Opts", dlg, ox_options_box, 0);
            return FALSE;
        case 412:
        case 1005:
            ox_help(501);
            return FALSE;
        case 414:
            DialogBoxParamW(g_ox.instance, L"AboutBox", dlg, ox_about_box, 0);
            return FALSE;
        case 1000: /* the list: moving speaks the rule's replacement when the options say so; a double click edits */
            if (HIWORD(wp) == LBN_SELCHANGE && g_ox.speak_cursor) {
                at = SendDlgItemMessageW(dlg, 1000, LB_GETCURSEL, 0, 0);
                if (at != LB_ERR) {
                    const ox_rule *r = (const ox_rule *)SendDlgItemMessageW(dlg, 1000, LB_GETITEMDATA, (WPARAM)at, 0);
                    ox_stop();
                    ox_play(r->replacement);
                }
            } else if (HIWORD(wp) == LBN_DBLCLK) {
                ox_rule_edit(dlg);
            }
            return FALSE;
        case 1001:
            ox_rule_insert(dlg);
            return FALSE;
        case 1002:
            ox_rule_edit(dlg);
            return FALSE;
        case 1003:
            count = SendDlgItemMessageW(dlg, 1000, LB_GETCOUNT, 0, 0);
            if (!count || count == LB_ERR) return FALSE;
            if (g_ox.confirm_delete &&
                MessageBoxW(dlg, ox_text(X_MAIN_CONFDEL), ox_text(X_MAIN_TITLE), 0x10024) != IDYES)
                return FALSE;
            ox_rule_delete(dlg);
            return FALSE;
        }
        return FALSE;
    }
    return FALSE;
}

/* ---- the Rule Editor ---- */

/* The test voices: the language's, the one in use chosen */
static void voices_fill(HWND dlg, int control)
{
    int k;
    for (k = 0; k < g_ox.voice_count; ++k)
        SendDlgItemMessageW(dlg, control, CB_INSERTSTRING, (WPARAM)k, (LPARAM)(g_ox.voices + 148 * (size_t)k));
    SendDlgItemMessageW(dlg, control, CB_SETCURSEL, (WPARAM)g_ox.voice, 0);
}

/* 0x238025A0 */
INT_PTR CALLBACK ox_edit_box(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    static const ox_text_map texts[10] = {{-1, 31},   {1020, 32}, {1022, 33}, {1024, 34}, {1025, 35},
                                          {1026, 36}, {1028, 41}, {1030, 42}, {1, X_OK}, {2, 1}};
    int k;
    (void)lp;
    switch (msg) {
    case WM_HELP:
        ox_help(522);
        return TRUE;
    case WM_INITDIALOG:
        SendDlgItemMessageW(dlg, 1021, WM_SETFONT, (WPARAM)g_ox.font, 0);
        SendDlgItemMessageW(dlg, 1023, WM_SETFONT, (WPARAM)g_ox.font, 0);
        ox_set_texts(dlg, texts, 10);
        SendDlgItemMessageW(dlg, 1021, EM_LIMITTEXT, 60, 0);
        SendDlgItemMessageW(dlg, 1023, EM_LIMITTEXT, 250, 0);
        for (k = 0; k < 4; ++k)
            SendDlgItemMessageW(dlg, 1027, CB_INSERTSTRING, (WPARAM)k, (LPARAM)ox_text(X_EDIT_TYPE_ANY + k));
        voices_fill(dlg, 1029);
        SetDlgItemTextW(dlg, 1021, g_ox.target);
        SetDlgItemTextW(dlg, 1023, g_ox.replacement);
        SendDlgItemMessageW(dlg, 1027, CB_SETCURSEL, (WPARAM)g_ox.type, 0);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case 1030: /* Play: the replacement as written */
            GetDlgItemTextW(dlg, 1023, g_ox.replacement, 250);
            g_ox.voice = (int)SendDlgItemMessageW(dlg, 1029, CB_GETCURSEL, 0, 0);
            ox_stop();
            ox_play(g_ox.replacement);
            return FALSE;
        case 1025: /* Phonemes */
            GetDlgItemTextW(dlg, 1021, g_ox.target, 60);
            GetDlgItemTextW(dlg, 1023, g_ox.replacement, 250);
            if (DialogBoxParamW(g_ox.instance, L"Phon", dlg, ox_phonemes_box, 0)) SetDlgItemTextW(dlg, 1023, g_ox.replacement);
            SendDlgItemMessageW(dlg, 1029, CB_SETCURSEL, (WPARAM)g_ox.voice, 0);
            return FALSE;
        case IDOK:
            ox_stop();
            GetDlgItemTextW(dlg, 1021, g_ox.target, 60);
            GetDlgItemTextW(dlg, 1023, g_ox.replacement, 250);
            g_ox.type = (int)SendDlgItemMessageW(dlg, 1027, CB_GETCURSEL, 0, 0);
            if (g_ox.type == CB_ERR) g_ox.type = 3;
            g_ox.voice = (int)SendDlgItemMessageW(dlg, 1029, CB_GETCURSEL, 0, 0);
            if (!wcslen(g_ox.target)) {
                ox_error(dlg, X_ERR_BADTARG, 0);
                return FALSE;
            }
            if (!ox_chars_valid(g_ox.target) || !ox_chars_valid(g_ox.replacement)) {
                ox_error(dlg, X_ERR_BADCHAR, 0);
                return FALSE;
            }
            if (ox_search(g_ox.window, -1, g_ox.target, L"", g_ox.type, TRUE) != -1) {
                ox_error(dlg, X_ERR_DUPRULE, 0);
                return FALSE;
            }
            EndDialog(dlg, 1);
            return FALSE;
        case IDCANCEL:
            ox_stop();
            EndDialog(dlg, 0);
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

/* ---- the phonemes ---- */

/* 0x238045E0: a line (without its CR, at most 500 characters); the next
 * line's start, or NULL */
static const char *line_take(const char *s, char *out)
{
    unsigned n = 0;
    if (!s || !*s) {
        *out = 0;
        return NULL;
    }
    for (; *s != '\n' && *s && n < 500; ++s)
        if (*s != '\r') out[n++] = *s;
    out[n] = 0;
    if (*s == '\n') ++s;
    return s;
}

/* 0x23804630: three fields split at commas; FALSE unless there are three
 * and no more */
static BOOL fields(const char *s, char *a, char *b, char *c)
{
    for (; *s && *s != ','; ++s) *a++ = *s;
    *a = 0;
    if (!*s) return FALSE;
    for (++s; *s && *s != ','; ++s) *b++ = *s;
    *b = 0;
    if (!*s) return FALSE;
    for (++s; *s && *s != ','; ++s) *c++ = *s;
    *c = 0;
    return *s != ',';
}

static WCHAR *widen(const char *s, UINT page)
{
    WCHAR text[500];
    WCHAR *d;
    if (!MultiByteToWideChar(page, 0, s, -1, text, 500)) return NULL;
    d = (WCHAR *)malloc(2 * (wcslen(text) + 1));
    if (d) lstrcpyW(d, text);
    return d;
}

/* 0x23804350: the language's phonemes (Language\NNNNN\NNNNN.phm, a line
 * each: name, code, example), listed as name and example, each kept with
 * its line; the first chosen. A file that starts with UTF-8's mark is
 * UTF-8, OpenOrpheus's own: Mandarin's codes are above one byte's. */
static BOOL phonemes_load(HWND dlg)
{
    WCHAR path[MAX_PATH + 32], line_text[600];
    char *data = NULL, line[600], a[600], b[600], c[600];
    const char *next;
    DWORD size = 0, e;
    UINT page = CP_ACP;
    wsprintfW(path, L"%s%05d\\%05d.phm", g_ox.language_folder, g_ox.language, g_ox.language);
    e = ox_file_read(path, &data, &size);
    if (e) {
        ox_error(GetFocus(), 0, e);
        return FALSE;
    }
    next = data;
    if (next && !strncmp(next, "\xEF\xBB\xBF", 3)) {
        page = CP_UTF8;
        next += 3;
    }
    while (next && *next) {
        ox_phoneme *p;
        LRESULT at;
        next = line_take(next, line);
        if (!fields(line, a, b, c)) break;
        p = (ox_phoneme *)malloc(sizeof *p);
        if (!p) break;
        p->name = widen(a, page);
        p->code = widen(b, page);
        p->example = widen(c, page);
        if (!p->name || !p->code || !p->example) {
            free(p->name);
            free(p->code);
            free(p->example);
            free(p);
            break;
        }
        wsprintfW(line_text, L"%s\t%s", p->name, p->example);
        at = SendDlgItemMessageW(dlg, 1041, LB_ADDSTRING, 0, (LPARAM)line_text);
        if (at == LB_ERR) break;
        SendDlgItemMessageW(dlg, 1041, LB_SETITEMDATA, (WPARAM)at, (LPARAM)p);
    }
    free(data);
    SendDlgItemMessageW(dlg, 1041, LB_SETCURSEL, 0, 0);
    return TRUE;
}

/* 0x23802940 */
INT_PTR CALLBACK ox_phonemes_box(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    static const ox_text_map texts[9] = {{-1, 47},   {1040, 48}, {1042, 49}, {1044, 50}, {1045, 51},
                                         {1046, 52}, {1048, 53}, {1, X_OK},  {2, 1}};
    INT tab = 100;
    LRESULT n, k, at;
    const ox_phoneme *p;
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        SendDlgItemMessageW(dlg, 1043, WM_SETFONT, (WPARAM)g_ox.font, 0);
        ox_set_texts(dlg, texts, 9);
        SendDlgItemMessageW(dlg, 1041, LB_SETTABSTOPS, 1, (LPARAM)&tab);
        SendDlgItemMessageW(dlg, 1043, EM_LIMITTEXT, 250, 0);
        phonemes_load(dlg);
        voices_fill(dlg, 1047);
        SetDlgItemTextW(dlg, 1043, g_ox.replacement);
        return TRUE;
    case WM_DESTROY:
        n = SendDlgItemMessageW(dlg, 1041, LB_GETCOUNT, 0, 0);
        if (!n || n == LB_ERR) return FALSE;
        for (k = 0; k < n; ++k) {
            ox_phoneme *q = (ox_phoneme *)SendDlgItemMessageW(dlg, 1041, LB_GETITEMDATA, (WPARAM)k, 0);
            if (!q) continue;
            free(q->name);
            free(q->code);
            free(q->example);
            free(q);
        }
        SendDlgItemMessageW(dlg, 1041, LB_RESETCONTENT, 0, 0);
        return FALSE;
    case WM_HELP:
        ox_help(523);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case 1044: /* Add: the chosen phoneme's name into the replacement, where the caret is */
            at = SendDlgItemMessageW(dlg, 1041, LB_GETCURSEL, 0, 0);
            if (at == LB_ERR) return FALSE;
            p = (const ox_phoneme *)SendDlgItemMessageW(dlg, 1041, LB_GETITEMDATA, (WPARAM)at, 0);
            if (p) SendDlgItemMessageW(dlg, 1043, EM_REPLACESEL, 0, (LPARAM)p->name);
            return FALSE;
        case 1045: /* Default: the word's phonemes as the engine says it */
            ox_default_phonemes(dlg);
            SetDlgItemTextW(dlg, 1043, g_ox.replacement);
            return FALSE;
        case 1048: /* Play */
            GetDlgItemTextW(dlg, 1043, g_ox.replacement, 250);
            g_ox.voice = (int)SendDlgItemMessageW(dlg, 1047, CB_GETCURSEL, 0, 0);
            ox_stop();
            ox_play(g_ox.replacement);
            return FALSE;
        case IDOK:
            GetDlgItemTextW(dlg, 1043, g_ox.replacement, 250);
            g_ox.voice = (int)SendDlgItemMessageW(dlg, 1047, CB_GETCURSEL, 0, 0);
            EndDialog(dlg, 1);
            return FALSE;
        case IDCANCEL:
            EndDialog(dlg, 0);
            return TRUE;
        case 1041: /* moving in the list speaks the phoneme when the options say so */
            if (HIWORD(wp) == LBN_SELCHANGE && g_ox.speak_cursor) {
                at = SendDlgItemMessageW(dlg, 1041, LB_GETCURSEL, 0, 0);
                if (at == LB_ERR) return FALSE;
                p = (const ox_phoneme *)SendDlgItemMessageW(dlg, 1041, LB_GETITEMDATA, (WPARAM)at, 0);
                g_ox.voice = (int)SendDlgItemMessageW(dlg, 1047, CB_GETCURSEL, 0, 0);
                ox_stop();
                if (p) ox_play(p->name);
            }
            return FALSE;
        }
        return FALSE;
    }
    return FALSE;
}

/* ---- the language ---- */

/* 0x23802CC0: the language chosen, its number, or 0 */
INT_PTR CALLBACK ox_language_box(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    static const ox_text_map texts[4] = {{-1, 54}, {1050, 55}, {1, X_OK}, {2, 1}};
    INT tab = 140;
    LRESULT at, language;
    (void)lp;
    switch (msg) {
    case WM_HELP:
        ox_help(501);
        return TRUE;
    case WM_INITDIALOG:
        ox_set_texts(dlg, texts, 4);
        SendDlgItemMessageW(dlg, 1051, LB_SETTABSTOPS, 1, (LPARAM)&tab);
        ox_languages_fill(dlg);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            at = SendDlgItemMessageW(dlg, 1051, LB_GETCURSEL, 0, 0);
            language = at == LB_ERR ? LB_ERR : SendDlgItemMessageW(dlg, 1051, LB_GETITEMDATA, (WPARAM)at, 0);
            EndDialog(dlg, language == LB_ERR ? 0 : language);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

/* ---- Find Rule ---- */

/* 0x23802DC0: the rule found, its place, or -1 */
INT_PTR CALLBACK ox_find_box(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    static const ox_text_map texts[6] = {{-1, 57}, {1056, 58}, {1058, 59}, {1060, 60}, {1, X_OK}, {2, 1}};
    BOOL whole;
    int found;
    (void)lp;
    switch (msg) {
    case WM_HELP:
        ox_help(525);
        return TRUE;
    case WM_INITDIALOG:
        SendDlgItemMessageW(dlg, 1057, WM_SETFONT, (WPARAM)g_ox.font, 0);
        SendDlgItemMessageW(dlg, 1059, WM_SETFONT, (WPARAM)g_ox.font, 0);
        ox_set_texts(dlg, texts, 6);
        SendDlgItemMessageW(dlg, 1057, EM_LIMITTEXT, 60, 0);
        SendDlgItemMessageW(dlg, 1059, EM_LIMITTEXT, 250, 0);
        CheckDlgButton(dlg, 1060, BST_UNCHECKED);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            GetDlgItemTextW(dlg, 1057, g_ox.target, 60);
            GetDlgItemTextW(dlg, 1059, g_ox.replacement, 250);
            whole = IsDlgButtonChecked(dlg, 1060) == BST_CHECKED;
            if (!wcslen(g_ox.target) && !wcslen(g_ox.replacement)) {
                ox_error(dlg, X_ERR_NOFIND, 0);
                return FALSE;
            }
            if (!ox_chars_valid(g_ox.target) || !ox_chars_valid(g_ox.replacement)) {
                ox_error(dlg, X_ERR_BADCHAR, 0);
                return FALSE;
            }
            found = ox_search(g_ox.window, -1, g_ox.target, g_ox.replacement, 255, whole);
            if (found == -1) {
                ox_error(dlg, X_ERR_NOTFOUND, 0);
                return FALSE;
            }
            lstrcpyW(g_ox.find_target, g_ox.target);
            lstrcpyW(g_ox.find_replacement, g_ox.replacement);
            g_ox.find_whole = whole;
            EndDialog(dlg, found);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, -1);
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

/* ---- the options ---- */

/* 0x23803010: the preview's speed (1 to 10) and volume (0 to 100), and
 * whether Delete asks and moving in the lists speaks */
INT_PTR CALLBACK ox_options_box(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    static const ox_text_map texts[7] = {{-1, 63}, {1070, 64}, {1073, 65}, {1082, 66}, {1083, 67}, {1, X_OK}, {2, 1}};
    DWORD speed, volume;
    (void)lp;
    switch (msg) {
    case WM_HELP:
        ox_help(528);
        return TRUE;
    case WM_INITDIALOG:
        ox_set_texts(dlg, texts, 7);
        SendDlgItemMessageW(dlg, 1071, EM_LIMITTEXT, 3, 0);
        SendDlgItemMessageW(dlg, 1074, EM_LIMITTEXT, 3, 0);
        SendDlgItemMessageW(dlg, 1072, UDM_SETRANGE, 0, MAKELONG(1000, 10));
        SendDlgItemMessageW(dlg, 1075, UDM_SETRANGE, 0, MAKELONG(100, 0));
        SendDlgItemMessageW(dlg, 1072, UDM_SETPOS, 0, (LPARAM)(WORD)g_ox.speed);
        SendDlgItemMessageW(dlg, 1075, UDM_SETPOS, 0, (LPARAM)(WORD)g_ox.volume);
        CheckDlgButton(dlg, 1082, g_ox.confirm_delete != 0);
        CheckDlgButton(dlg, 1083, g_ox.speak_cursor != 0);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            speed = (DWORD)SendDlgItemMessageW(dlg, 1072, UDM_GETPOS, 0, 0);
            volume = (DWORD)SendDlgItemMessageW(dlg, 1075, UDM_GETPOS, 0, 0);
            if (HIWORD(speed) || HIWORD(volume)) { /* not a number in range */
                ox_error(dlg, X_ERR_BADVALUE, 0);
                return FALSE;
            }
            g_ox.speed = LOWORD(speed);
            g_ox.volume = LOWORD(volume);
            g_ox.confirm_delete = IsDlgButtonChecked(dlg, 1082) == BST_CHECKED;
            g_ox.speak_cursor = IsDlgButtonChecked(dlg, 1083) == BST_CHECKED;
            ox_options_save();
            EndDialog(dlg, 1);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

/* ---- About ---- */

/* 0x23801E60, with OpenOrpheus's details (the user's choice): the
 * editor's name, OpenOrpheus's version, and in place of Meridian One's
 * copyright what it is part of; the registration lines, which the original
 * takes from its installer's record, hidden. */
INT_PTR CALLBACK ox_about_box(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    static const ox_text_map texts[4] = {{-1, 43}, {1033, 22}, {1036, 46}, {1, X_OK}};
    WCHAR text[300];
    (void)lp;
    if (msg == WM_INITDIALOG) {
        ox_set_texts(dlg, texts, 4);
        wsprintfW(text, L"%s %d.%02d", ox_text(X_ABOUT_VERSION), OO_OPENORPHEUS_MAJOR, OO_OPENORPHEUS_MINOR);
        SetDlgItemTextW(dlg, 1034, text);
        SetDlgItemTextW(dlg, 1035, L"Part of OpenOrpheus; not affiliated with Meridian One or Dolphin");
        ShowWindow(GetDlgItem(dlg, 1036), SW_HIDE);
        ShowWindow(GetDlgItem(dlg, 1037), SW_HIDE);
        ShowWindow(GetDlgItem(dlg, 1038), SW_HIDE);
        return TRUE;
    }
    if (msg == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL)) EndDialog(dlg, 1);
    return msg == WM_COMMAND;
}
