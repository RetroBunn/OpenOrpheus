// orpheus_harness: drive an Orpheus TTS DLL (the original A3s.dll or a rebuilt
// one) and capture its exact PCM output through the callback audio method.
//
//   orpheus_harness --dll orig\A3s.dll --list
//   orpheus_harness --dll orig\A3s.dll --voice-uid 0x00011000 --text "Hello." --out hello.wav
//       [--lang CODE --voice N]                 voice by language code and index instead
//       [--param NAME_OR_NUM=VALUE ...]         applied at text position 0
//       [--param-at POS:NAME_OR_NUM=VALUE ...]  applied at text position POS
//       [--text-file in.txt] [--ttp] [--pts] [--repeat N]
//       [--open-time UNIX_SECONDS | --real-time]
//       [--settings-dir DIR | --keep-settings | --user-settings]
//       [--hybrid oo_hybrid.dll]               run decompiled functions inside the original
//   orpheus_harness --dll DLL --voice-uid UID --text "Hello." --play [--stop-after MS]
//   orpheus_harness --dll DLL --voice-uid UID --text-file in.txt --out out.tsv --ttp-lines
//
// --ttp-lines speaks nothing: it writes one line for each line of the text
// file, with what TTSTTP gives for it, separated by tabs: the grammar, the
// phonemes and the prosody. Thousands of words take seconds, for checking a
// language's rules. With --ttp also TTSGetPros's: each phoneme's duration and
// pitch, about two seconds a line.
//
// --play speaks through the internal audio device (audio method 0) instead of
// capturing: the text is heard on the default output device. The harness polls
// TTSReadStatus every 5 ms and prints, in milliseconds after TTSSpeak, when
// talking starts and stops and each new last index mark (parameter 14 places
// marks: --param-at POS:14=VALUE). --stop-after MS calls TTSMute then. Nothing
// is written; the audio is the device's.
//
// Parameter values are integers (decimal or 0x hex). For the language
// parameter (12) "L<code>" gives a language by its code (e.g. L33 = French),
// and for the voice parameter (7) "U<uid>" gives a voice by its uid.
// Language and voice are applied first at position 0; then all parameters are
// applied in position order (ties keep the order given).
//
// Output: <out> (16-bit mono WAV), <out>.txt (settings, format, index marks,
// sample count) and with --ttp <out>.ttp.txt (the TTSTTP grammar, phoneme and
// prosody strings for the same text and parameters, and what TTSGetPros and
// TTSGetUnits give for those, taken after the audio has been captured so they
// cannot affect it).
//
// --pts speaks through TTSPTS instead of TTSSpeak: TTSTTP first turns the text
// into phonemes and prosody, then TTSPTS speaks those. TTSTTP does not write
// PhonIndex back (docs/api.md), so with --pts a parameter's position is its
// phoneme position. TTSPTS synthesises the first block on this thread and the
// engine thread the rest, so the capture is the same as for TTSSpeak.
//
// Exit codes: 0 complete, 8 stalled (the engine kept reporting talking but sent
// no audio for --stall-ms, default 10000; the output so far is still written),
// 1 bad arguments, 2-7 errors (see the messages).
//
// Settings isolation: by default the engine gets a new, empty AppData folder
// (factory voices, no exceptions), deleted afterwards. --user-settings
// uses the real %APPDATA%\Orpheus instead, which the engine also rewrites.
// OpenOrpheus.dll's settings key (HKEY_CURRENT_USER\Software\OpenOrpheus) is
// isolated too: it reads as missing, or with --reg NAME=VALUE (a number is a
// 2-byte binary value, as OpenOConfig writes it; anything else a string) as a key holding those values, in a registry
// hive of the run's own; the real key is never read. The original never sets
// its settings key's name, so it keeps its defaults (docs/determinism.md).
//
// Reproducibility: the engine seeds rand() from the clock in TTSOpen, and the
// synthesis thread's rand() state carries over from one utterance to the next.
// The harness fixes the clock during TTSOpen (see below), so the FIRST
// utterance in a process is reproducible. Later --repeat runs of formant voices
// differ by design; capture reference audio one process per utterance.
#include <windows.h>
#include <algorithm>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>
#include "orpheus_api.h"

namespace {

struct Api {
    HMODULE dll = nullptr;
    PFN_TTSStartUp StartUp;
    PFN_TTSCloseDown CloseDown;
    PFN_TTSVersion Version;
    PFN_TTSOpen Open;
    PFN_TTSClose Close;
    PFN_TTSGetLangs GetLangs;
    PFN_TTSGetVoices GetVoices;
    PFN_TTSDescParams DescParams;
    PFN_TTSGetParams GetParams;
    PFN_TTSGetWaveFormat GetWaveFormat;
    PFN_TTSSpeak Speak;
    PFN_TTSReadStatus ReadStatus;
    PFN_TTSMute Mute;
    PFN_TTSTTP Ttp;
    PFN_TTSPTS Pts;
    PFN_TTSGetPros GetPros;
    PFN_TTSGetUnits GetUnits;
};

template <class T>
bool Bind(HMODULE m, const char* name, T& out) {
    out = reinterpret_cast<T>(GetProcAddress(m, name));
    if (!out) std::fprintf(stderr, "missing export %s\n", name);
    return out != nullptr;
}

bool LoadApi(const wchar_t* path, Api& a) {
    // Altered search path: the DLL's own folder is searched for its dependencies
    // (DNA.dll). The engine finds Language\ next to itself.
    a.dll = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!a.dll) {
        std::fprintf(stderr, "LoadLibrary failed: error %lu\n", GetLastError());
        return false;
    }
    return Bind(a.dll, "TTSStartUp", a.StartUp) && Bind(a.dll, "TTSCloseDown", a.CloseDown) &&
           Bind(a.dll, "TTSVersion", a.Version) && Bind(a.dll, "TTSOpen", a.Open) &&
           Bind(a.dll, "TTSClose", a.Close) && Bind(a.dll, "TTSGetLangs", a.GetLangs) &&
           Bind(a.dll, "TTSGetVoices", a.GetVoices) && Bind(a.dll, "TTSDescParams", a.DescParams) &&
           Bind(a.dll, "TTSGetParams", a.GetParams) &&
           Bind(a.dll, "TTSGetWaveFormat", a.GetWaveFormat) && Bind(a.dll, "TTSSpeak", a.Speak) &&
           Bind(a.dll, "TTSReadStatus", a.ReadStatus) && Bind(a.dll, "TTSMute", a.Mute) &&
           Bind(a.dll, "TTSTTP", a.Ttp) &&
           Bind(a.dll, "TTSPTS", a.Pts) && Bind(a.dll, "TTSGetPros", a.GetPros) &&
           Bind(a.dll, "TTSGetUnits", a.GetUnits);
}

