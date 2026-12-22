/* OpenOConfig.exe's Voices page and its Edit Voice dialog (openoconfig.h),
 * from Oconfig.exe 3.06; every function gives the original's address.
 *
 * The page keeps the voice lists the original keeps (state.c): the list as
 * saved (UserVoices.vcn, `saved`), the page's copy (`working`), Edit Voice's
 * copy (`edited`) and the voices installed (`installed`), which a user's
 * voice is based on. New copies the chosen voice into a new entry, "Voice
 * nnn", Edit edits one, Delete removes one, all in the page's copy, which
 * OK saves. Every copy of a list gives its voices new keys, as the
 * original's do. The voices' entries are the engine's (oo_voice_entry), and
 * so are the lists' functions (src/engine/voicedata.c). */
#include "openoconfig.h"

#include <commctrl.h>
#include <prsht.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "synth/hmm.h"

/* An entry's words as the original reads them: its flags (+0xE8: 0x10 it
 * has speech units, 0x20 it can be synthesised from analysis, 0x40 by
 * rule), its seven attributes from +0xF4 (pitch, intonation, gender, age,
 * head size, voicing, voicing pulse) and its method (+0x110: 0 speech
 * units, 1 from analysis, 2 by rule). */
enum { E_FLAGS = 0xE8, E_ATTRIBUTES = 0xF4, E_METHOD = 0x110 };

static int32_t get32(const oo_voice_entry *e, int at)
{
    int32_t v;
    memcpy(&v, (const uint8_t *)e + at, 4);
    return v;
}

static void put32(oo_voice_entry *e, int at, int32_t v) { memcpy((uint8_t *)e + at, &v, 4); }

/* OpenOrpheus's own: whether an entry is a compact voice (recording encoding
 * 7, src/synth/compact.c), by its header when it has one, else by its file's
 * name, which the build gives every compact voice (<voice>Compact.vcx) and a
 * user's voice keeps from the voice it is based on. A compact voice is played
 * by its own synthesis, speech units its one method (the user's choice): the
 * engine plays it so whatever its list says, and here it shows so, a voice
 * saved with another method included. */
static BOOL compact_voice(const oo_voice_entry *e)
{
    static const WCHAR tail[] = L"compact.vcx";
    const size_t n = wcslen(tail);
    size_t len;
    if (e->header) return e->header->encoding == OO_COMPACT_ENCODING;
    len = wcsnlen((const WCHAR *)e->name, sizeof e->name / sizeof e->name[0]);
    return len >= n && !_wcsnicmp((const WCHAR *)e->name + len - n, tail, n);
}

/* The entry's method, speech units for a compact voice */
static int32_t method_of(const oo_voice_entry *e) { return compact_voice(e) ? 0 : get32(e, E_METHOD); }

/* The attributes' ranges (0x231245A0: 16-byte records, the range at +4 and
 * +8, then the name of the attribute's key in a voice list) */
static const struct {
    int16_t min, max;
} k_ranges[7] = {{50, 500}, {0, 100}, {0, 2}, {0, 5}, {-50, 50}, {0, 100}, {0, 7}};

/* The voice Edit Voice edits */
static oo_voice_entry *edited_entry(void) { return &g_oc.edited.entries[g_oc.edited_voice]; }

/* A list of voices copied with their numbers. The original's copies number
 * every voice anew, from 0x8000, the installed ones too, so that programs which
 * know a voice by its number lost it (restore_keys, src/engine/voicedata.c). The
 * next voice made has a number no voice had. */
void oc_voices_copy(oo_voice_list *to, const oo_voice_list *from)
{
    int32_t next = from->f008, k;
    for (k = 0; k < from->count; ++k)
        if (from->entries[k].f000 >= next) next = from->entries[k].f000 + 1;
    oo_voice_list_copy(to, from, 0);
    to->f008 = next;
}

/* 0x23105190: the voices of `list` in `language` in a combo box, each with
 * its place in the list; the first chosen */
static LRESULT voices_fill(HWND dlg, int control, const oo_voice_list *list, int32_t language)
{
    LRESULT at, count;
    int32_t i;
    SendDlgItemMessageW(dlg, control, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < list->count; ++i) {
        if (list->entries[i].lang != language) continue;
        at = SendDlgItemMessageW(dlg, control, CB_ADDSTRING, 0, (LPARAM)list->entries[i].voice_name);
        if (at == CB_ERR) return 0;
        SendDlgItemMessageW(dlg, control, CB_SETITEMDATA, (WPARAM)at, i);
    }
    count = SendDlgItemMessageW(dlg, control, CB_GETCOUNT, 0, 0);
    if (count > 0 && count != CB_ERR) SendDlgItemMessageW(dlg, control, CB_SETCURSEL, 0, 0);
    return count;
}

