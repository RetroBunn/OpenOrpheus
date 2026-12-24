/*
 * sapi_test.cpp - OpenOrpheusSAPI5.dll tested without installing it.
 *
 *   sapi_test <folder with OpenOrpheusSAPI5.dll and OpenOrpheus.dll> <scratch folder>
 *
 * Built at both widths. The engine the server loads is kept from the user's
 * own settings: in this process its import of SHGetFolderPathW gives the
 * scratch folder for %APPDATA%, and its settings key reads as missing, as the
 * harness does. Tokens and registrations go below HKEY_CURRENT_USER\Software\
 * OpenOrpheusSapiTest, which SAPI never lists, and are taken out at the end.
 *
 * 1. The server's objects straight from its DllGetClassObject: the voices, the
 *    output format, the audio (the same samples as the engine's own for the
 *    same text and parameters), bookmarks (JAWS's pattern, marks alone),
 *    words and sentences, silences, spelling, rate, pitch and volume, abort
 *    and skip.
 * 2. DllRegisterServer and DllUnregisterServer below the test key: a token
 *    for every voice, Meridian One's tokens left alone.
 * 3. Windows' own SAPI runtime speaking through it (SpVoice), its class
 *    registered in this process only (CoRegisterClassObject).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <sapi.h>
#include <sapiddk.h>
#include <shlobj.h>

#include <cstdio>
#include <cmath>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "../oosapi.h"

static int g_fails;
static bool g_quiet;
static void check(const char *what, bool ok, const std::string &detail = "")
{
    if (g_quiet) {
        if (!ok) ++g_fails;
        return;
    }
    printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", what, detail.empty() ? "" : ": ", detail.c_str());
    if (!ok) ++g_fails;
}
static std::string str(long long v) { return std::to_string(v); }
static std::string narrow(const std::wstring &w)
{
    std::string out;
    for (wchar_t c : w) out += c < 0x80 ? (char)c : '?';
    return out;
}

/* ---- the engine kept from the user's settings ---- */

static std::wstring g_appdata;
static HRESULT(WINAPI *g_real_shgfp)(HWND, int, HANDLE, DWORD, LPWSTR);
static LSTATUS(WINAPI *g_real_open)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY);

static HRESULT WINAPI fake_shgfp(HWND h, int csidl, HANDLE t, DWORD f, LPWSTR path)
{
    if ((csidl & 0xFF) == CSIDL_APPDATA) {
        wcscpy_s(path, MAX_PATH, g_appdata.c_str());
        return S_OK;
    }
    return g_real_shgfp(h, csidl, t, f, path);
}
/* the engine's clock, which seeds its noise as a channel opens: fixed, as the harness fixes it */
static void WINAPI fake_time(LPFILETIME t)
{
    ULARGE_INTEGER v;
    v.QuadPart = 134117856000000000ull; /* 2026-01-01 */
    t->dwLowDateTime = v.LowPart;
    t->dwHighDateTime = v.HighPart;
}
static void *g_real_time;
static LSTATUS WINAPI fake_open(HKEY k, LPCWSTR sub, DWORD o, REGSAM s, PHKEY out)
{
    if (k == HKEY_CURRENT_USER && sub && !_wcsicmp(sub, L"Software\\OpenOrpheus")) return ERROR_FILE_NOT_FOUND;
    return g_real_open(k, sub, o, s, out);
}

static bool patch(HMODULE m, const char *dll, const char *fn, void *repl, void **orig)
{
    auto base = (BYTE *)m;
    auto dos = (IMAGE_DOS_HEADER *)base;
    auto nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    auto &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); d->Name; ++d) {
        if (_stricmp((const char *)(base + d->Name), dll)) continue;
        auto names = (IMAGE_THUNK_DATA *)(base + d->OriginalFirstThunk);
        auto iat = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto byName = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (strcmp((const char *)byName->Name, fn)) continue;
            DWORD old;
            VirtualProtect(&iat->u1.Function, sizeof(void *), PAGE_READWRITE, &old);
            *orig = (void *)iat->u1.Function;
            iat->u1.Function = (ULONG_PTR)repl;
            VirtualProtect(&iat->u1.Function, sizeof(void *), old, &old);
            return true;
        }
    }
    return false;
}

/* ---- a site of our own: SAPI's side of a Speak ---- */

struct Event {
    SPEVENTENUM id;
    ULONGLONG at;
    WPARAM w;
    LPARAM l;
    std::wstring name;
};

class Site : public ISpTTSEngineSite {
public:
    std::vector<BYTE> audio;
    std::vector<Event> events;
    ULONGLONG interest = SPFEI(SPEI_TTS_BOOKMARK);
    long rate = 0;
    USHORT volume = 100;
    size_t abortAt = 0;      /* abort once this many bytes were written; 0 never */
    size_t skipAt = 0;       /* ask for a skip of skipBy sentences at this many bytes */
    long skipBy = 0, skipped = 0;
    bool skipAsked = false, skipDone = false;
    ULONG writeChunk = 0;    /* take at most this much a Write, as a busy device does */