// ---- fixed clock during TTSOpen -------------------------------------------
//
// TTSOpen builds a per-channel object whose constructor (A3s.dll 0x2341DFE0)
// calls srand(time(NULL)) and then fills a table with rand() (0x2341D010).
// The formant voices use that table, so their output depends on the second
// the channel was opened. To make captures reproducible, the harness
// redirects A3s.dll's import of GetSystemTimeAsFileTime (which the CRT's
// time() calls) to a fixed value while TTSOpen runs. Nothing on disk changes.

FILETIME g_fixedTime{};
bool g_fixTime = false;
void(WINAPI* g_realGetSystemTimeAsFileTime)(LPFILETIME) = nullptr;

void WINAPI FixedGetSystemTimeAsFileTime(LPFILETIME ft) {
    if (g_fixTime) *ft = g_fixedTime;
    else g_realGetSystemTimeAsFileTime(ft);
}

// Replace one imported function in `mod`'s import address table.
bool PatchImport(HMODULE mod, const char* dllName, const char* funcName, void* repl, void** orig) {
    auto base = reinterpret_cast<BYTE*>(mod);
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
        if (_stricmp(reinterpret_cast<char*>(base + imp->Name), dllName) != 0) continue;
        auto names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->OriginalFirstThunk);
        auto iat = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (std::strcmp(reinterpret_cast<char*>(byName->Name), funcName) != 0) continue;
            DWORD old;
            if (!VirtualProtect(&iat->u1.Function, sizeof(void*), PAGE_READWRITE, &old)) return false;
            *orig = reinterpret_cast<void*>(iat->u1.Function);
            iat->u1.Function = reinterpret_cast<ULONG_PTR>(repl);
            VirtualProtect(&iat->u1.Function, sizeof(void*), old, &old);
            return true;
        }
    }
    return false;
}

// ---- private settings folder ----------------------------------------------
//
// The engine keeps its voice tables (*.vcn) in <CSIDL_APPDATA>\Orpheus\PlusSettings
// and its exceptions in <CSIDL_APPDATA>\Orpheus\Lexicon (A3s.dll 0x23416C90),
// and rewrites the voice tables every time it starts (0x23427610). So by default
// the harness redirects CSIDL_APPDATA, and only that folder, to a new empty
// directory. The engine then starts from its factory voice set, and the real
// settings folder is neither read nor modified. The activation data
// (CSIDL_COMMON_APPDATA and the registry) is not touched.

std::wstring g_appDataOverride;
HRESULT(WINAPI* g_realSHGetFolderPathW)(HWND, int, HANDLE, DWORD, LPWSTR) = nullptr;

HRESULT WINAPI RedirectedSHGetFolderPathW(HWND hwnd, int csidl, HANDLE token, DWORD flags, LPWSTR path) {
    const int CSIDL_APPDATA_ = 0x001A, CSIDL_FOLDER_MASK_ = 0x00FF;
    if (!g_appDataOverride.empty() && (csidl & CSIDL_FOLDER_MASK_) == CSIDL_APPDATA_) {
        wcscpy_s(path, MAX_PATH, g_appDataOverride.c_str());
        return S_OK;
    }
    return g_realSHGetFolderPathW(hwnd, csidl, token, flags, path);
}

// ---- OpenOrpheus.dll's settings key ---------------------------------------
//
// Opening HKEY_CURRENT_USER\Software\OpenOrpheus through the DLL's import of
// RegOpenKeyExW finds nothing, or with --reg a registry hive of the run's own
// (RegLoadAppKeyW: a file in the temporary folder that no other program sees,
// deleted afterwards) holding the values given.

std::vector<std::pair<std::wstring, std::wstring>> g_regValues;
std::wstring g_hivePath;
HKEY g_hive = nullptr;
LSTATUS(WINAPI* g_realRegOpenKeyExW)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY) = nullptr;

HKEY Hive() {
    if (g_hive) return g_hive;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_hivePath = std::wstring(tmp) + L"orpheus_harness_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
                 std::to_wstring(GetTickCount()) + L".hiv";
    if (RegLoadAppKeyW(g_hivePath.c_str(), &g_hive, KEY_ALL_ACCESS, 0, 0) != ERROR_SUCCESS) {
        g_hive = nullptr;
        return nullptr;
    }
    for (const auto& [name, value] : g_regValues) {
        wchar_t* end = nullptr;
        const unsigned long n = std::wcstoul(value.c_str(), &end, 0);
        if (!value.empty() && end && !*end) {
            // as the configuration program writes them: 2-byte binary values, which the engine's reader takes
            const WORD d = WORD(n);
            RegSetValueExW(g_hive, name.c_str(), 0, REG_BINARY, reinterpret_cast<const BYTE*>(&d), sizeof d);
        } else {
            RegSetValueExW(g_hive, name.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                           DWORD((value.size() + 1) * sizeof(wchar_t)));
        }
    }
    return g_hive;
}

LSTATUS WINAPI RedirectedRegOpenKeyExW(HKEY key, LPCWSTR sub, DWORD opts, REGSAM sam, PHKEY out) {
    if (key == HKEY_CURRENT_USER && sub && _wcsicmp(sub, L"Software\\OpenOrpheus") == 0) {
        HKEY h = g_regValues.empty() ? nullptr : Hive();
        if (!h) return ERROR_FILE_NOT_FOUND;
        return g_realRegOpenKeyExW(h, nullptr, 0, sam, out);
    }
    return g_realRegOpenKeyExW(key, sub, opts, sam, out);
}

void HiveEnd() {
    if (!g_hive) return;
    RegCloseKey(g_hive);
    g_hive = nullptr;
    std::error_code ec;
    const std::filesystem::path hive(g_hivePath);
    for (const auto& f : std::filesystem::directory_iterator(hive.parent_path(), ec))
        if (f.path().filename().wstring().rfind(hive.filename().wstring(), 0) == 0) std::filesystem::remove(f.path(), ec);
}

// ---- capture -------------------------------------------------------------

struct Mark {
    unsigned long long pos;  // absolute sample position
    DWORD type, value;
};

int g_hybridCount = -1;  // functions patched in by --hybrid, or -1

std::mutex g_lock;
std::vector<short> g_pcm;
std::vector<Mark> g_marks;
DWORD g_calls = 0;
DWORD g_lastCallTick = 0;

DWORD WINAPI AudioCallback(DWORD /*channel*/, short* buff, DWORD written, AUCTL* ctl, DWORD nctl) {
    std::lock_guard<std::mutex> lk(g_lock);
    unsigned long long base = g_pcm.size();
    if (written && buff) g_pcm.insert(g_pcm.end(), buff, buff + written);
    for (DWORD i = 0; ctl && i < nctl; ++i)
        g_marks.push_back({base + ctl[i].pos, ctl[i].type, ctl[i].value});
    ++g_calls;
    g_lastCallTick = GetTickCount();
    return 0;  // 0 = consumed (see orpheus_api.h)
}