/* 0x23103EB0: the chosen voice's place in its list */
static LRESULT voice_chosen(HWND box)
{
    return SendMessageW(box, CB_GETITEMDATA, (WPARAM)SendMessageW(box, CB_GETCURSEL, 0, 0), 0);
}

/* 0x23107F70: a language's place among those installed, or -1 */
static int32_t language_place(int32_t id)
{
    int32_t k;
    if (!id) return -1;
    for (k = 0; k < g_oc.language_list.count; ++k)
        if (g_oc.language_list.recs[k].id == id) return k;
    return -1;
}

/* ---- the Voices page ---- */

static WNDPROC g_details_box; /* 0x23136108 */

/* 0x23105420: the details take the arrow keys and keep their selection */
static LRESULT CALLBACK details_box(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_GETDLGCODE) return DLGC_WANTARROWS | DLGC_HASSETSEL;
    return CallWindowProcW(g_details_box, w, msg, wp, lp);
}

/* Whether a voice of the page's list is one of the voices installed, as
 * installed: its name, and the name of the voice it is based on, both an
 * installed voice's of its language. OpenOrpheus does not let Delete take
 * those away (the user's choice): the original lets any voice go while its
 * language has two or more, and does not put an installed voice back once
 * it has gone (its Restore button is hidden and does nothing). */
static BOOL voice_installed(const oo_voice_entry *e)
{
    int32_t k;
    if (wcscmp((const WCHAR *)e->voice_name, (const WCHAR *)(e->voice_name + 32))) return FALSE;
    for (k = 0; k < g_oc.installed.count; ++k) {
        const oo_voice_entry *const i = &g_oc.installed.entries[k];
        if (i->lang == e->lang && !wcscmp((const WCHAR *)i->voice_name, (const WCHAR *)e->voice_name)) return TRUE;
    }
    return FALSE;
}

/* Whether the voice chosen is one Delete may take away */
static BOOL voice_deletable(HWND dlg)
{
    const LRESULT v = voice_chosen(GetDlgItem(dlg, 3703));
    return v >= 0 && v < g_oc.working.count && !voice_installed(&g_oc.working.entries[v]);
}

/* 0x23103CF0: the language chosen, its number; its voices listed when it
 * is installed */
static int32_t voices_language(HWND dlg)
{
    const LRESULT at = SendDlgItemMessageW(dlg, 3701, CB_GETCURSEL, 0, 0);
    const int32_t id = (int32_t)SendDlgItemMessageW(dlg, 3701, CB_GETITEMDATA, (WPARAM)at, 0);
    if (id && language_place(id) != -1) voices_fill(dlg, 3703, &g_oc.working, id);
    return id;
}

/* 0x23103DE0: the voice named `name` chosen, else the first */
static void voice_choose(HWND dlg, const uint16_t *name)
{
    LRESULT at = SendDlgItemMessageW(dlg, 3703, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)name);
    const LRESULT count = SendDlgItemMessageW(dlg, 3703, CB_GETCOUNT, 0, 0);
    if (count <= 0 || count == CB_ERR) return;
    if (at < 0 || at >= count) at = 0;
    SendDlgItemMessageW(dlg, 3703, CB_SETCURSEL, (WPARAM)at, 0);
}

/* 0x23103F40: the chosen voice removed from the page's list, when the
 * user says so */
static BOOL voice_delete(HWND dlg)
{
    WCHAR name[72], text[1200];
    LRESULT at, place, length;
    if (!g_oc.voices_language) return FALSE;
    at = SendDlgItemMessageW(dlg, 3703, CB_GETCURSEL, 0, 0);
    place = SendDlgItemMessageW(dlg, 3703, CB_GETITEMDATA, (WPARAM)at, 0);
    length = SendDlgItemMessageW(dlg, 3703, CB_GETLBTEXTLEN, (WPARAM)at, 0);
    if (length == CB_ERR || length > 69) return FALSE;
    if (!voice_deletable(dlg)) return FALSE; /* an installed voice: not in the original */
    SendDlgItemMessageW(dlg, 3703, CB_GETLBTEXT, (WPARAM)at, (LPARAM)name);
    wsprintfW(text, oc_text(P_VOICE_REM), name);
    if (MessageBoxW(dlg, text, oc_text(P_CONFIRM_TITLE), 0x10034) == IDNO) return FALSE;
    oo_voice_list_remove(&g_oc.working, (int32_t)place);
    return TRUE;
}

