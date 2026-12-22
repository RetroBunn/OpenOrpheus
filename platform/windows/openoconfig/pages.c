/* OpenOConfig.exe's pages (openoconfig.h): About, Audio, Languages and
 * Advanced, from Oconfig.exe 3.06; every function gives the original's
 * address. Each page's texts come from the prompts (oc_set_texts), and
 * leaving a page (PSN_KILLACTIVE) takes its controls into the settings,
 * which OK saves. */
#include "openoconfig.h"

#include <commctrl.h>
#include <prsht.h>
#include <string.h>

#include "engine/openorpheus.h"

/* ---- About ---- */

static WNDPROC g_about_edit; /* 0x23125BD0 */

/* 0x231024D0: the text box takes the arrow keys and keeps its selection */
static LRESULT CALLBACK about_edit(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_GETDLGCODE) return DLGC_WANTARROWS | DLGC_HASSETSEL;
    return CallWindowProcW(g_about_edit, w, msg, wp, lp);
}

/* What the About page says. The original's: "Orpheus TTS", "Version:" and
 * the installer's version, a beta's number or an empty line, "Build
 * Number:" and the build, "Registered to:" with the installer's user and
 * company, three empty lines, then "Copyright", Meridian One's years and
 * name, "All Rights Reserved". OpenOrpheus's keeps the layout with its own
 * details: its name, version and build, and what it is, with no
 * registration, serial or copyright lines. */
static const WCHAR k_about_name[] = L"OpenOrpheus\r\n";
static const WCHAR k_about_what[] = L"OpenOrpheus reimplements Orpheus TTS 3.06.\r\n"
                                    L"It is not affiliated with Meridian One or Dolphin.\r\n";

/* 0x23101E60 */
INT_PTR CALLBACK oc_about_page(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    /* the page itself named as its tab (OpenOrpheus's own): its template's caption is a placeholder, "z...", which
     * the original never replaces, so that a screen reader named its pages "zAudio" and the like */
    static const oc_text_map texts[2] = {{-1, P_ABOUT_TITLE}, {1, P_OK}};
    WCHAR version[64], build[64], text[512];
    (void)wp;
    switch (msg) {
    case WM_HELP:
        oc_help(411);
        return TRUE;
    case WM_DESTROY:
        SetWindowLongPtrW(GetDlgItem(dlg, 3201), GWLP_WNDPROC, (LONG_PTR)g_about_edit);
        return FALSE;
    case WM_NOTIFY:
        switch (((NMHDR *)lp)->code) {
        case PSN_HELP:
            oc_help(411);
            return FALSE;
        case PSN_RESET:
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return FALSE;
        case PSN_KILLACTIVE:
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return TRUE;
        }
        return FALSE;
    case WM_INITDIALOG:
        g_about_edit = (WNDPROC)SetWindowLongPtrW(GetDlgItem(dlg, 3201), GWLP_WNDPROC, (LONG_PTR)about_edit);
        oc_set_texts(dlg, texts, 2);
        wsprintfW(version, L"%s %s\r\n", oc_text(P_ABOUT_VERSION), (LPCWSTR)oo_openorpheus_version);
        wsprintfW(build, L"%s %5d\r\n", oc_text(P_ABOUT_BUILD), OO_OPENORPHEUS_BUILD);
        /* the original's layout: name, version, beta, build, registration, copyright */
        wsprintfW(text, L"\r\n%s%s%s%s\r\n%s\r\n\r\n\r\n%s", k_about_name, version, L"\r\n", build, k_about_what, L"");
        SetDlgItemTextW(dlg, 3201, text);
        oc_raise(dlg);
        return TRUE;
    }
    return FALSE;
}

/* ---- Audio ---- */

/* The Audio page is OpenOrpheus's own (pages.rc), the user's choice. Its one
 * output method is WASAPI (platform/windows/audio.c), so it lists none: the
 * original listed Wave Out and, when its driver worked, DirectSound, each
 * with its muting types ("Fast Mute" and "Close On Mute", "Fast Mute" and
 * "Zero Mute"), which WASAPI's stream, that only ever stops, has no use for;
 * they keep the values they had. The page holds the device, kept as Wave
 * Out's ("Output Type" 0, "Wave Out Dev Name"), which the engine plays on,
 * and the sample rate, which the original had on its Advanced page as four
 * buttons, with OpenOrpheus's own 44100 Hz after them (the user's choice; the
 * default stays 22050 Hz, and where the synthesis is to be the original's the
 * engine plays 44100 as 22050). */