unsigned long long Fnv1a(const std::vector<short>& v) {
    unsigned long long h = 1469598103934665603ull;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(v.data());
    for (size_t i = 0; i < v.size() * sizeof(short); ++i) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

bool WriteWav(const std::wstring& path, const std::vector<short>& pcm, DWORD rate) {
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    DWORD dataBytes = DWORD(pcm.size() * 2), riff = 36 + dataBytes, fmtLen = 16, byteRate = rate * 2;
    WORD fmtTag = 1, channels = 1, align = 2, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&fmtLen, 4, 1, f); std::fwrite(&fmtTag, 2, 1, f); std::fwrite(&channels, 2, 1, f);
    std::fwrite(&rate, 4, 1, f); std::fwrite(&byteRate, 4, 1, f); std::fwrite(&align, 2, 1, f);
    std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&dataBytes, 4, 1, f);
    if (!pcm.empty()) std::fwrite(pcm.data(), 2, pcm.size(), f);
    return std::fclose(f) == 0;
}

// Text for the sidecar files: backslash and control characters escaped, so
// every value stays on one line.
std::wstring Escape(const wchar_t* s, size_t n) {
    std::wstring r;
    for (size_t i = 0; i < n; ++i) {
        wchar_t c = s[i];
        if (c == L'\\') r += L"\\\\";
        else if (c < 0x20 || c == 0x7F) {
            wchar_t buf[8];
            swprintf_s(buf, L"\\x%02X", unsigned(c));
            r += buf;
        } else r += c;
    }
    return r;
}

// ---- options -------------------------------------------------------------

struct ParamSpec {
    DWORD pos;
    std::wstring name, value;
};

struct Options {
    std::wstring dll, text, out;
    bool list = false, ttp = false, ttpLines = false, pts = false;
    bool play = false;     // speak through the internal audio device
    DWORD stopAfterMs = 0; // with play: TTSMute this long after TTSSpeak
    long lang = -1, voice = -1;
    unsigned long voiceUid = 0;
    std::vector<ParamSpec> params;
    int repeat = 1;
    DWORD timeoutMs = 300000;
    DWORD stallMs = 10000;
    bool realTime = false;
    long long openTime = 1767225600;  // 2026-01-01 00:00:00 UTC, seen by time() during TTSOpen
    bool userSettings = false;        // use the real %APPDATA%\Orpheus (reads and rewrites it)
    std::wstring settingsDir;         // use (and keep) this folder as the engine's AppData
    bool keepSettings = false;
    std::wstring hybrid;              // oo_hybrid.dll: patch decompiled functions into the original
};

std::wstring ReadUtf8File(const std::wstring& path) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return {};
    std::string bytes;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) bytes.append(buf, n);
    std::fclose(f);
    if (bytes.size() >= 3 && (unsigned char)bytes[0] == 0xEF && (unsigned char)bytes[1] == 0xBB &&
        (unsigned char)bytes[2] == 0xBF)
        bytes.erase(0, 3);
    int len = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), int(bytes.size()), nullptr, 0);
    std::wstring w(len, L'\0');
    if (len) MultiByteToWideChar(CP_UTF8, 0, bytes.data(), int(bytes.size()), &w[0], len);
    return w;
}

void Usage() {
    std::fprintf(stderr,
                 "usage: orpheus_harness --dll PATH --list\n"
                 "       orpheus_harness --dll PATH (--voice-uid UID | --lang CODE --voice N)\n"
                 "                       (--text T | --text-file F) --out FILE.wav [--ttp] [--pts]\n"
                 "       orpheus_harness --dll PATH (--voice-uid UID | --lang CODE --voice N)\n"
                 "                       (--text T | --text-file F) --play [--stop-after MS]\n"
                 "       [--reg NAME=VALUE ...]  OpenOrpheus.dll's settings, in a registry hive of the run's own\n"
                 "                       [--param NAME=VALUE ...] [--param-at POS:NAME=VALUE ...]\n"
                 "                       [--repeat N] [--open-time S | --real-time]\n"
                 "                       [--settings-dir DIR | --keep-settings | --user-settings]\n"
                 "see the comment at the top of harness.cpp for details\n");
}

bool ParseParam(const wchar_t* v, DWORD pos, Options& o) {
    const wchar_t* eq = std::wcschr(v, L'=');
    if (!eq || eq == v) return false;
    o.params.push_back({pos, std::wstring(v, eq), std::wstring(eq + 1)});
    return true;
}

bool ParseArgs(int argc, wchar_t** argv, Options& o) {
    bool haveText = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        auto next = [&]() -> const wchar_t* { return i + 1 < argc ? argv[++i] : nullptr; };
        const wchar_t* v = nullptr;
        if (a == L"--list") o.list = true;
        else if (a == L"--ttp") o.ttp = true;
        else if (a == L"--ttp-lines") o.ttpLines = true;
        else if (a == L"--pts") o.pts = true;
        else if (a == L"--play") o.play = true;
        else if (a == L"--reg" && (v = next())) {
            const wchar_t* eq = std::wcschr(v, L'=');
            if (!eq || eq == v) return false;
            g_regValues.emplace_back(std::wstring(v, eq), std::wstring(eq + 1));
        }
        else if (a == L"--stop-after" && (v = next())) o.stopAfterMs = DWORD(std::wcstoul(v, nullptr, 10));
        else if (a == L"--dll" && (v = next())) o.dll = v;
        else if (a == L"--text" && (v = next())) { o.text = v; haveText = true; }
        else if (a == L"--text-file" && (v = next())) { o.text = ReadUtf8File(v); haveText = true; }
        else if (a == L"--out" && (v = next())) o.out = v;
        else if (a == L"--lang" && (v = next())) o.lang = std::wcstol(v, nullptr, 10);
        else if (a == L"--voice" && (v = next())) o.voice = std::wcstol(v, nullptr, 10);
        else if (a == L"--voice-uid" && (v = next())) o.voiceUid = std::wcstoul(v, nullptr, 0);
        else if (a == L"--repeat" && (v = next())) o.repeat = int(std::wcstol(v, nullptr, 10));
        else if (a == L"--timeout" && (v = next())) o.timeoutMs = DWORD(std::wcstoul(v, nullptr, 10));
        else if (a == L"--stall-ms" && (v = next())) o.stallMs = DWORD(std::wcstoul(v, nullptr, 10));
        else if (a == L"--real-time") o.realTime = true;
        else if (a == L"--user-settings") o.userSettings = true;
        else if (a == L"--settings-dir" && (v = next())) o.settingsDir = v;
        else if (a == L"--keep-settings") o.keepSettings = true;
        else if (a == L"--hybrid" && (v = next())) o.hybrid = v;
        else if (a == L"--open-time" && (v = next())) o.openTime = _wcstoi64(v, nullptr, 10);
        else if (a == L"--param" && (v = next())) { if (!ParseParam(v, 0, o)) return false; }
        else if (a == L"--param-at" && (v = next())) {
            wchar_t* colon = nullptr;
            DWORD pos = DWORD(std::wcstoul(v, &colon, 10));
            if (!colon || *colon != L':' || !ParseParam(colon + 1, pos, o)) return false;
        } else {
            return false;
        }
    }
    if (o.dll.empty()) return false;
    if (o.voiceUid) { o.lang = long(o.voiceUid >> 16); }
    if (!o.list && (o.lang < 0 || (o.voice < 0 && !o.voiceUid) || !haveText || (o.out.empty() && !o.play)))
        return false;
    if (o.userSettings && !g_regValues.empty()) return false;
    return o.repeat >= 1;
}

