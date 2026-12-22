/* OpenOExn.dll's rules (openoexn.h): the main list's rules, finding them,
 * the exceptions file and its text form. From OrpExn.dll 3.06; every
 * function gives the original's address.
 *
 * The exceptions file (%APPDATA%\OpenOrpheus\Lexicon\NNNNN.exc), which the
 * engine reads (docs/formats.md): the common header (0x7C bytes: the file's
 * length, "OrpheusExns", the language's number, "exn", version 3); 8 bytes
 * of zeros; the index's offset, 0, the rules' offset, 0; the index: a count
 * and the rules' first characters, sorted, then, 4-byte aligned, each first
 * character's rules' offset from the rules'; the rules, each first
 * character's ending with 0xE7FF, in turn: the target after its first
 * character, then the replacement, each a word 0xE800 + its length and its
 * characters, each preceded by 0xE720 where the rule holds only at a
 * word's beginning (the target's) or end (the replacement's); the file 4-byte
 * aligned. */
#include "openoexn.h"

#include <commdlg.h>
#include <stdlib.h>
#include <string.h>

/* ---- a rule ---- */

static WCHAR *dup(const WCHAR *s)
{
    WCHAR *d = (WCHAR *)malloc(2 * (wcslen(s) + 1));
    if (d) lstrcpyW(d, s);
    return d;
}

/* 0x23801840: NULL when there is no memory */
ox_rule *ox_rule_new(const WCHAR *target, const WCHAR *replacement, int type)
{
    ox_rule *r = (ox_rule *)malloc(sizeof *r);
    if (!r) return NULL;
    r->target = dup(target);
    r->replacement = dup(replacement);
    r->type = type;
    if (!r->target || !r->replacement) {
        ox_rule_free(r);
        return NULL;
    }
    return r;
}

/* 0x23801920, with the rule itself */
void ox_rule_free(ox_rule *r)
{
    if (!r) return;
    free(r->target);
    free(r->replacement);
    free(r);
}

/* ---- the main list ---- */

/* 0x238034B0: a rule in the main list, its target and replacement cut to
 * 12 and 20 characters with "...", the rule kept with it and chosen;
 * FALSE when the list will not take it (and the rule is freed) */
BOOL ox_rule_list(HWND dlg, ox_rule *r)
{
    WCHAR target[64], replacement[256], line[400];
    LRESULT at;
    lstrcpynW(target, r->target, 64);
    lstrcpynW(replacement, r->replacement, 256);
    if (wcslen(target) > 12) lstrcpyW(target + 12, L"...");
    if (wcslen(replacement) > 20) lstrcpyW(replacement + 20, L"...");
    wsprintfW(line, L"%s\t%s", target, replacement);
    at = SendDlgItemMessageW(dlg, 1000, LB_ADDSTRING, 0, (LPARAM)line);
    if (at == LB_ERR) {
        ox_error(NULL, X_ERR_MEMORY, 0);
        ox_rule_free(r);
        return FALSE;
    }
    SendDlgItemMessageW(dlg, 1000, LB_SETITEMDATA, (WPARAM)at, (LPARAM)r);
    SendDlgItemMessageW(dlg, 1000, LB_SETCURSEL, (WPARAM)at, 0);
    return TRUE;
}

static ox_rule *rule_at(HWND dlg, LRESULT k)
{
    return (ox_rule *)SendDlgItemMessageW(dlg, 1000, LB_GETITEMDATA, (WPARAM)k, 0);
}

/* 0x23803610 */
void ox_rules_clear(HWND dlg)
{
    LRESULT n = SendDlgItemMessageW(dlg, 1000, LB_GETCOUNT, 0, 0), k;
    if (n == LB_ERR || !n) return;
    for (k = 0; k < n; ++k) ox_rule_free(rule_at(dlg, k));
    SendDlgItemMessageW(dlg, 1000, LB_RESETCONTENT, 0, 0);
}

/* 0x23803910: Edit and Delete on or off; the focus to the list when it
 * was on one of them going off */