    STDMETHODIMP QueryInterface(REFIID i, void **p) override
    {
        if (i == IID_IUnknown || i == __uuidof(ISpTTSEngineSite) || i == __uuidof(ISpEventSink)) {
            *p = this;
            return S_OK;
        }
        *p = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP AddEvents(const SPEVENT *e, ULONG n) override
    {
        for (ULONG k = 0; k < n; ++k) {
            Event x{(SPEVENTENUM)e[k].eEventId, e[k].ullAudioStreamOffset, e[k].wParam, e[k].lParam, L""};
            if (e[k].elParamType == SPET_LPARAM_IS_STRING && e[k].lParam) x.name = (const wchar_t *)e[k].lParam;
            events.push_back(x);
        }
        return S_OK;
    }
    STDMETHODIMP GetEventInterest(ULONGLONG *p) override
    {
        *p = interest;
        return S_OK;
    }
    STDMETHODIMP_(DWORD) GetActions() override
    {
        DWORD a = 0;
        if (abortAt && audio.size() >= abortAt) a |= SPVES_ABORT;
        if (skipAt && !skipDone && audio.size() >= skipAt) a |= SPVES_SKIP;
        return a;
    }
    STDMETHODIMP Write(const void *p, ULONG n, ULONG *took) override
    {
        if (writeChunk && n > writeChunk) n = writeChunk;
        audio.insert(audio.end(), (const BYTE *)p, (const BYTE *)p + n);
        if (took) *took = n;
        return S_OK;
    }
    STDMETHODIMP GetRate(long *p) override
    {
        *p = rate;
        return S_OK;
    }
    STDMETHODIMP GetVolume(USHORT *p) override
    {
        *p = volume;
        return S_OK;
    }
    STDMETHODIMP GetSkipInfo(SPVSKIPTYPE *t, long *n) override
    {
        skipAsked = true;
        *t = SPVST_SENTENCE;
        *n = skipBy;
        return S_OK;
    }
    STDMETHODIMP CompleteSkip(long n) override
    {
        skipped = n;
        skipDone = true;
        return S_OK;
    }
    void reset()
    {
        audio.clear();
        events.clear();
        abortAt = skipAt = 0;
        skipAsked = skipDone = false;
        writeChunk = 0;
        rate = 0;
        volume = 100;
    }
    size_t count(SPEVENTENUM id) const
    {
        size_t n = 0;
        for (auto &e : events) n += e.id == id;
        return n;
    }
};

/* Fragments built in order: text, bookmarks, silences. */
struct Frags {
    std::vector<SPVTEXTFRAG> list;
    std::vector<std::wstring> keep;
    std::wstring all; /* the application's whole text, for offsets */
    SPVSTATE state = {};
    Frags()
    {
        state.eAction = SPVA_Speak;
        state.Volume = 100;
        list.reserve(64);
        keep.reserve(64);
    }
    Frags &add(SPVACTIONS a, const std::wstring &t, ULONG silence = 0)
    {
        keep.push_back(t);
        SPVTEXTFRAG f = {};
        f.State = state;
        f.State.eAction = a;
        f.State.SilenceMSecs = silence;
        f.pTextStart = keep.back().c_str();
        f.ulTextLen = (ULONG)t.size();
        f.ulTextSrcOffset = (ULONG)all.size();
        all += t;
        list.push_back(f);
        return *this;
    }
    Frags &text(const std::wstring &t) { return add(SPVA_Speak, t); }
    Frags &mark(const std::wstring &name) { return add(SPVA_Bookmark, name); }
    Frags &silence(ULONG ms) { return add(SPVA_Silence, L"", ms); }
    Frags &spell(const std::wstring &t) { return add(SPVA_SpellOut, t); }
    const SPVTEXTFRAG *head()
    {
        for (size_t k = 0; k + 1 < list.size(); ++k) list[k].pNext = &list[k + 1];
        if (!list.empty()) list.back().pNext = nullptr;
        return list.empty() ? nullptr : &list[0];
    }
};

/* ---- the engine on its own, for the samples it makes ---- */

typedef DWORD(WINAPI *AudioFn)(DWORD, short *, DWORD, void *, DWORD);
static std::vector<short> g_direct;
static DWORD WINAPI direct_audio(DWORD, short *pcm, DWORD n, void *, DWORD)
{
    if (pcm && n) g_direct.insert(g_direct.end(), pcm, pcm + n);
    return 0;
}
struct Param16 {
    UINT32 text, phon, param;
    INT32 value;
};

static std::vector<short> engine_says(HMODULE e, const std::wstring &text, std::vector<Param16> params)
{
    auto open = (INT32(WINAPI *)(UINT32 *, INT32, AudioFn))GetProcAddress(e, "TTSOpen");
    auto close = (INT32(WINAPI *)(UINT32))GetProcAddress(e, "TTSClose");
    auto append = (INT32(WINAPI *)(UINT32, UINT32, Param16 *, UINT32, const WCHAR *))GetProcAddress(e, "TTSAppend");
    auto speak = (INT32(WINAPI *)(UINT32))GetProcAddress(e, "TTSSpeakAppend");
    auto status = (INT32(WINAPI *)(UINT32, INT32 *))GetProcAddress(e, "TTSReadStatus");
    UINT32 ch = 0;
    g_direct.clear();
    if (open(&ch, 1, direct_audio)) return {};
    std::wstring t = text + L'\0';
    append(ch, (UINT32)params.size(), params.data(), (UINT32)text.size(), t.c_str());
    speak(ch);
    Sleep(50);
    for (int k = 0; k < 2000; ++k) {
        INT32 st[2] = {1, 0};
        if (status(ch, st) == 0 && !st[0]) break;
        Sleep(10);
    }
    Sleep(50);
    close(ch);
    return g_direct;
}

/* ---- the tests ---- */

/* each width its own, so that both can run at once */
#ifdef _WIN64
static const wchar_t *TEST_KEY = L"Software\\OpenOrpheusSapiTest64";
#else
static const wchar_t *TEST_KEY = L"Software\\OpenOrpheusSapiTest32";
#endif

static ISpObjectToken *make_token(const std::wstring &name, const std::wstring &uid)
{
    ISpObjectToken *t = nullptr;
    if (FAILED(CoCreateInstance(CLSID_SpObjectToken, nullptr, CLSCTX_ALL, IID_ISpObjectToken, (void **)&t))) return nullptr;
    std::wstring id = std::wstring(L"HKEY_CURRENT_USER\\") + TEST_KEY + L"\\Tokens\\" + name;
    if (FAILED(t->SetId(nullptr, id.c_str(), TRUE))) {
        t->Release();
        return nullptr;
    }
    t->SetStringValue(TOKEN_VOICE_VALUE, uid.c_str());
    WCHAR clsid[64];
    StringFromGUID2(CLSID_OpenOrpheusEngine, clsid, 64);
    t->SetStringValue(L"CLSID", clsid);
    ISpDataKey *a = nullptr;
    if (SUCCEEDED(t->CreateKey(L"Attributes", &a))) {
        a->SetStringValue(L"Language", L"409;9");
        a->SetStringValue(L"Name", name.c_str());
        a->SetStringValue(L"Gender", L"Male");
        a->SetStringValue(L"Vendor", TOKEN_VENDOR);
        a->Release();
    }
    return t;
}

static double rms(const BYTE *p, size_t bytes)
{
    const short *s = (const short *)p;
    size_t n = bytes / 2;
    double sum = 0;
    for (size_t k = 0; k < n; ++k) sum += (double)s[k] * s[k];
    return n ? std::sqrt(sum / n) : 0;
}

/* ---- one utterance in a process of its own ----
 *
 * The engine's noise comes from rand() on its own thread, whose state carries
 * on from utterance to utterance (the C runtime's, per thread, as the original
 * has it), so two utterances compared sample by sample are each made in a fresh
 * process, as the harness makes them. */

static bool write_file(const std::wstring &path, const void *p, size_t n)
{
    FILE *f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    if (n) fwrite(p, 1, n, f);
    return fclose(f) == 0;
}

static std::vector<BYTE> read_file(const std::wstring &path)
{
    std::vector<BYTE> v;
    FILE *f = _wfopen(path.c_str(), L"rb");
    if (!f) return v;
    BYTE buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) v.insert(v.end(), buf, buf + n);
    fclose(f);
    return v;
}