long ParamNumber(const std::wstring& name, const TTSPARDESC* desc, DWORD n) {
    wchar_t* end = nullptr;
    long num = std::wcstol(name.c_str(), &end, 10);
    if (end && *end == 0 && !name.empty()) return num;
    for (DWORD i = 0; i < n; ++i)
        if (desc[i].Name && _wcsicmp(desc[i].Name, name.c_str()) == 0) return long(i);
    return -1;
}

// ---- engine queries -------------------------------------------------------

struct Engine {
    Api api;
    DWORD chan = 0;
    DWORD nLangs = 0;
    TTSLANGINFO* langs = nullptr;
    DWORD nDesc = 0;
    TTSPARDESC* desc = nullptr;

    long LangIndex(long code) const {
        for (DWORD i = 0; i < nLangs; ++i)
            if (long(langs[i].IDNum) == code) return long(i);
        return -1;
    }
    // Index of a voice within its language (the uid's high word), or -1.
    long VoiceIndex(unsigned long uid) {
        DWORD nv = 0;
        TTSVOICEINFO_EX* vs = nullptr;
        if (api.GetVoices(chan, uid >> 16, &nv, &vs)) return -1;
        for (DWORD k = 0; k < nv; ++k)
            if (vs[k].Uid == uid) return long(k);
        return -1;
    }
};

// Turn the parsed parameter specs into TTSPARAMs. Language and voice come first.
bool BuildParams(Engine& eng, const Options& o, long langIndex, long voiceIndex, std::vector<TTSPARAM>& out) {
    out.push_back({0, 0, TTSP_LANGUAGE, langIndex});
    out.push_back({0, 0, TTSP_VOICE, voiceIndex});
    std::vector<TTSPARAM> rest;
    for (const auto& p : o.params) {
        long num = ParamNumber(p.name, eng.desc, eng.nDesc);
        if (num < 0) { std::fprintf(stderr, "unknown parameter %ls\n", p.name.c_str()); return false; }
        long value;
        if (num == long(TTSP_LANGUAGE) && !p.value.empty() && (p.value[0] == L'L' || p.value[0] == L'l')) {
            value = eng.LangIndex(std::wcstol(p.value.c_str() + 1, nullptr, 10));
            if (value < 0) { std::fprintf(stderr, "language %ls not installed\n", p.value.c_str()); return false; }
        } else if (num == long(TTSP_VOICE) && !p.value.empty() && (p.value[0] == L'U' || p.value[0] == L'u')) {
            value = eng.VoiceIndex(std::wcstoul(p.value.c_str() + 1, nullptr, 0));
            if (value < 0) { std::fprintf(stderr, "voice %ls not installed\n", p.value.c_str()); return false; }
        } else {
            value = std::wcstol(p.value.c_str(), nullptr, 0);
        }
        rest.push_back({p.pos, 0, DWORD(num), value});
    }
    std::stable_sort(rest.begin(), rest.end(),
                     [](const TTSPARAM& a, const TTSPARAM& b) { return a.TextIndex < b.TextIndex; });
    out.insert(out.end(), rest.begin(), rest.end());
    return true;
}

// ---- main ----------------------------------------------------------------

void List(Engine& eng, const WAVEFORMATEX& wf) {
    Api& api = eng.api;
    std::setlocale(LC_CTYPE, ".UTF-8");  // the names in UTF-8: some voices' are in Greek
    std::printf("channel %lu, wave format: tag %u, %u ch, %lu Hz, %u bits\n", eng.chan, wf.wFormatTag,
                wf.nChannels, wf.nSamplesPerSec, wf.wBitsPerSample);
    std::printf("\n%lu parameters:\n", eng.nDesc);
    for (DWORD i = 0; i < eng.nDesc; ++i)
        std::printf("  %2lu  %-18ls type %lu  [%ld, %ld]\n", i, eng.desc[i].Name ? eng.desc[i].Name : L"?",
                    eng.desc[i].PType, eng.desc[i].MinValue, eng.desc[i].MaxValue);
    std::vector<LONG> cur(eng.nDesc + 8);
    if (!api.GetParams(eng.chan, cur.data())) {
        std::printf("current values:");
        for (DWORD i = 0; i < eng.nDesc; ++i) std::printf(" %ld", cur[i]);
        std::printf("\n");
    }
    std::printf("\n%lu languages (index, code, name, versions):\n", eng.nLangs);
    for (DWORD i = 0; i < eng.nLangs; ++i) {
        const TTSLANGINFO& l = eng.langs[i];
        std::printf("  %2lu  %5lu  %-28ls %u %u %u %u\n", i, l.IDNum, l.Name, l.Ver[0], l.Ver[1], l.Ver[2], l.Ver[3]);
        DWORD nv = 0;
        TTSVOICEINFO_EX* vs = nullptr;
        if (api.GetVoices(eng.chan, l.IDNum, &nv, &vs) == 0)
            for (DWORD k = 0; k < nv; ++k)
                std::printf("        voice %lu: %-20ls uid %#010lx flags %#06lx gender %u age %u pitch %ld (+132: %lu)\n",
                            k, vs[k].Name, vs[k].Uid, vs[k].Flags, vs[k].Gender, vs[k].Age, vs[k].DefPitch,
                            vs[k].unknown132);
    }
}