void ox_buttons(HWND dlg, BOOL on)
{
    HWND focus = GetFocus();
    if (!on && (focus == GetDlgItem(dlg, 1002) || focus == GetDlgItem(dlg, 1003))) SetFocus(GetDlgItem(dlg, 1000));
    EnableWindow(GetDlgItem(dlg, 1002), on);
    EnableWindow(GetDlgItem(dlg, 1003), on);
}

/* 0x23803980: whether every character is one of the language's */
BOOL ox_chars_valid(const WCHAR *s)
{
    if (!g_ox.chars || !s) return TRUE;
    for (; *s; ++s)
        if (!wcschr(g_ox.chars, *s)) return FALSE;
    return TRUE;
}

/* 0x23803370: a new rule from the Rule Editor */
void ox_rule_insert(HWND dlg)
{
    ox_rule *r;
    g_ox.replacement[0] = 0;
    g_ox.target[0] = 0;
    g_ox.type = 3;
    if (!DialogBoxParamW(g_ox.instance, L"Edit", dlg, ox_edit_box, 0)) return;
    r = ox_rule_new(g_ox.target, g_ox.replacement, g_ox.type);
    if (!r) {
        ox_error(dlg, X_ERR_MEMORY, 0);
        return;
    }
    if (!ox_rule_list(dlg, r)) return;
    g_ox.changed = TRUE;
    ox_buttons(dlg, TRUE);
}

/* 0x23803690: the chosen rule in the Rule Editor; its target's first
 * character is '@' while it is open, so that the editor does not find it
 * as a rule for the same word */
void ox_rule_edit(HWND dlg)
{
    LRESULT at = SendDlgItemMessageW(dlg, 1000, LB_GETCURSEL, 0, 0);
    ox_rule *r, *n;
    WCHAR first;
    if (at == LB_ERR) return;
    r = rule_at(dlg, at);
    lstrcpynW(g_ox.target, r->target, 64);
    lstrcpynW(g_ox.replacement, r->replacement, 252);
    g_ox.type = r->type;
    first = r->target[0];
    r->target[0] = L'@';
    if (!DialogBoxParamW(g_ox.instance, L"Edit", dlg, ox_edit_box, 0)) {
        r->target[0] = first;
        return;
    }
    ox_rule_free(r);
    SendDlgItemMessageW(dlg, 1000, LB_DELETESTRING, (WPARAM)at, 0);
    n = ox_rule_new(g_ox.target, g_ox.replacement, g_ox.type);
    if (!n) {
        ox_error(dlg, X_ERR_MEMORY, 0);
        return;
    }
    if (ox_rule_list(dlg, n)) g_ox.changed = TRUE;
}

/* 0x23803860: the chosen rule gone, the next (or the last) chosen */
void ox_rule_delete(HWND dlg)
{
    const LRESULT n = SendDlgItemMessageW(dlg, 1000, LB_GETCOUNT, 0, 0);
    LRESULT at = SendDlgItemMessageW(dlg, 1000, LB_GETCURSEL, 0, 0);
    if (at == LB_ERR) return;
    ox_rule_free(rule_at(dlg, at));
    SendDlgItemMessageW(dlg, 1000, LB_DELETESTRING, (WPARAM)at, 0);
    g_ox.changed = TRUE;
    if (n == 1) {
        ox_buttons(dlg, FALSE);
        return;
    }
    if (at == n - 1) --at;
    SendDlgItemMessageW(dlg, 1000, LB_SETCURSEL, (WPARAM)at, 0);
}

/* ---- finding ---- */

/* 0x23803A90: the first rule after `after` (-1 from the first) whose target
 * and replacement hold the texts given (are them, when `whole`), an empty
 * text matching any, and whose type is `type` (255 any); -1 when none */