enum { RATES = 5 };
static const int k_rates[RATES] = {8000, 11025, 16000, 22050, 44100};
static const WCHAR *const k_rate_names[RATES] = {L"8000 Hz", L"11025 Hz", L"16000 Hz", L"22050 Hz", L"44100 Hz"};

static HWND g_device_box; /* 0x231558E0 */
static WCHAR g_device[256]; /* 0x231552C8 */

/* 0x23106990: the device box filled with the output devices (the default
 * first), the record's device chosen (its output type's: DirectSound's from
 * a record of the original's), else the default, and what it plays noted */
static void devices_fill(HWND box)
{
    oo_settings *const s = &g_oc.settings;
    const oo_device_list *const list = &g_oc.wave;
    const uint16_t *const wanted = s->output == 1 ? s->ds_device : s->wave_device;
    int k, chosen = 0;
    SendMessageW(box, CB_RESETCONTENT, 0, 0);
    for (k = 0; k < list->count; ++k) {
        SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)list->names[k]);
        if (!wcscmp((const WCHAR *)list->names[k], (const WCHAR *)wanted)) chosen = k;
    }
    SendMessageW(box, CB_SETCURSEL, (WPARAM)chosen, 0);
    g_oc.plays_8000 = (BYTE)(list->caps[chosen] & 1);
    g_oc.plays_16000 = (BYTE)((list->caps[chosen] & 2) != 0);
}

/* The device box's device */
static void device_take(void)
{
    LRESULT at = SendMessageW(g_device_box, CB_GETCURSEL, 0, 0);
    g_device[0] = 0;
    if (at != CB_ERR) SendMessageW(g_device_box, CB_GETLBTEXT, (WPARAM)at, (LPARAM)g_device);
}

/* The rate box with the record's rate chosen, 22050 Hz for any other, as the
 * original's buttons did */
static void rates_fill(HWND box)
{
    int k, chosen = 3;
    SendMessageW(box, CB_RESETCONTENT, 0, 0);
    for (k = 0; k < RATES; ++k) {
        SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)k_rate_names[k]);
        if (g_oc.settings.rate == k_rates[k]) chosen = k;
    }
    SendMessageW(box, CB_SETCURSEL, (WPARAM)chosen, 0);
}

/* What the page shows, from the settings: again each time it is shown, since
 * the Advanced page's Restore Settings may have changed them */
static void audio_show(HWND dlg)
{
    devices_fill(g_device_box);
    rates_fill(GetDlgItem(dlg, 3263));
}

/* 0x23102CB0, made OpenOrpheus's own */
INT_PTR CALLBACK oc_audio_page(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    /* the page itself named as its tab (OpenOrpheus's own): its template's caption is a placeholder, "z...", which
     * the original never replaces, so that a screen reader named its pages "zAudio" and the like */
    static const oc_text_map texts[3] = {{-1, P_AUDIO_TITLE}, {3260, 29}, {3262, 8}};
    oo_settings *const s = &g_oc.settings;
    LRESULT rate;
    (void)wp;
    switch (msg) {
    case WM_NOTIFY:
        switch (((NMHDR *)lp)->code) {
        case PSN_HELP:
            oc_help(412);
            return FALSE;
        case PSN_RESET:
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return FALSE;
        case PSN_APPLY:
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return TRUE;
        case PSN_SETACTIVE:
            audio_show(dlg);
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return TRUE;
        case PSN_KILLACTIVE:
            device_take();
            s->output = 0;
            lstrcpyW((LPWSTR)s->wave_device, g_device[0] ? g_device : (LPCWSTR)g_oc.wave.names[0]);
            rate = SendDlgItemMessageW(dlg, 3263, CB_GETCURSEL, 0, 0);
            if (rate >= 0 && rate < RATES) s->rate = k_rates[rate];
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return TRUE;
        }
        return FALSE;
    case WM_HELP:
        oc_help(412);
        return TRUE;
    case WM_INITDIALOG:
        oc_set_texts(dlg, texts, 3);
        g_device_box = GetDlgItem(dlg, 3261);
        audio_show(dlg);
        oc_raise(dlg);
        return TRUE;
    }
    return FALSE;
}