/* 0x231040D0: the chosen voice's details: its name and method, and its
 * attributes, the first four for a voice of speech units. The original
 * reads the names of the gender and age with no check on the value: a
 * voice list's value out of range gives the first name here. */
static void voice_details(HWND dlg)
{
    static WCHAR text[1024]; /* 0x23129430 */
    const int32_t place = language_place(g_oc.voices_language);
    const LRESULT v = voice_chosen(GetDlgItem(dlg, 3703));
    text[0] = 0;
    if (place != -1 && v != -1 && v < g_oc.working.count) {
        const oo_voice_entry *const e = &g_oc.working.entries[v];
        const int32_t method = method_of(e), gender = get32(e, E_ATTRIBUTES + 8), age = get32(e, E_ATTRIBUTES + 12);
        const WCHAR *const gender_name = oc_text(P_VPAR_NEUTRAL + (gender >= 0 && gender < 3 ? gender : 0));
        const WCHAR *const age_name = oc_text(P_VPAR_BABY + (age >= 0 && age < 6 ? age : 0));
        if (method)
            wsprintfW(text, L"%s:\t%s\r\n%s:\t%s\r\n%s:\t%d\r\n%s:\t%d\r\n%s:\t%s\r\n%s:\t%s\r\n%s:\t%d\r\n%s:\t%d\r\n%s:\t%d\r\n",
                      oc_text(P_INFO_NAME), (LPCWSTR)e->voice_name, oc_text(P_INFO_METHOD),
                      oc_text(P_EDIT_UNITS + (method >= 0 && method < 3 ? method : 2)), oc_text(P_VPAR_PITCH),
                      get32(e, E_ATTRIBUTES), oc_text(P_VPAR_PITCH + 1), get32(e, E_ATTRIBUTES + 4),
                      oc_text(P_VPAR_PITCH + 2), gender_name, oc_text(P_VPAR_PITCH + 3), age_name,
                      oc_text(P_VPAR_PITCH + 4), get32(e, E_ATTRIBUTES + 16), oc_text(P_VPAR_PITCH + 5),
                      get32(e, E_ATTRIBUTES + 20), oc_text(P_VPAR_PITCH + 6), get32(e, E_ATTRIBUTES + 24));
        else
            wsprintfW(text, L"%s:\t%s\r\n%s:\t%s\r\n%s:\t%d\r\n%s:\t%d\r\n%s:\t%s\r\n%s:\t%s\r\n", oc_text(P_INFO_NAME),
                      (LPCWSTR)e->voice_name, oc_text(P_INFO_METHOD), oc_text(P_EDIT_UNITS), oc_text(P_VPAR_PITCH),
                      get32(e, E_ATTRIBUTES), oc_text(P_VPAR_PITCH + 1), get32(e, E_ATTRIBUTES + 4),
                      oc_text(P_VPAR_PITCH + 2), gender_name, oc_text(P_VPAR_PITCH + 3), age_name);
    }
    SetDlgItemTextW(dlg, 3712, text);
}

/* A button turned off, the default and the focus moving to New if it had
 * them (0x231042F0) */
static void button_off(HWND dlg, int id)
{
    HWND button = GetDlgItem(dlg, id);
    if (GetFocus() == button) {
        SendMessageW(dlg, DM_SETDEFID, 3705, 0);
        SendDlgItemMessageW(dlg, 3705, BM_SETSTYLE, BS_DEFPUSHBUTTON, TRUE);
        SetFocus(GetDlgItem(dlg, 3705));
    }
    EnableWindow(button, FALSE);
}

/* 0x231042F0: Delete only while the language has two voices or more, Edit
 * while it has one; and Delete off for an installed voice (voice_installed),
 * which the original does not do */
static void voice_buttons(HWND dlg)
{
    const LRESULT count = SendDlgItemMessageW(dlg, 3703, CB_GETCOUNT, 0, 0);
    if (count <= 1 || count == CB_ERR || !voice_deletable(dlg))
        button_off(dlg, 3707);
    else
        EnableWindow(GetDlgItem(dlg, 3707), TRUE);
    if (count <= 0 || count == CB_ERR)
        button_off(dlg, 3706);
    else
        EnableWindow(GetDlgItem(dlg, 3706), TRUE);
}

static INT_PTR CALLBACK edit_voice(HWND, UINT, WPARAM, LPARAM);

/* New (0x23103640): the chosen voice copied into a new entry of Edit
 * Voice's list, "Voice nnn", nnn its place; the page's list that list when
 * Edit Voice ends with OK. */