int ox_search(HWND dlg, int after, const WCHAR *target, const WCHAR *replacement, int type, BOOL whole)
{
    const LRESULT n = SendDlgItemMessageW(dlg, 1000, LB_GETCOUNT, 0, 0);
    LRESULT k;
    if (n == LB_ERR || (after > n && after != -1) || (!wcslen(target) && !wcslen(replacement))) return -1;
    for (k = after == -1 ? 0 : after + 1; k < n; ++k) {
        const ox_rule *r = rule_at(dlg, k);
        if (!r) return -1;
        if (wcslen(target) && (whole ? wcscmp(r->target, target) != 0 : !wcsstr(r->target, target))) continue;
        if (wcslen(replacement) && (whole ? wcscmp(r->replacement, replacement) != 0 : !wcsstr(r->replacement, replacement)))
            continue;
        if (type == 255 || r->type == type) return (int)k;
    }
    return -1;
}

/* 0x238039C0: Find Rule, the rule it finds chosen and spoken as if the
 * user had moved to it */
void ox_find(HWND dlg)
{
    INT_PTR at = DialogBoxParamW(g_ox.instance, L"Find", dlg, ox_find_box, 0);
    if (at == -1) return;
    SendDlgItemMessageW(dlg, 1000, LB_SETCURSEL, (WPARAM)at, 0);
    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(1000, LBN_SELCHANGE), 0);
}

/* 0x23803A10: the next rule Find Rule's texts find, after the one chosen */
void ox_find_next(HWND dlg)
{
    const LRESULT at = SendDlgItemMessageW(dlg, 1000, LB_GETCURSEL, 0, 0);
    const int found = ox_search(dlg, (int)at, g_ox.find_target, g_ox.find_replacement, 255, g_ox.find_whole);
    if (found == -1) {
        ox_error(dlg, X_ERR_NOTFOUND, 0);
        return;
    }
    SendDlgItemMessageW(dlg, 1000, LB_SETCURSEL, (WPARAM)found, 0);
    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(1000, LBN_SELCHANGE), 0);
}

/* ---- the language ---- */

/* 0x23803C60: another language's rules, once the user has chosen it */
void ox_language_change(void)
{
    INT_PTR language = DialogBoxParamW(g_ox.instance, L"Lang", g_ox.window, ox_language_box, 0);
    if (!language) return;
    ox_rules_clear(g_ox.window);
    g_ox.language = (int)language;
    ox_language_chars();
    ox_language_voices();
    SendDlgItemMessageW(g_ox.window, 1000, WM_SETREDRAW, FALSE, 0);
    ox_rules_read();
    SendDlgItemMessageW(g_ox.window, 1000, WM_SETREDRAW, TRUE, 0);
    g_ox.changed = FALSE;
    g_ox.voice = 0;
    ox_buttons(g_ox.window, SendDlgItemMessageW(g_ox.window, 1000, LB_GETCOUNT, 0, 0) > 0);
}

/* 0x23803E70: the changes saved, if the user says so: FALSE when they
 * cancel */
BOOL ox_confirm_save(HWND owner)
{
    switch (MessageBoxW(owner, ox_text(X_MAIN_CONFNEWDATA), ox_text(X_MAIN_TITLE), MB_YESNOCANCEL | MB_ICONQUESTION)) {
    case IDCANCEL:
        return FALSE;
    case IDYES:
        return ox_save();
    default:
        return TRUE;
    }
}

/* ---- files ---- */

/* 0x238046C0: a file's bytes, with a 0 after them: 0, or the system's
 * error (13 for an empty file, 8 for no memory) */
DWORD ox_file_read(const WCHAR *path, char **data, DWORD *size)
{
    DWORD got = 0, e;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return GetLastError();
    *size = GetFileSize(f, NULL);
    if (!*size) {
        CloseHandle(f);
        return 13;
    }
    *data = (char *)malloc(*size + 1);
    if (!*data) {
        CloseHandle(f);
        return 8;
    }
    ReadFile(f, *data, *size, &got, NULL);
    if (got != *size) {
        e = GetLastError();
        CloseHandle(f);
        return e;
    }
    (*data)[*size] = 0;
    CloseHandle(f);
    return 0;
}

/* 0x23804780: bytes written as a file; none deletes it: 0, or the
 * system's error */