/* ---- Languages ---- */

/* 0x23101D80: the messages for a list box, or for a combo box */
typedef struct list_messages {
    UINT reset, add, set_data, get_data, count, set_selection;
} list_messages;

static const list_messages k_list_box = {LB_RESETCONTENT, LB_ADDSTRING, LB_SETITEMDATA,
                                         LB_GETITEMDATA,  LB_GETCOUNT,  LB_SETCURSEL};
static const list_messages k_combo_box = {CB_RESETCONTENT, CB_ADDSTRING, CB_SETITEMDATA,
                                          CB_GETITEMDATA,  CB_GETCOUNT,  CB_SETCURSEL};

/* 0x231034D0: each installed language as its name (the prompts' [language]
 * section; "Unknown" when it has none), its version and its number, at a
 * list box's tab stops or spaced in a combo box; its number kept with it */
static BOOL languages_fill(HWND list, BOOL combo)
{
    const list_messages *const m = combo ? &k_combo_box : &k_list_box;
    WCHAR key[10], line[260];
    int32_t k;
    for (k = 0; k < g_oc.language_list.count; ++k) {
        const oo_language_rec *const l = &g_oc.language_list.recs[k];
        LRESULT at;
        wsprintfW(key, L"L%05d", l->id);
        GetPrivateProfileStringW(L"language", key, oc_text(P_LANG_UNKNOWN), line, 70, g_oc.prompts_file);
        /* the words at +0x86 and +0x88 of the language's record, as the original reads them */
        wsprintfW(line + lstrlenW(line), combo ? L"    %s %d.%02d    %05d" : L"\t%s %d.%02d\t%05d",
                  oc_text(P_LANG_VERSION), (int)(uint16_t)l->version[1], (int)(uint16_t)l->f88, l->id);
        at = SendMessageW(list, m->add, 0, (LPARAM)line);
        if (at == LB_ERR) return FALSE;
        SendMessageW(list, m->set_data, (WPARAM)at, l->id);
    }
    return TRUE;
}

/* 0x231033E0: the languages listed, and the engine's language chosen: a
 * channel opened on the internal audio device, the parameter 12 of
 * `channel` read (the language's place among those installed) */
LRESULT oc_languages_list(HWND dlg, int control, DWORD channel, BOOL combo)
{
    const list_messages *const m = combo ? &k_combo_box : &k_list_box;
    LONG params[20];
    LRESULT count, k, chosen = 0;
    SendDlgItemMessageW(dlg, control, m->reset, 0, 0);
    languages_fill(GetDlgItem(dlg, control), combo);
    count = SendDlgItemMessageW(dlg, control, m->count, 0, 0);
    if (count <= 0 || count == LB_ERR) return count;
    if (!g_oc.open(&g_oc.channel, 0, NULL)) {
        LONG id;
        memset(params, 0, sizeof params);
        g_oc.get_params(channel, params);
        id = params[12] >= 0 && params[12] < g_oc.language_list.count ? g_oc.language_list.recs[params[12]].id : 0;
        for (k = 0; k < count; ++k)
            if (SendDlgItemMessageW(dlg, control, m->get_data, (WPARAM)k, 0) == id) chosen = k;
        g_oc.close(g_oc.channel);
        SendDlgItemMessageW(dlg, control, m->set_selection, (WPARAM)chosen, 0);
    }
    return count;
}

/* 0x231030E0: the languages, and the exceptions editor (OpenOExn.dll, the
 * port of OrpExn.dll) for the one chosen */