// Wait until the engine is saying nothing on this channel: either it reports
// not talking and no audio has come for 300 ms, held for 300 ms (several of
// the engine thread's ticks, which is when it updates the status and starts
// what is still queued), or no audio at all has come for 2 s (after
// TTSGetPros the original can report talking for good with nothing left to
// say). A timeout, with audio still coming, is written to the file.
void WaitIdle(Api& api, DWORD chan, FILE* f) {
    const DWORD t0 = GetTickCount();
    DWORD quietSince = 0;
    for (;;) {
        Sleep(10);
        TTSSTATUS st{};
        const DWORD se = api.ReadStatus(chan, &st);
        const DWORD now = GetTickCount();
        DWORD last;
        { std::lock_guard<std::mutex> lk(g_lock); last = g_lastCallTick; }
        const DWORD silent = now - (last && last - t0 < 0x80000000u ? last : t0);
        if (se == 0 && !st.Talking && silent >= 300) {
            if (!quietSince) quietSince = now;
            if (now - quietSince >= 300) return;
        } else {
            quietSince = 0;
        }
        if (silent >= 2000) return;
        if (now - t0 > 60000) {
            std::fwprintf(f, L"wait: timed out\n");
            return;
        }
    }
}

// TTSGetUnits and TTSGetPros on the phonemes and prosody TTSTTP gave, each
// parameter's position taken as its phoneme position (as for --pts), on the
// channel as the capture left it (idle). TTSGetUnits goes first: it takes the
// first utterance and leaves the rest queued, and the engine thread speaks
// them once the channel is free; the harness waits for that to end, so that
// TTSGetPros also starts from an idle channel. TTSGetPros may leave
// utterances too (when one has more positions than phonemes are left), so
// the harness waits again before the channel is closed. After a stalled
// capture the engine is still in the middle of the text: neither is called.
// TTSGetUnits gives no count: its records run from one boundary (code
// 0xE7FF) to the next. Each is written in hex but for +0x7C, a heap pointer.
// The records are the engine's positions: 204 bytes on x86; on x64 the
// pointer is 8 bytes at +0x80, after 4 bytes of padding, the rest from +0x88
// and the record 216 bytes. They are written in the x86 layout either way.
void LowLevel(Api& api, DWORD chan, const std::vector<TTSPARAM>& pars, const wchar_t* phon, const wchar_t* pros,
              bool stalled, FILE* f) {
    if (stalled) {
        std::fwprintf(f, L"getunits, getpros: not called (stalled)\n");
        return;
    }
    std::wstring ph = phon ? phon : L"", pr = pros ? pros : L"";
    std::vector<TTSPARAM> pp = pars;
    for (auto& p : pp) p.PhonIndex = p.TextIndex;

    void* units = nullptr;
    DWORD e = api.GetUnits(chan, DWORD(pp.size()), pp.data(), DWORD(ph.size()), ph.c_str(), DWORD(pr.size()),
                           pr.c_str(), &units);
    std::vector<unsigned char> records;
    if (!e && units) {
        constexpr size_t stride = sizeof(void*) == 8 ? 216 : 204, rest = sizeof(void*) == 8 ? 0x88 : 0x80;
        const size_t cap = 4 * ph.size() + 64;
        for (size_t i = 0; i < cap; ++i) {
            const unsigned char* r = static_cast<const unsigned char*>(units) + stride * i;
            records.insert(records.end(), r, r + 0x7C);
            records.insert(records.end(), 4, 0); // the pointer, not written
            records.insert(records.end(), r + rest, r + rest + 76);
            if (i > 0 && (r[2] | r[3] << 8) == 0xE7FF) break;
        }
    }
    std::fwprintf(f, L"getunits: %S\n", TtsErrorName(e));
    for (size_t i = 0; i * 204 < records.size(); ++i) {
        const unsigned char* r = records.data() + 204 * i;
        std::fwprintf(f, L"unit %zu:", i);
        for (int b = 0; b < 204; ++b) {
            if (b % 4 == 0) std::fwprintf(f, L" ");
            if (b >= 0x7C && b < 0x80) std::fwprintf(f, L"--");
            else std::fwprintf(f, L"%02x", r[b]);
        }
        std::fwprintf(f, L"\n");
    }
    WaitIdle(api, chan, f);

    long* durn = nullptr;
    WORD* pitch = nullptr;
    e = api.GetPros(chan, DWORD(pp.size()), pp.data(), DWORD(ph.size()), ph.c_str(), DWORD(pr.size()), pr.c_str(),
                    &durn, &pitch);
    std::vector<long> durns;
    std::vector<WORD> pitches;
    if (!e && durn && pitch) {
        durns.assign(durn, durn + ph.size());
        pitches.assign(pitch, pitch + ph.size());
    }
    std::fwprintf(f, L"getpros: %S\ndurn:", TtsErrorName(e));
    for (long d : durns) std::fwprintf(f, L" %ld", d);
    std::fwprintf(f, L"\npitch:");
    for (WORD p : pitches) std::fwprintf(f, L" %u", p);
    std::fwprintf(f, L"\n");
    WaitIdle(api, chan, f);
}