static DWORD file_write(const WCHAR *path, const void *data, DWORD size)
{
    DWORD done = 0, e;
    HANDLE f;
    if (!data || !size) {
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES || DeleteFileW(path)) return 0;
        return GetLastError();
    }
    f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return GetLastError();
    WriteFile(f, data, size, &done, NULL);
    if (done != size) {
        e = GetLastError();
        CloseHandle(f);
        return e;
    }
    CloseHandle(f);
    return 0;
}

static void exceptions_path(WCHAR *path) { wsprintfW(path, L"%s\\%05d.exc", g_ox.lexicon_folder, g_ox.language); }

/* ---- the buffer the exceptions file is written into ---- */

/* 0x23801AE0: n bytes at the buffer's place, the room grown by 1024 at a
 * time; FALSE when there is no memory */
static BOOL put(ox_buffer *b, const void *src, DWORD n)
{
    while (n + b->at >= b->room) {
        BYTE *d = (BYTE *)realloc(b->data, b->room + 1024);
        if (!d) return FALSE;
        b->data = d;
        b->room += 1024;
    }
    memcpy(b->data + b->at, src, n);
    b->at += n;
    if (b->at > b->length) b->length = b->at;
    return TRUE;
}

static BOOL put16(ox_buffer *b, WORD w) { return put(b, &w, 2); }
static BOOL put32(ox_buffer *b, DWORD d) { return put(b, &d, 4); }

/* 0x23805400: zeros to a multiple of 4 */
static BOOL align4(ox_buffer *b)
{
    static const BYTE zero = 0;
    while (b->length & 3)
        if (!put(b, &zero, 1)) return FALSE;
    return TRUE;
}

/* 0x238052D0: a rule: [0xE720] 0xE800 + n, the target after its first
 * character; [0xE720] 0xE800 + m, the replacement */
static BOOL rule_put(ox_buffer *b, const ox_rule *r)
{
    const DWORD n = (DWORD)wcslen(r->target) - 1, m = (DWORD)wcslen(r->replacement);
    if ((r->type == 1 || r->type == 3) && !put16(b, 0xE720)) return FALSE;
    if (!put16(b, (WORD)(0xE800 + n)) || (n && !put(b, r->target + 1, 2 * n))) return FALSE;
    if ((r->type == 2 || r->type == 3) && !put16(b, 0xE720)) return FALSE;
    return put16(b, (WORD)(0xE800 + m)) && (!m || put(b, r->replacement, 2 * m));
}

static int first_compare(const void *a, const void *b) { return *(const WORD *)a - *(const WORD *)b; }

/* 0x23804C00: the rules written as the language's exceptions file (none
 * deletes it); FALSE when it cannot be, with a message */