static void voice_new(HWND dlg)
{
    const int32_t place = language_place(g_oc.voices_language);
    const LRESULT v = voice_chosen(GetDlgItem(dlg, 3703));
    oo_voice_entry *entry;
    WCHAR name[11];

    if (place == -1 || v == -1) return;
    oo_voice_list_clear(&g_oc.edited);
    memcpy(g_oc.edited.folder, g_oc.working.folder, sizeof g_oc.edited.folder);
    oc_voices_copy(&g_oc.edited, &g_oc.working);
    g_oc.edited_voice = g_oc.edited.count;
    entry = (oo_voice_entry *)malloc(sizeof *entry);
    if (entry) oo_voice_entry_template(entry);
    wsprintfW(name, L"Voice %3.3d", g_oc.edited_voice % 1000);
    if (entry) {
        oo_voice_entry_copy(entry, &g_oc.working.entries[v], -1);
        lstrcpyW((LPWSTR)entry->voice_name, name);
        if (g_oc.data_lock) oo_plat_lock(g_oc.data_lock);
        oo_voice_list_append(&g_oc.edited, entry, 1);
        if (g_oc.data_lock) oo_plat_unlock(g_oc.data_lock);
    }
    if (DialogBoxParamW(g_oc.instance, MAKEINTRESOURCEW(3124), dlg, edit_voice, 0)) {
        oc_voices_copy(&g_oc.working, &g_oc.edited);
        voices_fill(dlg, 3703, &g_oc.working, g_oc.voices_language);
        voice_choose(dlg, g_oc.working.entries[g_oc.edited_voice].voice_name);
        voice_buttons(dlg);
    }
    /* the entry let go as the original lets it go (0x23108190): it has no
     * users, so its copies of the voice's header and language data stay */
    free(entry);
    oo_voice_list_clear(&g_oc.edited);
}

/* Edit (0x23103640): the chosen voice edited in Edit Voice's copy of the
 * list; the page's list that copy when Edit Voice ends with OK. */
static void voice_edit(HWND dlg)
{
    const int32_t place = language_place(g_oc.voices_language);
    const LRESULT v = voice_chosen(GetDlgItem(dlg, 3703));
    oo_voice_entry *e;

    if (place == -1 || v == -1) return;
    oo_voice_list_clear(&g_oc.edited);
    memcpy(g_oc.edited.folder, g_oc.working.folder, sizeof g_oc.edited.folder);
    oc_voices_copy(&g_oc.edited, &g_oc.working);
    g_oc.edited_voice = (int32_t)v;
    e = &g_oc.edited.entries[v];
    if (DialogBoxParamW(g_oc.instance, MAKEINTRESOURCEW(3124), dlg, edit_voice, 0)) {
        oo_voice_entry_copy(&g_oc.working.entries[g_oc.edited_voice], e, -1);
        voices_fill(dlg, 3703, &g_oc.working, g_oc.voices_language);
        voice_choose(dlg, e->voice_name);
        oc_voices_copy(&g_oc.working, &g_oc.edited);
        voices_fill(dlg, 3703, &g_oc.working, g_oc.voices_language);
        voice_choose(dlg, g_oc.working.entries[g_oc.edited_voice].voice_name);
    }
    oo_voice_list_clear(&g_oc.edited);
}