int Speak(Engine& eng, const Options& o, const WAVEFORMATEX& wf, const TTSVERSIONINFO& ver) {
    Api& api = eng.api;
    long langIndex = eng.LangIndex(o.lang);
    if (langIndex < 0) { std::fprintf(stderr, "language %ld not installed\n", o.lang); return 4; }
    long voiceIndex = o.voiceUid ? eng.VoiceIndex(o.voiceUid) : o.voice;
    if (voiceIndex < 0) { std::fprintf(stderr, "voice %#lx not installed\n", o.voiceUid); return 4; }

    std::vector<TTSPARAM> pars;
    if (!BuildParams(eng, o, langIndex, voiceIndex, pars)) return 4;

    // --pts: the text as TTSTTP gives it, phonemes and prosody; each
    // parameter's position, as given, is its phoneme position.
    std::vector<TTSPARAM> ptsPars;
    std::wstring ptsPhon, ptsPros;
    if (o.pts) {
        ptsPars = pars;
        wchar_t *gram = nullptr, *phon = nullptr, *pros = nullptr;
        DWORD e = api.Ttp(eng.chan, DWORD(ptsPars.size()), ptsPars.data(), DWORD(o.text.size()), o.text.c_str(),
                          &gram, &phon, &pros);
        if (e) { std::fprintf(stderr, "TTSTTP: %s\n", TtsErrorName(e)); return 5; }
        ptsPhon = phon ? phon : L"";
        ptsPros = pros ? pros : L"";
        for (auto& p : ptsPars) p.PhonIndex = p.TextIndex;
    }

    bool stalled = false;
    unsigned long long firstHash = 0;
    for (int run = 0; run < o.repeat; ++run) {
        { std::lock_guard<std::mutex> lk(g_lock); g_pcm.clear(); g_marks.clear(); g_calls = 0; g_lastCallTick = 0; }
        DWORD t0 = GetTickCount();
        DWORD e = o.pts ? api.Pts(eng.chan, DWORD(ptsPars.size()), ptsPars.data(), DWORD(ptsPhon.size()),
                                  ptsPhon.c_str(), DWORD(ptsPros.size()), ptsPros.c_str())
                        : api.Speak(eng.chan, DWORD(pars.size()), pars.data(), DWORD(o.text.size()), o.text.c_str());
        if (e) { std::fprintf(stderr, "%s: %s\n", o.pts ? "TTSPTS" : "TTSSpeak", TtsErrorName(e)); return 5; }

        // Done when the engine reports not talking and no audio has arrived
        // for a while, after it has started (talking seen or audio received).
        // Stalled when it keeps reporting talking but no audio arrives for
        // o.stallMs: the original does this, e.g. at a pitch base below about
        // 63 Hz. The audio received so far is kept.
        bool started = false;
        stalled = false;
        DWORD quietSince = 0;
        for (;;) {
            Sleep(10);
            TTSSTATUS st{};
            DWORD se = api.ReadStatus(eng.chan, &st);
            DWORD now = GetTickCount(), calls, last;
            { std::lock_guard<std::mutex> lk(g_lock); calls = g_calls; last = g_lastCallTick; }
            // TTS_FAIL: the engine thread held the channel's lock for longer than
            // the 50 ms TTSReadStatus waits for it (a slow block, a slow machine).
            // Only this poll failed; the speech goes on, so ask again.
            if (se == 15) {
                if (now - t0 > o.timeoutMs) {
                    std::fprintf(stderr, "TTSReadStatus: TTS_FAIL (channel busy until the timeout)\n");
                    return 6;
                }
                continue;
            }
            if (se) { std::fprintf(stderr, "TTSReadStatus: %s\n", TtsErrorName(se)); return 5; }
            if (st.Talking || calls) started = true;
            bool quiet = !st.Talking && (calls == 0 || now - last >= 300);
            if (started && quiet) {
                if (!quietSince) quietSince = now;
                if (now - quietSince >= 300) break;
            } else {
                quietSince = 0;
            }
            if (st.Talking && now - (calls ? last : t0) >= o.stallMs) {
                stalled = true;
                std::fprintf(stderr, "stalled: talking but no audio for %lu ms\n", o.stallMs);
                break;
            }
            if (!started && now - t0 > 10000) { std::fprintf(stderr, "speech never started\n"); return 6; }
            if (now - t0 > o.timeoutMs) {
                std::lock_guard<std::mutex> lk(g_lock);
                std::fprintf(stderr, "timed out (talking %d, %zu samples in %lu callbacks, last callback %lu ms ago)\n",
                             st.Talking, g_pcm.size(), g_calls, calls ? now - last : 0);
                return 6;
            }
        }

        std::lock_guard<std::mutex> lk(g_lock);
        unsigned long long h = Fnv1a(g_pcm);
        std::printf("run %d: %zu samples (%.3f s) in %lu callbacks, %zu marks, fnv1a %016llx%s%s\n", run + 1,
                    g_pcm.size(), g_pcm.size() / double(wf.nSamplesPerSec ? wf.nSamplesPerSec : 1), g_calls,
                    g_marks.size(), h,
                    run == 0 ? "" : (h == firstHash ? "  (same as run 1)" : "  (DIFFERS from run 1)"),
                    stalled ? "  STALLED" : "");
        if (run != 0) continue;
        firstHash = h;
        if (!WriteWav(o.out, g_pcm, wf.nSamplesPerSec)) { std::fprintf(stderr, "cannot write %ls\n", o.out.c_str()); return 7; }
        FILE* f = _wfopen((o.out + L".txt").c_str(), L"w, ccs=UTF-8");
        if (!f) { std::fprintf(stderr, "cannot write %ls.txt\n", o.out.c_str()); return 7; }
        std::vector<LONG> cur(eng.nDesc + 8);
        api.GetParams(eng.chan, cur.data());
        std::fwprintf(f, L"status: %ls\n", stalled ? L"stalled" : L"complete");
        std::fwprintf(f, L"engine: %u.%02u flags %#lx\n", ver.VerMaj, ver.VerMin, ver.flags);
        std::fwprintf(f, L"rate: %lu\nbits: %u\n", wf.nSamplesPerSec, wf.wBitsPerSample);
        if (o.realTime) std::fwprintf(f, L"open-time: real\n");
        else std::fwprintf(f, L"open-time: %lld\n", o.openTime);
        std::fwprintf(f, L"settings: %ls\n", o.userSettings ? L"user" : L"isolated");
        if (g_hybridCount >= 0) std::fwprintf(f, L"hybrid: %d functions\n", g_hybridCount);
        std::fwprintf(f, L"language: %ld (index %ld)\nvoice: %ld", o.lang, langIndex, voiceIndex);
        if (o.voiceUid) std::fwprintf(f, L" (uid %#010lx)", o.voiceUid);
        std::fwprintf(f, L"\ntext: %ls\n", Escape(o.text.data(), o.text.size()).c_str());
        if (o.pts) {
            std::fwprintf(f, L"spoken: TTSPTS\nphon: %ls\npros: %ls\nphonindex:",
                          Escape(ptsPhon.data(), ptsPhon.size()).c_str(), Escape(ptsPros.data(), ptsPros.size()).c_str());
            for (auto& p : ptsPars) std::fwprintf(f, L" %lu", p.PhonIndex);
            std::fwprintf(f, L"\n");
        }
        std::fwprintf(f, L"params:");
        for (auto& p : pars) std::fwprintf(f, L" %lu:%lu=%ld", p.TextIndex, p.ParamIndex, p.PValue);
        std::fwprintf(f, L"\nparams-after:");
        for (DWORD i = 0; i < eng.nDesc; ++i) std::fwprintf(f, L" %lu=%ld", i, cur[i]);
        std::fwprintf(f, L"\nsamples: %zu\ncallbacks: %lu\nmarks: %zu\n", g_pcm.size(), g_calls, g_marks.size());
        for (auto& m : g_marks) std::fwprintf(f, L"mark %llu %lu %lu\n", m.pos, m.type, m.value);
        std::fclose(f);
    }

    if (o.ttp) {
        // After the capture, so it cannot change the audio. Fresh copy of the
        // parameters: TTSTTP writes PhonIndex back into them.
        std::vector<TTSPARAM> tp = pars;
        wchar_t *gram = nullptr, *phon = nullptr, *pros = nullptr;
        DWORD e = api.Ttp(eng.chan, DWORD(tp.size()), tp.data(), DWORD(o.text.size()), o.text.c_str(), &gram,
                          &phon, &pros);
        FILE* f = _wfopen((o.out + L".ttp.txt").c_str(), L"w, ccs=UTF-8");
        if (!f) { std::fprintf(stderr, "cannot write %ls.ttp.txt\n", o.out.c_str()); return 7; }
        std::fwprintf(f, L"result: %S\n", TtsErrorName(e));
        if (!e) {
            std::fwprintf(f, L"gram: %ls\n", gram ? Escape(gram, wcslen(gram)).c_str() : L"");
            std::fwprintf(f, L"phon: %ls\n", phon ? Escape(phon, wcslen(phon)).c_str() : L"");
            std::fwprintf(f, L"pros: %ls\n", pros ? Escape(pros, wcslen(pros)).c_str() : L"");
            std::fwprintf(f, L"phonindex:");
            for (auto& p : tp) std::fwprintf(f, L" %lu:%lu=%lu", p.TextIndex, p.ParamIndex, p.PhonIndex);
            std::fwprintf(f, L"\n");
            LowLevel(api, eng.chan, pars, phon, pros, stalled, f);
        }
        std::fclose(f);
        std::printf("ttp: %s\n", TtsErrorName(e));
    }
    return stalled ? 8 : 0;
}