static std::wstring g_self, g_folder;

/* The audio of one case, made by a new copy of this program. */
static std::vector<BYTE> render(const wchar_t *which)
{
    std::wstring out = g_appdata + L"\\render_" + which + L".raw";
    DeleteFileW(out.c_str());
    std::wstring cmd = L"\"" + g_self + L"\" \"" + g_folder + L"\" \"" + g_appdata + L"\" --render " + which + L" \"" + out + L"\"";
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi;
    std::vector<wchar_t> line(cmd.begin(), cmd.end());
    line.push_back(0);
    if (!CreateProcessW(g_self.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return {};
    WaitForSingleObject(pi.hProcess, 120000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return read_file(out);
}

int wmain(int argc, wchar_t **argv)
{
    if (argc < 3) {
        fwprintf(stderr, L"sapi_test <folder of OpenOrpheusSAPI5.dll> <scratch folder>\n");
        return 2;
    }
    const std::wstring folder = argv[1];
    g_appdata = argv[2];
    {
        WCHAR self[MAX_PATH];
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        g_self = self;
        g_folder = folder;
    }
    const bool rendering = argc >= 6 && !wcscmp(argv[3], L"--render");
    g_quiet = rendering;
    CreateDirectoryW(g_appdata.c_str(), nullptr);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (!rendering) {
        RegDeleteTreeW(HKEY_CURRENT_USER, TEST_KEY);
        printf("%d-bit\n", (int)sizeof(void *) * 8);
    }

    /* the engine first, from where the server will load it, kept from the user's settings */
    HMODULE engine = LoadLibraryExW((folder + L"\\OpenOrpheus.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    check("the engine loads", engine != nullptr);
    if (!engine) return 1;
    check("its settings folder redirected", patch(engine, "SHELL32.dll", "SHGetFolderPathW", (void *)fake_shgfp, (void **)&g_real_shgfp));
    check("its clock fixed", patch(engine, "KERNEL32.dll", "GetSystemTimeAsFileTime", (void *)fake_time, &g_real_time));
    check("its settings key read as missing", patch(engine, "ADVAPI32.dll", "RegOpenKeyExW", (void *)fake_open, (void **)&g_real_open));
    HMODULE server = LoadLibraryExW((folder + L"\\OpenOrpheusSAPI5.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    check("the server loads", server != nullptr);
    if (!server) return 1;
    auto get_class = (HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void **))GetProcAddress(server, "DllGetClassObject");
    auto can_unload = (HRESULT(STDAPICALLTYPE *)())GetProcAddress(server, "DllCanUnloadNow");
    auto reg = (HRESULT(STDAPICALLTYPE *)())GetProcAddress(server, "DllRegisterServer");
    auto unreg = (HRESULT(STDAPICALLTYPE *)())GetProcAddress(server, "DllUnregisterServer");
    check("four exports", get_class && can_unload && reg && unreg);
    if (!get_class || !reg || !unreg) return 1;

    IClassFactory *factory = nullptr;
    check("a factory for the engine", SUCCEEDED(get_class(CLSID_OpenOrpheusEngine, IID_IClassFactory, (void **)&factory)));
    {
        /* the Settings button: offered where OpenOConfig is, beside the 32-bit server or above the 64-bit one */
        IClassFactory *uf = nullptr;
        ISpTokenUI *ui = nullptr;
        BOOL supported = FALSE, other = TRUE;
        if (SUCCEEDED(get_class(CLSID_OpenOrpheusEngineUI, IID_IClassFactory, (void **)&uf)) &&
            SUCCEEDED(uf->CreateInstance(nullptr, IID_ISpTokenUI, (void **)&ui))) {
            ui->IsUISupported(SPDUI_EngineProperties, nullptr, 0, nullptr, &supported);
            ui->IsUISupported(SPDUI_AddRemoveWord, nullptr, 0, nullptr, &other);
            ui->Release();
        }
        if (uf) uf->Release();
        std::wstring up = folder.substr(0, folder.find_last_of(L'\\'));
        bool there = GetFileAttributesW((folder + L"\\OpenOConfig.exe").c_str()) != INVALID_FILE_ATTRIBUTES ||
                     (GetFileAttributesW((folder + L"\\Language").c_str()) == INVALID_FILE_ATTRIBUTES &&
                      GetFileAttributesW((up + L"\\OpenOConfig.exe").c_str()) != INVALID_FILE_ATTRIBUTES);
        check("the Settings button where OpenOConfig is, and nothing else", supported == (there ? TRUE : FALSE) && !other,
              there ? "OpenOConfig there" : "OpenOConfig not there");
    }
    IClassFactory *none = nullptr;
    check("no factory for another class", get_class(CLSID_SpVoice, IID_IClassFactory, (void **)&none) == CLASS_E_CLASSNOTAVAILABLE);
    auto new_voice = [&](const wchar_t *uid, ISpTTSEngine **out) -> HRESULT {
        *out = nullptr;
        ISpTTSEngine *e = nullptr;
        HRESULT h = factory->CreateInstance(nullptr, IID_ISpTTSEngine, (void **)&e);
        if (FAILED(h)) return h;
        ISpObjectWithToken *w = nullptr;
        e->QueryInterface(IID_ISpObjectWithToken, (void **)&w);
        ISpObjectToken *t = make_token(std::wstring(L"t") + uid, uid);
        h = t ? w->SetObjectToken(t) : E_FAIL;
        if (t) t->Release();
        w->Release();
        if (FAILED(h)) {
            e->Release();
            return h;
        }
        *out = e;
        return S_OK;
    };

    ISpTTSEngine *e = nullptr;
    check("a voice that is not there is refused", FAILED(new_voice(L"7fff0000", &e)));
    check("Synthetic Dave", SUCCEEDED(new_voice(L"00010200", &e)) && e);
    if (!e) return 1;
    GUID fmt;
    WAVEFORMATEX *wf = nullptr;
    check("the output format", SUCCEEDED(e->GetOutputFormat(nullptr, nullptr, &fmt, &wf)) && wf &&
                                   wf->wFormatTag == WAVE_FORMAT_PCM && wf->nChannels == 1 && wf->wBitsPerSample == 16,
          wf ? "rate " + str(wf->nSamplesPerSec) : "");
    const DWORD rate = wf ? wf->nSamplesPerSec : 22050;
    CoTaskMemFree(wf);
    const GUID wfid = fmt;

    Site site;
    auto say = [&](ISpTTSEngine *v, Frags &f) { return v->Speak(0, wfid, nullptr, f.head(), &site); };
    const std::wstring QUICK = L"The quick brown fox jumps over the lazy dog.";
    if (rendering) {
        const std::wstring which = argv[4];
        Frags f;
        std::vector<BYTE> audio;
        if (which == L"engine") {
            std::vector<short> pcm = engine_says(engine, QUICK, {{0, 0, 12, 0}, {0, 0, 7, 0}, {0, 0, 1, 100}, {0, 0, 17, 50},
                                                                 {0, 0, 0, 100}, {0, 0, 8, 100}, {0, 0, 2, 0}});
            audio.assign((const BYTE *)pcm.data(), (const BYTE *)(pcm.data() + pcm.size()));
        } else {
            if (which == L"plain") f.text(QUICK);
            if (which == L"jaws") f.mark(L"1").text(L"One").mark(L"2").text(L"two").mark(L"3").text(L"three").mark(L"4");
            if (which == L"jaws_plain") f.text(L"One two three");
            if (which == L"words" || which == L"words_plain") f.text(L"Hello there. How are you?");
            if (which == L"words")
                site.interest = SPFEI(SPEI_WORD_BOUNDARY) | SPFEI(SPEI_SENTENCE_BOUNDARY) | SPFEI(SPEI_TTS_BOOKMARK);
            if (which == L"pieces" || which == L"whole") f.text(L"A busy audio device.");
            if (which == L"pieces") site.writeChunk = 333;
            say(e, f);
            audio = site.audio;
            /* the events too, after the audio: what, where */
            for (auto &ev : site.events) {
                ULONGLONG rec[2] = {(ULONGLONG)ev.id, ev.at};
                audio.insert(audio.end(), (const BYTE *)rec, (const BYTE *)(rec + 2));
            }
            ULONGLONG n = site.events.size();
            audio.insert(audio.end(), (const BYTE *)&n, (const BYTE *)(&n + 1));
        }
        write_file(argv[5], audio.data(), audio.size());
        e->Release();
        factory->Release();
        return 0;
    }
    /* a rendering's audio and events apart */
    struct Rendered {
        std::vector<BYTE> audio;
        std::vector<std::pair<ULONGLONG, ULONGLONG>> events;
    };
    auto rendered = [&](const wchar_t *which) {
        Rendered r;
        std::vector<BYTE> v = render(which);
        if (v.size() < 8) return r;
        ULONGLONG n;
        memcpy(&n, v.data() + v.size() - 8, 8);
        size_t evBytes = (size_t)n * 16;
        if (evBytes + 8 > v.size()) return r;
        size_t audioBytes = v.size() - 8 - evBytes;
        r.audio.assign(v.begin(), v.begin() + audioBytes);
        for (size_t k = 0; k < n; ++k) {
            ULONGLONG rec[2];
            memcpy(rec, v.data() + audioBytes + k * 16, 16);
            r.events.push_back({rec[0], rec[1]});
        }
        return r;
    };
    /* a new voice object for each utterance compared sample by sample: its
     * channel's noise starts from the same seed */
    auto fresh = [&](Frags &f, Site &into) {
        ISpTTSEngine *v = nullptr;
        if (FAILED(new_voice(L"00010200", &v))) return E_FAIL;
        HRESULT h = v->Speak(0, wfid, nullptr, f.head(), &into);
        v->Release();
        return h;
    };

    /* the samples are the engine's own for the same text and parameters */
    {
        Rendered sapi = rendered(L"plain");
        std::vector<BYTE> mine = render(L"engine");
        const size_t pad = rate / 20 * 2;
        bool same = !mine.empty() && sapi.audio.size() == mine.size() + pad && !memcmp(sapi.audio.data(), mine.data(), mine.size());
        check("plain text: the engine's own samples, and 50 ms of silence", same,
              str(sapi.audio.size()) + " bytes against " + str(mine.size()) + " + " + str(pad));
    }
    /* bookmarks between words, as JAWS sends them; their names are not said */
    {
        Frags f;
        f.mark(L"1").text(L"One").mark(L"2").text(L"two").mark(L"3").text(L"three").mark(L"4");
        site.reset();
        HRESULT h = say(e, f);
        std::wstring names;
        ULONGLONG last = 0;
        bool order = true;
        for (auto &ev : site.events)
            if (ev.id == SPEI_TTS_BOOKMARK) {
                names += ev.name + L",";
                order = order && ev.at >= last && ev.at <= site.audio.size();
                last = ev.at;
            }
        std::string seen;
        for (auto &ev : site.events) seen += narrow(ev.name) + "@" + str(ev.at) + " ";
        check("JAWS's pattern: four bookmarks in order", SUCCEEDED(h) && names == L"1,2,3,4," && order, seen);
        bool between = site.events.size() == 4 && site.events[0].at == 0 && site.events[1].at > 0 &&
                       site.events[2].at > site.events[1].at && site.events[3].at > site.events[2].at;
        check("   each between its words", between, seen);
        Rendered jaws = rendered(L"jaws"), plain = rendered(L"jaws_plain");
        check("   and the words as if there were none", !jaws.audio.empty() && jaws.audio == plain.audio,
              str(jaws.audio.size()) + " against " + str(plain.audio.size()));
    }
    {
        Frags f;
        f.mark(L"7").mark(L"8");
        site.reset();
        HRESULT h = say(e, f);
        check("bookmarks with nothing to say are answered", SUCCEEDED(h) && site.count(SPEI_TTS_BOOKMARK) == 2 && site.audio.empty());
        Frags g;
        g.text(L"   ").mark(L"9");
        site.reset();
        h = say(e, g);
        check("so are those after only spaces", SUCCEEDED(h) && site.count(SPEI_TTS_BOOKMARK) == 1);
    }
    /* words and sentences, for hosts that show where speech is */
    {
        Frags f;
        f.text(L"Hello there. How are you?");
        site.reset();
        site.interest = SPFEI(SPEI_WORD_BOUNDARY) | SPFEI(SPEI_SENTENCE_BOUNDARY) | SPFEI(SPEI_TTS_BOOKMARK);
        HRESULT h = say(e, f);
        std::wstring words;
        ULONGLONG last = 0;
        bool order = true;
        for (auto &ev : site.events)
            if (ev.id == SPEI_WORD_BOUNDARY) {
                words += f.all.substr(ev.l, ev.w) + L"|";
                order = order && ev.at >= last;
                last = ev.at;
            }
        check("word boundaries", SUCCEEDED(h) && words == L"Hello|there.|How|are|you?|" && order,
              narrow(words));
        std::wstring sentences;
        for (auto &ev : site.events)
            if (ev.id == SPEI_SENTENCE_BOUNDARY) sentences += f.all.substr(ev.l, ev.w) + L"|";
        check("sentence boundaries", sentences == L"Hello there.|How are you?|",
              narrow(sentences));
        Rendered withMarks = rendered(L"words"), without = rendered(L"words_plain");
        check("   the marks change no sample", !withMarks.audio.empty() && withMarks.audio == without.audio && withMarks.events.size() > without.events.size(),
              str(withMarks.events.size()) + " events against " + str(without.events.size()));
        site.interest = SPFEI(SPEI_TTS_BOOKMARK);
    }
    /* a silence, and spelling */
    {
        Frags f;
        f.text(L"Before").silence(500).text(L"after");
        site.reset();
        say(e, f);
        size_t withPause = site.audio.size();
        Frags g;
        g.text(L"Before").text(L"after");
        site.reset();
        say(e, g);
        long long more = (long long)withPause - (long long)site.audio.size();
        check("a silence of 500 ms", more > (long long)rate * 2 * 4 / 10, str(more) + " bytes more");
        Frags s;
        s.spell(L"house");
        site.reset();
        say(e, s);
        size_t spelled = site.audio.size();
        Frags w;
        w.text(L"house");
        site.reset();
        say(e, w);
        check("spelled out is longer than said", spelled > site.audio.size() * 3 / 2,
              str(spelled) + " against " + str(site.audio.size()));
    }
    /* rate, pitch and volume */
    {
        Frags f;
        f.text(L"Testing the rate of speech.");
        site.reset();
        say(e, f);
        size_t normal = site.audio.size();
        site.reset();
        site.rate = 10;
        say(e, f);
        size_t fast = site.audio.size();
        site.reset();
        site.rate = -10;
        say(e, f);
        size_t slow = site.audio.size();
        check("the application's rate", fast < normal / 2 && slow > normal * 2,
              str(slow) + " / " + str(normal) + " / " + str(fast));
        site.reset();
        say(e, f);
        double loud = rms(site.audio.data(), site.audio.size());
        site.reset();
        site.volume = 50;
        say(e, f);
        double half = rms(site.audio.data(), site.audio.size());
        check("the application's volume", std::fabs(half / loud - 0.5) < 0.01, str((long long)(half * 1000 / loud)));
        Frags lo;
        lo.state.PitchAdj.MiddleAdj = -10;
        lo.text(L"Testing the rate of speech.");
        site.reset();
        HRESULT h = say(e, lo);
        check("pitch markup", SUCCEEDED(h) && !site.audio.empty() && site.audio != std::vector<BYTE>());
        Frags vol;
        vol.state.Volume = 25;
        vol.text(L"Testing the rate of speech.");
        site.reset();
        say(e, vol);
        double quarter = rms(site.audio.data(), site.audio.size());
        check("volume markup, a share of the application's", std::fabs(quarter / loud - 0.25) < 0.01);
    }
    /* SAPI takes part of a block at a time */
    {
        Rendered pieces = rendered(L"pieces"), whole = rendered(L"whole");
        check("written in pieces, the same", !whole.audio.empty() && pieces.audio == whole.audio);
    }
    /* abort, and speech after it */
    {
        Frags f;
        f.text(L"This is a long sentence that will be cut short long before it ends, so that abort can be tested.").mark(L"5");
        site.reset();
        site.abortAt = rate; /* half a second */
        DWORD t0 = GetTickCount();
        HRESULT h = say(e, f);
        DWORD took = GetTickCount() - t0;
        check("abort", SUCCEEDED(h) && site.audio.size() < (size_t)rate * 2 && site.count(SPEI_TTS_BOOKMARK) == 0,
              str(site.audio.size()) + " bytes, " + str(took) + " ms");
        Frags g;
        g.text(L"After the abort.").mark(L"6");
        site.reset();
        h = say(e, g);
        check("   and the next speaks whole", SUCCEEDED(h) && site.count(SPEI_TTS_BOOKMARK) == 1 && site.audio.size() > (size_t)rate);
    }
    /* a skip, one sentence on */
    {
        Frags f;
        f.text(L"First sentence here. Second sentence here. Third sentence here.");
        site.reset();
        say(e, f);
        size_t whole = site.audio.size();
        site.reset();
        site.skipAt = 4000;
        site.skipBy = 1;
        HRESULT h = say(e, f);
        check("a skip of one sentence", SUCCEEDED(h) && site.skipAsked && site.skipped == 1 && site.audio.size() < whole * 3 / 4,
              str(site.audio.size()) + " against " + str(whole));
        site.reset();
        site.skipAt = 4000;
        site.skipBy = 5;
        h = say(e, f);
        check("a skip past the end ends it", SUCCEEDED(h) && site.skipped == 2, str(site.skipped));
    }
    /* every voice speaks */
    {
        std::vector<std::wstring> uids = {L"00011000", L"00011001", L"00013000", L"002c1001", L"00220200", L"00342000", L"015f2000", L"27662000", L"002e1000"};
        std::string bad;
        for (auto &u : uids) {
            ISpTTSEngine *v = nullptr;
            if (FAILED(new_voice(u.c_str(), &v))) {
                bad += narrow(u) + " refused ";
                continue;
            }
            Frags f;
            f.text(L"Testing, one two three.");
            site.reset();
            HRESULT h = v->Speak(0, wfid, nullptr, f.head(), &site);
            if (FAILED(h) || site.audio.size() < (size_t)rate / 2) bad += narrow(u) + " silent ";
            v->Release();
        }
        check("other voices: natural, compact, formant, other languages", bad.empty(), bad);
    }
    e->Release();

    /* ---- registration, below the test key ---- */
    {
        std::wstring root = std::wstring(TEST_KEY) + L"\\Reg";
        SetEnvironmentVariableW(L"OPENORPHEUS_SAPI_TEST_ROOT", root.c_str());
        std::wstring tokens = root + L"\\SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens";
        HKEY k;
        /* Meridian One's token for Brad, as its server writes it, and a stale one of ours */
        RegCreateKeyExW(HKEY_CURRENT_USER, (tokens + L"\\M1C_US_Brad").c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr);
        const wchar_t m1c[] = L"{188B369E-8F98-4F46-AF8F-55A00662CA77}";
        RegSetValueExW(k, L"CLSID", 0, REG_SZ, (const BYTE *)m1c, sizeof m1c);
        RegCloseKey(k);
        WCHAR ours[64];
        StringFromGUID2(CLSID_OpenOrpheusEngine, ours, 64);
        RegCreateKeyExW(HKEY_CURRENT_USER, (tokens + L"\\OpenOrpheus_7fff0000").c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr);
        RegSetValueExW(k, L"CLSID", 0, REG_SZ, (const BYTE *)ours, (DWORD)((wcslen(ours) + 1) * 2));
        RegCloseKey(k);
        HRESULT h = reg();
        check("DllRegisterServer", SUCCEEDED(h), "0x" + std::to_string((unsigned long)h));
        int count = 0;
        bool stale = false, m1cKept = false;
        std::wstring brad, bradVendor, bradLang, dave, carolGender, priyaGender, priyaLang;
        if (!RegOpenKeyExW(HKEY_CURRENT_USER, tokens.c_str(), 0, KEY_READ, &k)) {
            for (DWORD i = 0;; ++i) {
                WCHAR name[256];
                DWORD len = 256;
                if (RegEnumKeyExW(k, i, name, &len, nullptr, nullptr, nullptr, nullptr)) break;
                std::wstring n = name;
                if (n == L"OpenOrpheus_7fff0000") stale = true;
                if (n == L"M1C_US_Brad") m1cKept = true;
                if (n.rfind(L"OpenOrpheus_", 0) == 0) ++count;
                auto get = [&](const std::wstring &sub, const wchar_t *v) {
                    WCHAR buf[256];
                    DWORD size = sizeof buf;
                    return RegGetValueW(k, (n + sub).c_str(), v, RRF_RT_REG_SZ, nullptr, buf, &size) ? std::wstring()
                                                                                                    : std::wstring(buf);
                };
                if (n == L"OpenOrpheus_00011000") {
                    brad = get(L"", nullptr);
                    bradVendor = get(L"\\Attributes", L"Vendor");
                    bradLang = get(L"\\Attributes", L"Language");
                }
                if (n == L"OpenOrpheus_00010200") dave = get(L"\\Attributes", L"Name");
                if (n == L"OpenOrpheus_002c1001") carolGender = get(L"\\Attributes", L"Gender");
                if (n == L"OpenOrpheus_005b2000") {
                    priyaGender = get(L"\\Attributes", L"Gender");
                    priyaLang = get(L"\\Attributes", L"Language");
                }
            }
            RegCloseKey(k);
        }
        check("a token for every voice", count == 244, str(count));
        check("   Hindi's Priya, female and Hindi", priyaGender == L"Female" && priyaLang == L"439;39",
              narrow(priyaGender) + " " + narrow(priyaLang));
        check("   the stale one taken out, Meridian One's kept", !stale && m1cKept);
        check("   names, vendor, language, gender",
              brad == L"OpenOrpheus Brad (US English)" && bradVendor == L"RetroBunn" && bradLang == L"409;9" &&
                  dave == L"OpenOrpheus Synthetic Dave (US English)" && carolGender == L"Female",
              narrow(brad));
        WCHAR inproc[MAX_PATH];
        DWORD size = sizeof inproc;
        std::wstring cls = root + L"\\SOFTWARE\\Classes\\CLSID\\" + ours + L"\\InprocServer32";
        bool path = !RegGetValueW(HKEY_CURRENT_USER, cls.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, inproc, &size) &&
                    std::wstring(inproc).find(L"OpenOrpheusSAPI5.dll") != std::wstring::npos;
        check("   the class, with this DLL's path", path);
        /* the languages chosen in the installer: their voices and no others, a
         * choice in place of the last, and all again when there is none */
        {
            const std::wstring settings = root + L"\\SOFTWARE\\OpenOrpheus";
            auto choose = [&](const wchar_t *codes) {
                HKEY s;
                if (RegCreateKeyExW(HKEY_CURRENT_USER, settings.c_str(), 0, nullptr, 0, KEY_WRITE | KEY_WOW64_64KEY, nullptr, &s, nullptr)) return;
                RegSetValueExW(s, L"Languages", 0, REG_SZ, (const BYTE *)codes, (DWORD)((wcslen(codes) + 1) * 2));
                RegCloseKey(s);
            };
            /* the tokens of ours by language, as "439;39:9 " */
            auto tally = [&] {
                std::map<std::wstring, int> by;
                HKEY t;
                if (!RegOpenKeyExW(HKEY_CURRENT_USER, tokens.c_str(), 0, KEY_READ, &t)) {
                    for (DWORD i = 0;; ++i) {
                        WCHAR name[256], lang[64];
                        DWORD len = 256, size = sizeof lang;
                        if (RegEnumKeyExW(t, i, name, &len, nullptr, nullptr, nullptr, nullptr)) break;
                        if (wcsncmp(name, L"OpenOrpheus_", 12)) continue;
                        if (RegGetValueW(t, (std::wstring(name) + L"\\Attributes").c_str(), L"Language", RRF_RT_REG_SZ, nullptr, lang, &size)) wcscpy_s(lang, L"?");
                        ++by[lang];
                    }
                    RegCloseKey(t);
                }
                std::string s;
                for (auto &b : by) s += narrow(b.first) + ":" + str(b.second) + " ";
                return s;
            };
            choose(L"00091");
            h = reg();
            check("only Hindi chosen: its nine voices", SUCCEEDED(h) && tally() == "439;39:9 ", tally());
            choose(L"00351 00044 10086");
            h = reg();
            check("   then Portuguese, UK English and Cantonese: theirs, Hindi's gone",
                  SUCCEEDED(h) && tally() == "809;9:13 816;16:9 C04;4:9 ", tally());
            choose(L"00099");
            h = reg();
            check("   a language there is none of: refused, and no token left", FAILED(h) && tally().empty(), tally());
            RegDeleteTreeW(HKEY_CURRENT_USER, settings.c_str());
            h = reg();
            int all = 0;
            std::stringstream words(tally());
            for (std::string w; words >> w;) all += atoi(w.substr(w.find(':') + 1).c_str());
            check("   and with no choice, every voice again", SUCCEEDED(h) && all == 244, str(all));
        }
        h = unreg();
        count = 0;
        m1cKept = false;
        if (!RegOpenKeyExW(HKEY_CURRENT_USER, tokens.c_str(), 0, KEY_READ, &k)) {
            for (DWORD i = 0;; ++i) {
                WCHAR name[256];
                DWORD len = 256;
                if (RegEnumKeyExW(k, i, name, &len, nullptr, nullptr, nullptr, nullptr)) break;
                if (!wcsncmp(name, L"OpenOrpheus_", 12)) ++count;
                if (!wcscmp(name, L"M1C_US_Brad")) m1cKept = true;
            }
            RegCloseKey(k);
        }
        HKEY c;
        bool classGone = RegOpenKeyExW(HKEY_CURRENT_USER, (root + L"\\SOFTWARE\\Classes\\CLSID\\" + ours).c_str(), 0, KEY_READ, &c) != 0;
        check("DllUnregisterServer: ours gone, Meridian One's kept", SUCCEEDED(h) && !count && m1cKept && classGone);
        SetEnvironmentVariableW(L"OPENORPHEUS_SAPI_TEST_ROOT", nullptr);
    }

    /* ---- Windows' own SAPI, the class registered in this process only ---- */
    {
        DWORD cookie = 0;
        HRESULT h = CoRegisterClassObject(CLSID_OpenOrpheusEngine, factory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &cookie);
        check("the class for this process", SUCCEEDED(h));
        ISpVoice *voice = nullptr;
        h = CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void **)&voice);
        check("SpVoice", SUCCEEDED(h) && voice);
        ISpObjectToken *token = make_token(L"sapi_brad", L"00011000");
        if (voice && token) {
            h = voice->SetVoice(token);
            check("SetVoice to OpenOrpheus Brad", SUCCEEDED(h), "0x" + std::to_string((unsigned long)h));
            ISpStream *stream = nullptr;
            CoCreateInstance(CLSID_SpStream, nullptr, CLSCTX_ALL, IID_ISpStream, (void **)&stream);
            WAVEFORMATEX f = {WAVE_FORMAT_PCM, 1, rate, rate * 2, 2, 16, 0};
            std::wstring wav = g_appdata + L"\\sapi_" + std::to_wstring(sizeof(void *) * 8) + L".wav";
            h = stream ? stream->BindToFile(wav.c_str(), SPFM_CREATE_ALWAYS, &wfid, &f, 0) : E_FAIL;
            if (SUCCEEDED(h)) h = voice->SetOutput(stream, TRUE);
            voice->SetInterest(SPFEI(SPEI_TTS_BOOKMARK) | SPFEI(SPEI_WORD_BOUNDARY), SPFEI(SPEI_TTS_BOOKMARK) | SPFEI(SPEI_WORD_BOUNDARY));
            h = SUCCEEDED(h) ? voice->Speak(L"Hello <bookmark mark=\"1\"/> from <rate absspeed=\"5\">OpenOrpheus</rate>, through SAPI.",
                                            SPF_IS_XML, nullptr)
                             : h;
            check("Speak with markup", SUCCEEDED(h), "0x" + std::to_string((unsigned long)h));
            voice->SetOutput(nullptr, TRUE);
            if (stream) {
                stream->Close();
                stream->Release();
            }
            WIN32_FILE_ATTRIBUTE_DATA a;
            bool sized = GetFileAttributesExW(wav.c_str(), GetFileExInfoStandard, &a) && a.nFileSizeLow > rate;
            check("   a WAV of it", sized, str(sized ? a.nFileSizeLow : 0) + " bytes");
            /* SAPI hands a program its events only when it speaks to an audio
             * device, not to a file: to the default device at volume 0, silent */
            voice->SetVolume(0);
            h = voice->Speak(L"Hello <bookmark mark=\"1\"/> from <rate absspeed=\"5\">OpenOrpheus</rate>, through SAPI.",
                             SPF_IS_XML, nullptr);
            int marks = 0, words = 0;
            SPEVENT ev;
            ULONG got = 0;
            while (SUCCEEDED(voice->GetEvents(1, &ev, &got)) && got) {
                if (ev.eEventId == SPEI_TTS_BOOKMARK) ++marks;
                if (ev.eEventId == SPEI_WORD_BOUNDARY) ++words;
                if (ev.elParamType == SPET_LPARAM_IS_STRING || ev.elParamType == SPET_LPARAM_IS_TOKEN ||
                    ev.elParamType == SPET_LPARAM_IS_OBJECT || ev.elParamType == SPET_LPARAM_IS_POINTER)
                    CoTaskMemFree((void *)ev.lParam);
            }
            check("   to a device: its bookmark and words came", SUCCEEDED(h) && marks == 1 && words == 6,
                  str(marks) + " mark, " + str(words) + " words");
            token->Release();
        }
        if (voice) voice->Release();
        CoRevokeClassObject(cookie);
    }

    factory->Release();
    RegDeleteTreeW(HKEY_CURRENT_USER, TEST_KEY);
    printf("%s\n", g_fails ? (std::to_string(g_fails) + " FAILED").c_str() : "all passed");
    CoUninitialize();
    return g_fails ? 1 : 0;
}