/* 0x23103640 */
INT_PTR CALLBACK oc_voices_page(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    /* the page itself named as its tab (OpenOrpheus's own): its template's caption is a placeholder, "z...", which
     * the original never replaces, so that a screen reader named its pages "zVoices" and the like */
    static const oc_text_map texts[8] = {{-1, P_VOICE_TITLE}, {3700, 80}, {3702, 81}, {3705, 82}, {3706, 83},
                                         {3707, 84},          {3711, 86}, {3709, 87}};
    LRESULT at, count;
    switch (msg) {
    case WM_HELP:
        oc_help(420);
        return TRUE;
    case WM_DESTROY:
        SetWindowLongPtrW(GetDlgItem(dlg, 3712), GWLP_WNDPROC, (LONG_PTR)g_details_box);
        return FALSE;
    case WM_NOTIFY:
        switch (((NMHDR *)lp)->code) {
        case PSN_HELP:
            oc_help(420);
            return FALSE;
        case PSN_RESET:
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return FALSE;
        case PSN_APPLY:
        case PSN_KILLACTIVE:
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return TRUE;
        }
        return FALSE;
    case WM_INITDIALOG:
        g_details_box = (WNDPROC)SetWindowLongPtrW(GetDlgItem(dlg, 3712), GWLP_WNDPROC, (LONG_PTR)details_box);
        oo_voice_list_clear(&g_oc.working);
        memcpy(g_oc.working.folder, g_oc.saved.folder, sizeof g_oc.working.folder);
        oc_voices_copy(&g_oc.working, &g_oc.saved);
        oc_set_texts(dlg, texts, 8);
        oc_languages_list(dlg, 3701, 0, TRUE);
        g_oc.voices_language = voices_language(dlg);
        voice_details(dlg);
        voice_buttons(dlg);
        oc_raise(dlg);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case 3701: /* the language, once its list has closed */
            if (HIWORD(wp) != CBN_CLOSEUP && HIWORD(wp) != CBN_SELENDOK) return FALSE;
            if (SendDlgItemMessageW(dlg, 3701, CB_GETDROPPEDSTATE, 0, 0)) return FALSE;
            g_oc.voices_language = voices_language(dlg);
            voice_details(dlg);
            voice_buttons(dlg);
            return FALSE;
        case 3703: /* the voice; and whether Delete may take it, which the original need not ask */
            if ((HIWORD(wp) == CBN_CLOSEUP || HIWORD(wp) == CBN_SELENDOK) &&
                !SendDlgItemMessageW(dlg, 3703, CB_GETDROPPEDSTATE, 0, 0)) {
                voice_details(dlg);
                voice_buttons(dlg);
            }
            return FALSE;
        case 3705:
            voice_new(dlg);
            voice_details(dlg);
            SetFocus(GetDlgItem(dlg, 3705));
            return TRUE;
        case 3706:
            voice_edit(dlg);
            voice_details(dlg);
            SetFocus(GetDlgItem(dlg, 3706));
            return TRUE;
        case 3707:
            at = SendDlgItemMessageW(dlg, 3703, CB_GETCURSEL, 0, 0);
            count = SendDlgItemMessageW(dlg, 3703, CB_GETCOUNT, 0, 0);
            if (count == CB_ERR) count = 0;
            voice_delete(dlg);
            g_oc.voices_language = voices_language(dlg);
            if (count > 0) --count; /* as if one went, whether it did or not */
            if (at >= count) at = count - 1;
            SendDlgItemMessageW(dlg, 3703, CB_SETCURSEL, (WPARAM)at, 0);
            voice_details(dlg);
            voice_buttons(dlg);
            return FALSE;
        }
        return FALSE;
    }
    return FALSE;
}

/* ---- Edit Voice ---- */

static WNDPROC g_value_list; /* the original's lpPrevWndFunc */

/* 0x231052B0: the value list's keys. Page Up goes ten values on and Page
 * Down ten back, Home to the last and End to the first (the list runs from
 * the least value up); the left and right arrows do nothing. */
static LRESULT CALLBACK value_list(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT count, at;
    if (msg != WM_KEYDOWN) return CallWindowProcW(g_value_list, w, msg, wp, lp);
    switch (wp) {
    case VK_PRIOR:
        count = SendMessageW(w, LB_GETCOUNT, 0, 0);
        at = SendMessageW(w, LB_GETCURSEL, 0, 0) + 10;
        if (at >= count) at = count - 1;
        SendMessageW(w, LB_SETCURSEL, (WPARAM)at, 0);
        return 0;
    case VK_NEXT:
        SendMessageW(w, LB_GETCOUNT, 0, 0);
        at = SendMessageW(w, LB_GETCURSEL, 0, 0);
        SendMessageW(w, LB_SETCURSEL, at < 10 ? 0 : (WPARAM)(at - 10), 0);
        return 0;
    case VK_END:
        SendMessageW(w, LB_SETCURSEL, 0, 0);
        return 0;
    case VK_HOME:
        SendMessageW(w, LB_SETCURSEL, (WPARAM)(SendMessageW(w, LB_GETCOUNT, 0, 0) - 1), 0);
        return 0;
    case VK_LEFT:
    case VK_RIGHT:
        return 0;
    default:
        return CallWindowProcW(g_value_list, w, WM_KEYDOWN, wp, lp);
    }
}

/* 0x23104F00: the attribute chosen */
static int attribute_chosen(HWND dlg)
{
    const LRESULT at = SendDlgItemMessageW(dlg, 3763, CB_GETCURSEL, 0, 0);
    return (short)SendDlgItemMessageW(dlg, 3763, CB_GETITEMDATA, (WPARAM)at, 0);
}

/* 0x23104B60: the attributes, the first four for a voice of speech units */
static BOOL attributes_fill(HWND box)
{
    const int n = get32(edited_entry(), E_METHOD) != 0 ? 7 : 4;
    int k;
    for (k = 0; k < n; ++k) {
        const LRESULT at = SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)oc_text(P_VPAR_PITCH + k));
        if (at == CB_ERR) return FALSE;
        SendMessageW(box, CB_SETITEMDATA, (WPARAM)at, k);
    }
    return TRUE;
}