// --ttp-lines: each line of the text as phonemes and prosody, unspoken.
int TtpLines(Engine& eng, const Options& o) {
    Api& api = eng.api;
    long langIndex = eng.LangIndex(o.lang);
    if (langIndex < 0) { std::fprintf(stderr, "language %ld not installed\n", o.lang); return 4; }
    long voiceIndex = o.voiceUid ? eng.VoiceIndex(o.voiceUid) : o.voice;
    if (voiceIndex < 0) { std::fprintf(stderr, "voice %#lx not installed\n", o.voiceUid); return 4; }
    std::vector<TTSPARAM> pars;
    if (!BuildParams(eng, o, langIndex, voiceIndex, pars)) return 4;
    FILE* f = _wfopen(o.out.c_str(), L"w, ccs=UTF-8");
    if (!f) { std::fprintf(stderr, "cannot write %ls\n", o.out.c_str()); return 7; }
    size_t lines = 0;
    for (size_t at = 0; at < o.text.size();) {
        size_t end = o.text.find_first_of(L"\r\n", at);
        if (end == std::wstring::npos) end = o.text.size();
        const std::wstring line = o.text.substr(at, end - at);
        at = end + (o.text.compare(end, 2, L"\r\n") == 0 ? 2 : 1);
        std::vector<TTSPARAM> tp = pars;
        wchar_t *gram = nullptr, *phon = nullptr, *pros = nullptr;
        DWORD e = line.empty() ? 0 : api.Ttp(eng.chan, DWORD(tp.size()), tp.data(), DWORD(line.size()), line.c_str(),
                                             &gram, &phon, &pros);
        if (e) { std::fprintf(stderr, "TTSTTP: %s\n", TtsErrorName(e)); std::fclose(f); return 5; }
        const std::wstring ph = phon ? phon : L"", pr = pros ? pros : L"";
        std::fwprintf(f, L"%ls\t%ls\t%ls", gram ? Escape(gram, wcslen(gram)).c_str() : L"",
                      Escape(ph.data(), ph.size()).c_str(), Escape(pr.data(), pr.size()).c_str());
        long* durn = nullptr;
        WORD* pitch = nullptr;
        if (o.ttp && !ph.empty() && !pr.empty()) {
            WaitIdle(api, eng.chan, stderr);
            e = api.GetPros(eng.chan, DWORD(pars.size()), pars.data(), DWORD(ph.size()), ph.c_str(), DWORD(pr.size()),
                            pr.c_str(), &durn, &pitch);
        }
        const size_t n = !e && durn && pitch ? ph.size() : 0;
        for (size_t i = 0; i < n; ++i) std::fwprintf(f, i ? L" %ld" : L"\t%ld", durn[i]);
        for (size_t i = 0; i < n; ++i) std::fwprintf(f, i ? L" %u" : L"\t%u", pitch[i]);
        std::fwprintf(f, L"\n");
        ++lines;
    }
    std::fclose(f);
    std::printf("%zu lines\n", lines);
    return 0;
}

// --play: the text through the internal audio device, with what
// TTSReadStatus reports as it plays.
int Play(Engine& eng, const Options& o, const WAVEFORMATEX& wf) {
    Api& api = eng.api;
    long langIndex = eng.LangIndex(o.lang);
    if (langIndex < 0) { std::fprintf(stderr, "language %ld not installed\n", o.lang); return 4; }
    long voiceIndex = o.voiceUid ? eng.VoiceIndex(o.voiceUid) : o.voice;
    if (voiceIndex < 0) { std::fprintf(stderr, "voice %#lx not installed\n", o.voiceUid); return 4; }
    std::vector<TTSPARAM> pars;
    if (!BuildParams(eng, o, langIndex, voiceIndex, pars)) return 4;
    std::printf("rate %lu Hz\n", wf.nSamplesPerSec);

    LARGE_INTEGER freq, t0, now;
    QueryPerformanceFrequency(&freq);
    auto ms = [&]() {
        QueryPerformanceCounter(&now);
        return double(now.QuadPart - t0.QuadPart) * 1000.0 / double(freq.QuadPart);
    };
    QueryPerformanceCounter(&t0);
    DWORD e = api.Speak(eng.chan, DWORD(pars.size()), pars.data(), DWORD(o.text.size()), o.text.c_str());
    if (e) { std::fprintf(stderr, "TTSSpeak: %s\n", TtsErrorName(e)); return 5; }

    bool talking = false, started = false, muted = false;
    DWORD lastMark = 0xFFFFFFFFu, lastError = 0;
    double quietSince = -1.0, startedAt = 0.0, stoppedAt = 0.0;
    for (;;) {
        Sleep(5);
        TTSSTATUS st{};
        DWORD se = api.ReadStatus(eng.chan, &st);
        double t = ms();
        if (se != lastError) {
            std::printf("%8.1f ms  TTSReadStatus: %s\n", t, TtsErrorName(se));
            lastError = se;
        }
        if (t > o.timeoutMs) { std::fprintf(stderr, "timed out (talking %d)\n", int(talking)); return 6; }
        if (se == 15) continue;  // the channel was busy for 50 ms: ask again
        if (se) return 5;
        if (bool(st.Talking) != talking) {
            talking = st.Talking != 0;
            std::printf("%8.1f ms  talking %s\n", t, talking ? "on" : "off");
            if (talking && !started) { started = true; startedAt = t; }
            if (!talking) stoppedAt = t;
        }
        if (st.LastMark != lastMark) {
            if (lastMark != 0xFFFFFFFFu || st.LastMark) std::printf("%8.1f ms  mark %lu\n", t, st.LastMark);
            lastMark = st.LastMark;
        }
        if (o.stopAfterMs && !muted && t >= o.stopAfterMs) {
            DWORD me = api.Mute(eng.chan);
            std::printf("%8.1f ms  TTSMute: %s\n", ms(), TtsErrorName(me));
            muted = true;
        }
        if (started && !talking) {
            if (quietSince < 0) quietSince = t;
            if (t - quietSince >= 300) break;
        } else {
            quietSince = -1.0;
        }
        if (!started && t > 10000) { std::fprintf(stderr, "speech never started\n"); return 6; }
    }
    std::printf("talked for %.1f ms, from %.1f ms after TTSSpeak\n", stoppedAt - startedAt, startedAt);
    return 0;
}