BOOL ox_save(void)
{
    HWND dlg = g_ox.window;
    WCHAR path[MAX_PATH + 16];
    const LRESULT count = SendDlgItemMessageW(dlg, 1000, LB_GETCOUNT, 0, 0);
    ox_buffer file = {0}, firsts = {0};
    BYTE header[0x7C];
    DWORD index_at, table_at, rules_at, groups = 0, e;
    LRESULT k;
    int type;
    WCHAR number[8];
    BOOL ok = FALSE;

    exceptions_path(path);
    g_ox.changed = FALSE;
    if (!count || count == LB_ERR) {
        e = file_write(path, NULL, 0);
        if (e) {
            ox_error(dlg, 0, e);
            return FALSE;
        }
        return TRUE;
    }
    memset(header, 0, sizeof header);
    memset(header, 0xCD, 4);
    memcpy(header + 4, L"OrpheusExns", 24);
    wsprintfW(number, L"%05d", g_ox.language);
    memcpy(header + 0x24, number, 2 * (wcslen(number) + 1));
    memcpy(header + 0x34, L"exn", 8);
    header[0x74] = 3;
    header[0x76] = 6;
    if (!put(&file, header, sizeof header) || !put32(&file, 0) || !put32(&file, 0)) goto failed;
    index_at = file.at;
    if (!put32(&file, 0xCDCDCDCDu) || !put32(&file, 0) || !put32(&file, 0xCDCDCDCDu) || !put32(&file, 0)) goto failed;
    /* the index: the first characters, each once, sorted */
    file.at = index_at;
    if (!put32(&file, file.length)) goto failed;
    file.at = file.length;
    for (k = 0; k < count; ++k) {
        const ox_rule *r = rule_at(dlg, k);
        DWORD i;
        if (!r) goto failed;
        for (i = 0; i < groups && ((WORD *)firsts.data)[i] != r->target[0]; ++i) {
        }
        if (i == groups) {
            if (!put16(&firsts, r->target[0])) goto failed;
            ++groups;
        }
    }
    qsort(firsts.data, groups, 2, first_compare);
    if (!put32(&file, groups) || (groups && !put(&file, firsts.data, 2 * groups)) || !align4(&file)) goto failed;
    table_at = file.at;
    for (k = 0; k < (LRESULT)groups; ++k)
        if (!put32(&file, 0xCDCDCDCDu)) goto failed;
    rules_at = file.at;
    file.at = index_at + 8;
    if (!put32(&file, rules_at)) goto failed;
    file.at = rules_at;
    /* each first character's rules: by type, whole words first, each
     * type's in the list's order backwards */
    for (k = 0; k < (LRESULT)groups; ++k) {
        const WORD first = ((WORD *)firsts.data)[k];
        const DWORD here = file.at;
        file.at = table_at + 4 * (DWORD)k;
        if (!put32(&file, here - rules_at)) goto failed;
        file.at = here;
        for (type = 3; type >= 0; --type) {
            LRESULT i;
            for (i = count; i > 0; --i) {
                const ox_rule *r = rule_at(dlg, i - 1);
                if (!r) goto failed;
                if (r->target[0] == first && r->type == type && !rule_put(&file, r)) goto failed;
            }
        }
        if (!put16(&file, 0xE7FF)) goto failed;
    }
    if (!align4(&file)) goto failed;
    file.at = 0;
    if (!put32(&file, file.length)) goto failed;
    e = file_write(path, file.data, file.length);
    free(file.data);
    free(firsts.data);
    if (e) {
        ox_error(dlg, 0, e);
        return FALSE;
    }
    return TRUE;

failed: /* 0x23805240 */
    free(file.data);
    free(firsts.data);
    ox_error(dlg, X_ERR_MEMORY, 0);
    return ok;
}

/* 0x238059C0: the common header's format and version */
static BOOL header_ok(const BYTE *f)
{
    WORD version;
    memcpy(&version, f + 116, 2);
    return *(const DWORD *)f && !memcmp(f + 4, L"OrpheusExns", 24) && (short)version <= 3;
}

/* 0x23804810: the language's exceptions file read into the list; none is
 * no rules. A file that is not one, or is damaged, gives a message. */