/* 0x23104A80 */
static void attributes_show(HWND dlg)
{
    LRESULT count;
    SendDlgItemMessageW(dlg, 3763, CB_RESETCONTENT, 0, 0);
    attributes_fill(GetDlgItem(dlg, 3763));
    count = SendDlgItemMessageW(dlg, 3763, CB_GETCOUNT, 0, 0);
    if (count > 0 && count != CB_ERR) SendDlgItemMessageW(dlg, 3763, CB_SETCURSEL, 0, 0);
}

/* 0x23104C50: the chosen attribute's values, its own chosen (the list and
 * its up-down control, whose position is the value's place): numbers, or
 * the names of the genders and ages. The original reads the range of a
 * place out of the table when no attribute is chosen; here nothing is
 * shown then. */
static void values_show(HWND dlg)
{
    const int k = attribute_chosen(dlg);
    HWND list = GetDlgItem(dlg, 3766);
    int16_t min, max, value, v;
    int names;
    WCHAR number[32];
    if (k < 0 || k > 6) return;
    min = k_ranges[k].min;
    max = k_ranges[k].max;
    value = (int16_t)get32(edited_entry(), E_ATTRIBUTES + 4 * k);
    if (value < min) value = min;
    if (value > max) value = max;
    names = k == 2 ? P_VPAR_NEUTRAL : k == 3 ? P_VPAR_BABY : -1;
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (v = min; v <= max; ++v) {
        LRESULT at;
        if (names == -1) {
            wsprintfW(number, L"%d", v);
            at = SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)number);
        } else {
            at = SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)oc_text(names + v));
        }
        if (at != LB_ERR) SendMessageW(list, LB_SETITEMDATA, (WPARAM)at, v);
    }
    SendDlgItemMessageW(dlg, 3767, UDM_SETRANGE, 0, (LPARAM)(uint16_t)(max - min));
    SendDlgItemMessageW(dlg, 3767, UDM_SETPOS, 0, (LPARAM)(uint16_t)(value - min));
}

/* 0x23104E60: the value chosen, from the up-down control's position */
static void value_take(HWND dlg)
{
    const int k = attribute_chosen(dlg);
    int value;
    if (k < 0 || k > 6) return;
    value = k_ranges[k].min + (uint16_t)SendDlgItemMessageW(dlg, 3767, UDM_GETPOS, 0, 0);
    if (value < k_ranges[k].min) value = k_ranges[k].min;
    if (value > k_ranges[k].max) value = k_ranges[k].max;
    put32(edited_entry(), E_ATTRIBUTES + 4 * k, (int16_t)value);
}

/* 0x23104990: the methods the voice allows on, the others off and
 * unchecked */
static void methods_allowed(HWND dlg, uint32_t flags)
{
    const BOOL units = (flags >> 4) & 1, analysis = (flags >> 5) & 1, rule = (flags >> 6) & 1;
    if (!units) CheckDlgButton(dlg, 3757, BST_UNCHECKED);
    if (!analysis) CheckDlgButton(dlg, 3758, BST_UNCHECKED);
    if (!rule) CheckDlgButton(dlg, 3759, BST_UNCHECKED);
    EnableWindow(GetDlgItem(dlg, 3757), units);
    EnableWindow(GetDlgItem(dlg, 3758), analysis);
    EnableWindow(GetDlgItem(dlg, 3759), rule);
}

/* 0x23104A20: the method from its buttons */
static void method_take(HWND dlg)
{
    oo_voice_entry *const e = edited_entry();
    if (IsDlgButtonChecked(dlg, 3757) == BST_CHECKED)
        put32(e, E_METHOD, 0);
    else
        put32(e, E_METHOD, (IsDlgButtonChecked(dlg, 3758) != BST_CHECKED) + 1);
}

/* 0x23104880: the voice's method, the methods it allows, its attributes
 * and the chosen one's values */