INT_PTR CALLBACK oc_languages_page(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    /* the page itself named as its tab (OpenOrpheus's own): its template's caption is a placeholder, "z...", which
     * the original never replaces, so that a screen reader named its pages "zAudio" and the like */
    static const oc_text_map texts[3] = {{-1, P_LANGS_TITLE}, {3351, 41}, {3355, 42}};
    INT tabs[3] = {95, 120, 150};
    LRESULT count, language;
    HWND sheet;
    switch (msg) {
    case WM_NOTIFY:
        switch (((NMHDR *)lp)->code) {
        case PSN_HELP:
            oc_help(413);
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
    case WM_HELP:
        oc_help(413);
        return TRUE;
    case WM_INITDIALOG:
        oc_set_texts(dlg, texts, 3);
        SendDlgItemMessageW(dlg, 3352, LB_SETTABSTOPS, 2, (LPARAM)tabs);
        count = oc_languages_list(dlg, 3352, 0, FALSE);
        EnableWindow(GetDlgItem(dlg, 3355), count > 0); /* 0x23103600 */
        oc_raise(dlg);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) != 3355) return FALSE;
        if (g_oc.in_exceptions) return TRUE;
        language = SendDlgItemMessageW(dlg, 3352, LB_GETCURSEL, 0, 0);
        language = SendDlgItemMessageW(dlg, 3352, LB_GETITEMDATA, (WPARAM)language, 0);
        if (language == LB_ERR) return TRUE;
        if (!oc_exn_load()) {
            MessageBoxW(dlg, oc_text(P_ERR_LEXICON), oc_text(P_ERR_TITLE), 0x10030);
            return TRUE;
        }
        oc_exn_edit(dlg, g_oc.desc->product.language, (int)language);
        sheet = FindWindowW(NULL, oc_text(P_CONFIG_TITLE));
        if (sheet) SetForegroundWindow(sheet);
        return TRUE;
    }
    return FALSE;
}

/* ---- Advanced ---- */

/* OpenOrpheus's own (pages.rc): the speech options. The original had the
 * sample rate here too (now on the Audio page) and a synthesis threshold's
 * slider (3309) it never showed nor set. */

/* 0x23102C70, without the rate */
static void advanced_show(HWND dlg)
{
    CheckDlgButton(dlg, 3311, g_oc.settings.speech_on == 1);
    SendDlgItemMessageW(dlg, 3307, TBM_SETPOS, TRUE, g_oc.settings.sfx_volume);
}

/* 0x23102900, made OpenOrpheus's own */
INT_PTR CALLBACK oc_advanced_page(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    /* the page itself named as its tab (OpenOrpheus's own): its template's caption is a placeholder, "z...", which
     * the original never replaces, so that a screen reader named its pages "zAudio" and the like */
    static const oc_text_map texts[4] = {{-1, P_ADVNC_TITLE}, {3306, 13}, {3311, 14}, {3312, 15}};
    oo_settings *const s = &g_oc.settings;
    switch (msg) {
    case WM_NOTIFY:
        switch (((NMHDR *)lp)->code) {
        case PSN_HELP:
            oc_help(417);
            return FALSE;
        case PSN_RESET:
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return FALSE;
        case PSN_APPLY:
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return TRUE;
        case PSN_SETACTIVE:
            advanced_show(dlg);
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return TRUE;
        case PSN_KILLACTIVE:
            s->speech_on = IsDlgButtonChecked(dlg, 3311) != 0;
            s->sfx_volume = (short)SendDlgItemMessageW(dlg, 3307, TBM_GETPOS, 0, 0);
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
            return TRUE;
        }
        return FALSE;
    case WM_HELP:
        oc_help(417);
        return TRUE;
    case WM_INITDIALOG:
        oc_set_texts(dlg, texts, 4);
        SendDlgItemMessageW(dlg, 3307, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
        SendDlgItemMessageW(dlg, 3307, TBM_SETPAGESIZE, 0, 10);
        SendDlgItemMessageW(dlg, 3307, TBM_SETTICFREQ, 10, 0);
        advanced_show(dlg);
        oc_raise(dlg);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) != 3312 ||
            MessageBoxW(dlg, oc_text(P_CONFIRM_RESTORE), oc_text(P_CONFIRM_TITLE), 0x10034) != IDYES)
            return FALSE;
        oc_settings_defaults(s);
        advanced_show(dlg);
        return FALSE;
    }
    return FALSE;
}