int Run(const Options& o) {
    Engine eng;
    Api& api = eng.api;
    if (!LoadApi(o.dll.c_str(), api)) return 2;

    int hybridCount = -1;
    if (!o.hybrid.empty()) {
        HMODULE h = LoadLibraryW(o.hybrid.c_str());
        auto install = h ? reinterpret_cast<int(__cdecl*)(HMODULE)>(GetProcAddress(h, "oo_hybrid_install")) : nullptr;
        if (!install) { std::fprintf(stderr, "cannot load %ls\n", o.hybrid.c_str()); return 2; }
        hybridCount = install(api.dll);
        if (hybridCount < 0) { std::fprintf(stderr, "oo_hybrid_install failed\n"); return 2; }
        std::printf("hybrid: %d decompiled functions patched in\n", hybridCount);
    }
    g_hybridCount = hybridCount;

    // Must be in place before TTSStartUp: the engine thread looks up the
    // settings folder as it starts.
    if (!o.userSettings) {
        if (!PatchImport(api.dll, "SHELL32.dll", "SHGetFolderPathW",
                         reinterpret_cast<void*>(&RedirectedSHGetFolderPathW),
                         reinterpret_cast<void**>(&g_realSHGetFolderPathW))) {
            std::fprintf(stderr, "cannot redirect SHGetFolderPathW; use --user-settings\n");
            return 3;
        }
        g_appDataOverride = o.settingsDir;
        if (g_appDataOverride.empty()) {
            wchar_t tmp[MAX_PATH];
            GetTempPathW(MAX_PATH, tmp);
            g_appDataOverride = std::wstring(tmp) + L"orpheus_harness_" + std::to_wstring(GetCurrentProcessId()) +
                                L"_" + std::to_wstring(GetTickCount());
        }
        std::error_code ec;
        std::filesystem::create_directories(g_appDataOverride, ec);
        if (ec) { std::fprintf(stderr, "cannot create %ls\n", g_appDataOverride.c_str()); return 3; }
        // OpenOrpheus.dll's settings key; the original does not import it the same way, and never opens it
        if (!PatchImport(api.dll, "ADVAPI32.dll", "RegOpenKeyExW", reinterpret_cast<void*>(&RedirectedRegOpenKeyExW),
                         reinterpret_cast<void**>(&g_realRegOpenKeyExW)) &&
            !g_regValues.empty()) {
            std::fprintf(stderr, "cannot redirect RegOpenKeyExW for --reg\n");
            return 3;
        }
    }

    DWORD e = api.StartUp();
    if (e) { std::fprintf(stderr, "TTSStartUp: %s\n", TtsErrorName(e)); return 3; }

    TTSVERSIONINFO ver{};
    e = api.Version(&ver);
    std::printf("engine version %u.%02u flags %#lx (%s)\n", ver.VerMaj, ver.VerMin, ver.flags, TtsErrorName(e));

    if (!o.realTime) {
        unsigned long long ft = (unsigned long long)(o.openTime + 11644473600LL) * 10000000ULL;
        g_fixedTime.dwLowDateTime = DWORD(ft);
        g_fixedTime.dwHighDateTime = DWORD(ft >> 32);
        if (!PatchImport(api.dll, "KERNEL32.dll", "GetSystemTimeAsFileTime",
                         reinterpret_cast<void*>(&FixedGetSystemTimeAsFileTime),
                         reinterpret_cast<void**>(&g_realGetSystemTimeAsFileTime))) {
            std::fprintf(stderr, "cannot redirect GetSystemTimeAsFileTime; use --real-time\n");
            api.CloseDown();
            return 3;
        }
    }

    g_fixTime = !o.realTime;
    e = o.play ? api.Open(&eng.chan, AUDMETHOD_INTERNAL, nullptr) : api.Open(&eng.chan, AUDMETHOD_CALLBACK, AudioCallback);
    g_fixTime = false;
    if (e) { std::fprintf(stderr, "TTSOpen: %s\n", TtsErrorName(e)); api.CloseDown(); return 3; }

    WAVEFORMATEX wf{};
    api.GetWaveFormat(eng.chan, &wf);
    api.GetLangs(&eng.nLangs, &eng.langs);
    api.DescParams(eng.chan, &eng.nDesc, &eng.desc);

    int rc = 0;
    if (o.list) List(eng, wf);
    else rc = o.ttpLines ? TtpLines(eng, o) : o.play ? Play(eng, o, wf) : Speak(eng, o, wf, ver);

    api.Close(eng.chan);
    api.CloseDown();
    HiveEnd();
    if (!o.hybrid.empty()) {
        auto stats = reinterpret_cast<void(__cdecl*)(char*, int)>(
            GetProcAddress(GetModuleHandleW(o.hybrid.c_str()), "oo_hybrid_stats"));
        if (stats) {
            static char buf[65536];  // every patch and coverage mark, by name
            stats(buf, sizeof buf);
            std::printf("hybrid calls: %s\n", buf);
        }
    }
    if (!o.userSettings && o.settingsDir.empty()) {
        if (o.keepSettings) {
            std::printf("settings folder kept: %ls\n", g_appDataOverride.c_str());
        } else {
            std::error_code ec;
            std::filesystem::remove_all(g_appDataOverride, ec);
        }
    }
    return rc;
}

// A crash (the engine's own, say) is reported with where it happened, as an
// offset in its module, before the process ends as it would have.
LONG WINAPI ReportCrash(EXCEPTION_POINTERS* x) {
    const char* at = static_cast<const char*>(x->ExceptionRecord->ExceptionAddress);
    HMODULE m = nullptr;
    wchar_t name[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(at), &m))
        GetModuleFileNameW(m, name, MAX_PATH);
    const wchar_t* base = std::wcsrchr(name, L'\\');
    std::fprintf(stderr, "crash %08lx in %ls at +%#lx\n", x->ExceptionRecord->ExceptionCode, base ? base + 1 : name,
                 static_cast<unsigned long>(m ? at - reinterpret_cast<const char*>(m) : 0));
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetUnhandledExceptionFilter(ReportCrash);
    Options o;
    if (!ParseArgs(argc, argv, o)) { Usage(); return 1; }
    return Run(o);
}