static void voice_show(HWND dlg)
{
    oo_voice_entry *const e = edited_entry();
    const BOOL compact = compact_voice(e);
    int32_t method;
    int button;
    LONG focus;
    if (compact && get32(e, E_METHOD) != 0) put32(e, E_METHOD, 0);
    method = get32(e, E_METHOD);
    button = method == 0 ? 3757 : method == 1 ? 3758 : 3759;
    CheckRadioButton(dlg, 3757, 3759, button);
    focus = GetWindowLongW(GetFocus(), GWL_ID);
    if ((focus == 3758 || focus == 3759) && button == 3757) SetFocus(GetDlgItem(dlg, 3757));
    if ((focus == 3757 || focus == 3759) && button == 3758) SetFocus(GetDlgItem(dlg, 3758));
    if ((focus == 3757 || focus == 3758) && button == 3759) SetFocus(GetDlgItem(dlg, 3759));
    methods_allowed(dlg, (uint32_t)get32(e, E_FLAGS) & (compact ? ~0x60u : ~0u));
    SendDlgItemMessageW(dlg, 3767, UDM_SETBASE, 10, 0);
    attributes_show(dlg);
    values_show(dlg);
}

/* 0x23104770: the voice's name, the installed voices of its language, the
 * one it is based on chosen. An installed voice keeps its name and what it
 * is based on (the user's choice; the original lets both change): its name
 * is read only and Based On off, so that it stays installed and Delete
 * cannot take it (voice_installed). Its attributes and method may change. */
static void edit_init(HWND dlg)
{
    oo_voice_entry *const e = edited_entry();
    LRESULT at;
    SetDlgItemTextW(dlg, 3751, (LPCWSTR)e->voice_name);
    voices_fill(dlg, 3754, &g_oc.installed, g_oc.voices_language);
    at = SendDlgItemMessageW(dlg, 3754, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)(e->voice_name + 32));
    SendDlgItemMessageW(dlg, 3754, CB_SETCURSEL, (WPARAM)at, 0);
    if (voice_installed(e)) {
        SendDlgItemMessageW(dlg, 3751, EM_SETREADONLY, TRUE, 0);
        EnableWindow(GetDlgItem(dlg, 3754), FALSE);
    }
    voice_show(dlg);
}

/* Based On changed (0x23104490): the installed voice copied into the
 * voice, which keeps its name and takes the installed voice's as the one
 * it is based on */
static void based_on(HWND dlg)
{
    oo_voice_entry *const e = edited_entry();
    const LRESULT v = voice_chosen(GetDlgItem(dlg, 3754));
    uint16_t name[32];
    int32_t key;
    if (v < 0 || v >= g_oc.installed.count) return;
    memcpy(name, e->voice_name, sizeof name);
    /* its own number, not the installed voice's */
    key = (int32_t)oo_voice_entry_key(e);
    oo_voice_entry_copy(e, &g_oc.installed.entries[v], key);
    lstrcpyW((LPWSTR)(e->voice_name + 32), (LPCWSTR)g_oc.installed.entries[v].voice_name);
    lstrcpyW((LPWSTR)e->voice_name, (LPCWSTR)name);
    voice_show(dlg);
}

/* 0x23105160: the test's channel closed, and the saved list back in the
 * settings folder */
void oc_test_end(void)
{
    if (g_oc.channel != (DWORD)-1) {
        g_oc.close(g_oc.channel);
        g_oc.channel = (DWORD)-1;
    }
    oo_voice_list_write(0, &g_oc.saved);
}

/* 0x23104FA0: the test text in the voice as edited: Edit Voice's list
 * written as the users' voices, the engine started again on it, and the
 * text spoken on the internal audio device in the voice's language and
 * voice (parameters 12 and 7). The saved list is written back when Edit
 * Voice ends (oc_test_end). */
static void voice_test(HWND dlg)
{
    static WCHAR text[1024]; /* 0x23129430, which the details share */
    oo_voice_entry *const e = edited_entry();
    oc_param params[2] = {{0, 0, 12, 0}, {0, 0, 7, 0}};
    LONG languages = 0, voices = 0, place = -1, voice = -1;
    const oo_language_rec *langs = NULL;
    const BYTE *infos = NULL;
    uint32_t key;

    if (g_oc.channel != (DWORD)-1) {
        g_oc.close(g_oc.channel);
        g_oc.channel = (DWORD)-1;
    }
    oo_voice_list_write(0, &g_oc.saved);
    g_oc.closedown();
    oo_voice_list_write(0, &g_oc.edited);
    if (g_oc.startup() || g_oc.open(&g_oc.channel, 0, NULL)) {
        g_oc.channel = (DWORD)-1;
        oo_voice_list_write(0, &g_oc.saved);
        return;
    }
    if (!g_oc.get_langs(&languages, &langs)) {
        for (place = 0; place < languages && langs[place].id != e->lang; ++place) {
        }
        if (!g_oc.get_voices(g_oc.channel, e->lang, &voices, &infos)) {
            key = oo_voice_entry_key(e);
            for (voice = 0; voice < voices; ++voice) {
                uint32_t uid;
                memcpy(&uid, infos + 148 * voice + 144, 4);
                if (uid == key) break;
            }
        }
    }
    GetDlgItemTextW(dlg, 3770, text, 1024);
    params[0].value = place;
    params[1].value = voice;
    g_oc.mute(g_oc.channel);
    g_oc.speak(g_oc.channel, 2, params, (DWORD)wcslen(text), text);
}