BOOL ox_rules_read(void)
{
    HWND dlg = g_ox.window;
    WCHAR path[MAX_PATH + 16], target[600], replacement[600];
    char *data = NULL;
    DWORD size = 0, e, count, k = 0, index_off, rules_off;
    const BYTE *f;
    const WCHAR *index, *p, *end;
    BOOL ok = TRUE;

    exceptions_path(path);
    e = ox_file_read(path, &data, &size);
    if (e) {
        if (e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND) ox_error(dlg, 0, e);
        return FALSE;
    }
    f = (const BYTE *)data;
    if (size < 0x7C || *(const DWORD *)f != size || !header_ok(f)) {
        free(data);
        ox_error(dlg, X_ERR_NOTEXCFILE, 0);
        return FALSE;
    }
    index_off = *(const DWORD *)(f + 132);
    rules_off = *(const DWORD *)(f + 140);
    if (size < 0x94 || *(const WORD *)(f + 124) || *(const WORD *)(f + 126) || *(const DWORD *)(f + 128) ||
        index_off > size || index_off < 0x94 || *(const DWORD *)(f + 136) || rules_off > size || rules_off < 0x94 ||
        *(const DWORD *)(f + 144)) {
        free(data);
        ox_error(dlg, X_ERR_BADFILE, 0);
        return FALSE;
    }
    index = (const WCHAR *)(f + index_off);
    count = *(const DWORD *)index;
    p = (const WCHAR *)(f + rules_off);
    end = (const WCHAR *)(f + size);
    while (k < count && p < end) {
        WORD w, n, i;
        int type = 0;
        ox_rule *r;
        target[0] = index[2 + k];
        w = *p++;
        if (p >= end) { ok = FALSE; break; }
        if (w == 0xE720) {
            w = *p++;
            type = 1;
            if (p >= end) { ok = FALSE; break; }
        }
        if (w < 0xE800 || w > 0xE9FF) { ok = FALSE; break; }
        n = (WORD)(w - 0xE800);
        for (i = 0; i < n; ++i) {
            target[1 + i] = *p++;
            if (p >= end) break;
        }
        if (i < n) { ok = FALSE; break; }
        target[1 + n] = 0;
        w = *p++;
        if (p >= end) { ok = FALSE; break; }
        if (w == 0xE720) {
            w = *p++;
            type = (type != 0) + 2;
            if (p >= end) { ok = FALSE; break; }
        }
        if ((WORD)(w + 6144) > 0x1FF) { ok = FALSE; break; }
        n = (WORD)(w - 0xE800);
        for (i = 0; i < n; ++i) {
            replacement[i] = *p++;
            if (p >= end) break;
        }
        if (i < n) { ok = FALSE; break; }
        replacement[n] = 0;
        if (!ox_chars_valid(target) || !ox_chars_valid(replacement)) { ok = FALSE; break; }
        r = ox_rule_new(target, replacement, type);
        if (!r) { ok = FALSE; break; }
        ox_rule_list(dlg, r);
        if (p < end && *p == 0xE7FF) { /* the first character's last rule */
            ++p;
            ++k;
        }
    }
    if (!ok) ox_error(dlg, X_ERR_BADFILE, 0);
    free(data);
    SendDlgItemMessageW(dlg, 1000, LB_SETCURSEL, 0, 0);
    return TRUE;
}

/* ---- the text form: import and export ---- */

/* 0x23803F30: the file to import from, or to export to. The original gives
 * the dialog a one-character buffer for the file's title, with room said
 * to be 260: here it asks for no title. */
static BOOL file_choose(WCHAR *path, BOOL save)
{
    static const WCHAR filter[] = L"Text Files (*.TXT)\0*.txt\0All files (*.*)\0*.*\0";
    OPENFILENAMEW ofn;
    path[0] = 0;
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = g_ox.window;
    ofn.lpstrFilter = filter;
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = path;
    ofn.nMaxFile = 260;
    ofn.lpstrInitialDir = L".";
    ofn.lpstrDefExt = L"txt";
    if (save) {
        ofn.lpstrTitle = ox_text(X_EXPORT_TITLE);
        ofn.Flags = 0x806;
        return GetSaveFileNameW(&ofn);
    }
    ofn.lpstrTitle = ox_text(X_IMPORT_TITLE);
    ofn.Flags = 0x1804;
    return GetOpenFileNameW(&ofn);
}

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

/* 0x23805740: three fields split at tabs; FALSE unless there are three
 * and no more */
static BOOL fields(const char *s, char *a, char *b, char *c)
{
    for (; *s && *s != '\t'; ++s) *a++ = *s;
    *a = 0;
    if (!*s) return FALSE;
    for (++s; *s && *s != '\t'; ++s) *b++ = *s;
    *b = 0;
    if (!*s) return FALSE;
    for (++s; *s && *s != '\t'; ++s) *c++ = *s;
    *c = 0;
    return *s != '\t';
}

/* 0x23805B40 */
static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* 0x23805A10: a field's text, "\xxxx" (4 hex digits) a character; its
 * length, 0 when a "\" is not followed by four digits */
static int unescape(const char *s, WCHAR *out)
{
    WCHAR *o = out;
    while (*s) {
        int n, v = 0;
        if (*s != '\\') {
            *o++ = (BYTE)*s++;
            continue;
        }
        ++s;
        for (n = 0; n < 4 && hex_digit(*s) >= 0; ++n) v = 16 * v + hex_digit(*s++);
        if (n != 4) {
            *o = 0;
            return 0;
        }
        *o++ = (WCHAR)v;
    }
    *o = 0;
    return (int)(o - out);
}