/* 0x23106560: a control's help, from the help file orpNNNNN.hlp in the
 * product's folder, beside the control. WinHelp's files are no longer read
 * by Windows; none comes with OpenOrpheus, and without one this does
 * nothing (the original asks WinHelp anyway). */
static void context_help(const HELPINFO *h)
{
    static const int k_controls[35] = {3201, 3252, 3254, 3255, 3257, 3258, 3261, 3302, 3303, 3304, 3305, 3307,
                                       3311, 3312, 3352, 3355, 3701, 3703, 3705, 3706, 3707, 3709, 3712, 3751,
                                       3754, 3757, 3758, 3759, 3763, 3766, 3769, 3770, 1,    2,    9};
    WCHAR file[MAX_PATH], name[16];
    RECT r;
    DWORD_PTR topic = h->dwContextId;
    int k;
    if (!g_oc.desc) return;
    lstrcpynW(file, (LPCWSTR)g_oc.desc->product.location, MAX_PATH);
    wsprintfW(name, L"orp%05d.hlp", g_oc.desc->product.language);
    lstrcatW(file, name);
    if (GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES) return;
    GetWindowRect((HWND)h->hItemHandle, &r);
    if (r.left < 5) r.left = 5;
    if (r.top < 5) r.top = 5;
    for (k = 0; k < 35; ++k)
        if (k_controls[k] == h->iCtrlId) {
            topic = 0xFFFF0000u | (DWORD)k_controls[k];
            break;
        }
    WinHelpW((HWND)h->hItemHandle, file, HELP_SETPOPUP_POS, (ULONG_PTR)MAKELONG(r.left, r.top));
    WinHelpW((HWND)h->hItemHandle, file, HELP_CONTEXTPOPUP, topic);
}

/* 0x23104490 */
static INT_PTR CALLBACK edit_voice(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    static const oc_text_map texts[14] = {{-1, 90},   {3750, 91},  {3753, 92},  {3756, 93}, {3757, 94},
                                          {3758, 95}, {3759, 96},  {3761, 97},  {3762, 98}, {3765, 99},
                                          {3770, 100}, {3769, 101}, {1, P_OK},   {2, 1}};
    const WORD id = LOWORD(wp), code = HIWORD(wp);
    switch (msg) {
    case WM_INITDIALOG:
        g_value_list = (WNDPROC)SetWindowLongPtrW(GetDlgItem(dlg, 3766), GWLP_WNDPROC, (LONG_PTR)value_list);
        oc_set_texts(dlg, texts, 14);
        edit_init(dlg);
        return TRUE;
    case WM_DESTROY:
        SetWindowLongPtrW(GetDlgItem(dlg, 3766), GWLP_WNDPROC, (LONG_PTR)g_value_list);
        return FALSE;
    case WM_HELP:
        context_help((const HELPINFO *)lp);
        return TRUE;
    case WM_COMMAND:
        if (id >= 3757 && id <= 3759) { /* the method */
            method_take(dlg);
            attributes_show(dlg);
            values_show(dlg);
            return FALSE;
        }
        switch (id) {
        case IDOK:
            oc_test_end();
            GetDlgItemTextW(dlg, 3751, (LPWSTR)edited_entry()->voice_name, 32);
            method_take(dlg);
            EndDialog(dlg, 1);
            return TRUE;
        case IDCANCEL:
            oc_test_end();
            EndDialog(dlg, 0);
            return FALSE;
        case 3754: /* based on, once its list has closed */
            if ((code == CBN_CLOSEUP || code == CBN_SELENDOK) && !SendDlgItemMessageW(dlg, 3754, CB_GETDROPPEDSTATE, 0, 0))
                based_on(dlg);
            return FALSE;
        case 3763: /* the attribute */
            if ((code == CBN_CLOSEUP || code == CBN_SELENDOK) && !SendDlgItemMessageW(dlg, 3763, CB_GETDROPPEDSTATE, 0, 0))
                values_show(dlg);
            return FALSE;
        case 3766: /* the value */
            value_take(dlg);
            return FALSE;
        case 3769: /* Test */
            voice_test(dlg);
            return FALSE;
        }
        return FALSE;
    }
    return FALSE;
}