/* 0x23805AA0: a text with each character outside ' '..'~' as "\xxxx" */
static DWORD escape(const WCHAR *s, char *out)
{
    char *o = out;
    for (; *s; ++s) {
        if (*s < 0x20 || *s > 0x7E) {
            WCHAR code[8];
            int i;
            wsprintfW(code, L"\\%04x", *s);
            for (i = 0; i < 5; ++i) *o++ = (char)code[i];
        } else {
            *o++ = (char)*s;
        }
    }
    *o = 0;
    return (DWORD)(o - out);
}

/* 0x23803D40, 0x23805440: rules from a text file, one a line: target,
 * replacement and type (A anywhere, B beginning, E end, W whole word, the
 * default) at tabs; each replaces a rule of the same target and type */
void ox_import(void)
{
    HWND dlg = g_ox.window;
    WCHAR path[MAX_PATH], target[600], replacement[600];
    char line[600], a[600], b[600], c[600];
    char *data = NULL;
    const char *next;
    DWORD size = 0, e;
    if (!file_choose(path, FALSE)) return;
    SendDlgItemMessageW(dlg, 1000, WM_SETREDRAW, FALSE, 0);
    e = ox_file_read(path, &data, &size);
    if (e) {
        ox_error(dlg, 0, e);
    } else if (data) {
        for (next = data; next && *next;) {
            int type = 3, ok, found;
            ox_rule *r;
            next = line_take(next, line);
            if (!fields(line, a, b, c)) continue;
            ok = unescape(a, target) > 0;
            unescape(b, replacement);
            if (!strcmp(c, "A")) type = 0;
            if (!strcmp(c, "B")) type = 1;
            if (!strcmp(c, "E")) type = 2;
            if (!strcmp(c, "W")) type = 3;
            if (!ox_chars_valid(target) || !ox_chars_valid(replacement) || !ok) continue;
            found = ox_search(dlg, -1, target, L"", type, TRUE);
            if (found != -1) {
                SendDlgItemMessageW(dlg, 1000, LB_SETCURSEL, (WPARAM)found, 0);
                ox_rule_delete(dlg);
            }
            r = ox_rule_new(target, replacement, type);
            if (!r) break;
            if (ox_rule_list(dlg, r)) g_ox.changed = TRUE;
        }
        free(data);
    }
    SendDlgItemMessageW(dlg, 1000, LB_SETCURSEL, 0, 0);
    SendDlgItemMessageW(dlg, 1000, WM_SETREDRAW, TRUE, 0);
    ox_buttons(dlg, SendDlgItemMessageW(dlg, 1000, LB_GETCOUNT, 0, 0) > 0);
}

/* 0x23803E10, 0x238057D0: the rules as a text file, one a line */
void ox_export(void)
{
    static const char types[4] = {'A', 'B', 'E', 'W'};
    HWND dlg = g_ox.window;
    WCHAR path[MAX_PATH];
    const LRESULT count = SendDlgItemMessageW(dlg, 1000, LB_GETCOUNT, 0, 0);
    ox_buffer b = {0};
    char target[3200], replacement[3200];
    LRESULT k;
    DWORD e;
    if (!file_choose(path, TRUE)) return;
    if (!count || count == LB_ERR) {
        e = file_write(path, NULL, 0);
        if (e) ox_error(dlg, 0, e);
        return;
    }
    for (k = 0; k < count; ++k) {
        const ox_rule *r = rule_at(dlg, k);
        DWORD n, m;
        if (!r) break;
        n = escape(r->target, target);
        m = escape(r->replacement, replacement);
        if (!put(&b, target, n) || !put(&b, "\t", 1) || !put(&b, replacement, m) || !put(&b, "\t", 1) ||
            !put(&b, &types[r->type & 3], 1) || !put(&b, "\r\n", 2)) {
            free(b.data);
            ox_error(dlg, X_ERR_MEMORY, 0);
            return;
        }
    }
    e = file_write(path, b.data, b.length);
    free(b.data);
    if (e) ox_error(dlg, 0, e);
}
