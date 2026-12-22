/*
 * register.cpp - what DllRegisterServer writes: the two classes, and a token
 * for each voice the engine has in the languages chosen in the installer
 * (chosen_languages), in the registry view of the DLL's own width (the 32-bit
 * DLL's land in Wow6432Node, as SAPI's 32-bit runtime reads them).
 *
 * Registering first takes out every token whose CLSID is this server's, so a
 * voice that is gone (a custom voice deleted, a language left out) leaves
 * nothing behind; Meridian One's tokens, and every other vendor's, are left as
 * they are. DllUnregisterServer takes out the same tokens and the classes.
 */
#include <windows.h>
#include <olectl.h>

#include <algorithm>
#include <string>
#include <vector>

#include "oosapi.h"
#include "orpheus.h"

namespace oosapi {

namespace {

const wchar_t *const TOKENS = L"SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens";

struct Root {
    HKEY hive = HKEY_LOCAL_MACHINE;
    std::wstring prefix; /* below the hive, for the tests */
    std::wstring at(const std::wstring &path) const { return prefix.empty() ? path : prefix + L"\\" + path; }
};

Root root()
{
    Root r;
    WCHAR test[512];
    DWORD n = GetEnvironmentVariableW(L"OPENORPHEUS_SAPI_TEST_ROOT", test, 512);
    if (n && n < 512) {
        r.hive = HKEY_CURRENT_USER;
        r.prefix = test;
    }
    return r;
}

std::wstring guid_string(const GUID &g)
{
    WCHAR s[64];
    StringFromGUID2(g, s, 64);
    return s;
}

bool set_string(HKEY key, const wchar_t *name, const std::wstring &value)
{
    return RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)value.c_str(), (DWORD)((value.size() + 1) * 2)) ==
           ERROR_SUCCESS;
}

/* A key made (or opened), with its default value and named values set. */
bool write_key(const Root &r, const std::wstring &path, const std::vector<std::pair<const wchar_t *, std::wstring>> &values)
{
    HKEY k;
    if (RegCreateKeyExW(r.hive, r.at(path).c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr)) return false;
    bool ok = true;
    for (auto &v : values) ok = set_string(k, v.first, v.second) && ok;
    RegCloseKey(k);
    return ok;
}

std::wstring module_path()
{
    std::wstring folder = module_folder();
    WCHAR path[MAX_PATH];
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)&register_server, &self);
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(path, n) : folder + L"\\OpenOrpheusSAPI5.dll";
}

/* Every token whose CLSID is this server's, taken out. */
void remove_tokens(const Root &r)
{
    HKEY tokens;
    if (RegOpenKeyExW(r.hive, r.at(TOKENS).c_str(), 0, KEY_READ | KEY_WRITE, &tokens)) return;
    const std::wstring ours = guid_string(CLSID_OpenOrpheusEngine);
    std::vector<std::wstring> gone;
    for (DWORD i = 0;; ++i) {
        WCHAR name[256];
        DWORD len = 256;
        if (RegEnumKeyExW(tokens, i, name, &len, nullptr, nullptr, nullptr, nullptr)) break;
        WCHAR clsid[64];
        DWORD size = sizeof clsid, type = 0;
        if (!RegGetValueW(tokens, name, L"CLSID", RRF_RT_REG_SZ, &type, clsid, &size) && !_wcsicmp(clsid, ours.c_str()))
            gone.push_back(name);
    }
    for (auto &g : gone) RegDeleteTreeW(tokens, g.c_str());
    RegCloseKey(tokens);
}

/* The languages whose voices to register, as the installer was told them:
 * their codes separated by spaces, "00001 00091", in Languages under
 * SOFTWARE\OpenOrpheus. Both widths read it from the 64-bit view, so the two
 * servers register the same languages from the one value. False when there is
 * none, and every language is registered, as by a bare regsvr32. The way
 * OpenTV's installer does it, by Aksel Cristoffersen. */
bool chosen_languages(const Root &r, std::vector<int> &codes)
{
    HKEY k;
    if (RegOpenKeyExW(r.hive, r.at(L"SOFTWARE\\OpenOrpheus").c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &k)) return false;
    WCHAR list[512];
    DWORD size = sizeof list;
    const bool there = !RegGetValueW(k, nullptr, L"Languages", RRF_RT_REG_SZ, nullptr, list, &size);
    RegCloseKey(k);
    if (!there) return false;
    for (const WCHAR *p = list; *p;) {
        WCHAR *end;
        const long code = wcstol(p, &end, 10);
        if (end == p) ++p; /* a space, or no code */
        else codes.push_back((int)code), p = end;
    }
    return true;
}

/* The LANGID a voice's token gives, and its primary language after it, as
 * Meridian One's tokens give theirs ("409;9"). */
std::wstring language_attribute(int language)
{
    struct L {
        int id;
        const wchar_t *langid;
    };
    static const L table[] = {
        {1, L"409;9"},          {30, L"408;8"},     {31, L"413;13"},    {33, L"40C;C"},    {34, L"C0A;40A;A"},
        {36, L"40E;E"},         {38, L"41A;1A"},    {39, L"410;10"},    {40, L"418;18"},   {42, L"405;5"},
        {44, L"809;9"},         {45, L"406;6"},     {46, L"41D;1D"},    {47, L"414;14"},   {48, L"415;15"},
        {49, L"407;7"},         {52, L"580A;80A;A"}, {55, L"416;16"},   {60, L"43E;3E"},   {86, L"804;4"},
        {91, L"439;39"},        {351, L"816;16"},   {358, L"40B;B"},    {370, L"427;27"},  {10044, L"452;52"},
        {10086, L"C04;4"},
    };
    for (const L &l : table)
        if (l.id == language) return l.langid;
    return L"409";
}

/* The voice's name in SAPI's lists, "OpenOrpheus Brad (US English)": the
 * engine's names, but for its "U S English" and "U K English". */
std::wstring voice_name(const Voice &v)
{
    std::wstring lang = v.languageName;
    if (lang == L"U S English") lang = L"US English";
    if (lang == L"U K English") lang = L"UK English";
    return VOICE_NAME_PREFIX + v.name + L" (" + lang + L")";
}

} // namespace

HRESULT register_server(bool add)
{
    const Root r = root();
    const std::wstring engine = guid_string(CLSID_OpenOrpheusEngine), ui = guid_string(CLSID_OpenOrpheusEngineUI);
    remove_tokens(r);
    if (!add) {
        RegDeleteTreeW(r.hive, r.at(L"SOFTWARE\\Classes\\CLSID\\" + engine).c_str());
        RegDeleteTreeW(r.hive, r.at(L"SOFTWARE\\Classes\\CLSID\\" + ui).c_str());
        return S_OK;
    }
    const std::wstring dll = module_path();
    for (auto &c : {std::make_pair(engine, std::wstring(L"OpenOrpheus speech engine")),
                    std::make_pair(ui, std::wstring(L"OpenOrpheus speech engine settings"))}) {
        if (!write_key(r, L"SOFTWARE\\Classes\\CLSID\\" + c.first, {{nullptr, c.second}}) ||
            !write_key(r, L"SOFTWARE\\Classes\\CLSID\\" + c.first + L"\\InprocServer32",
                       {{nullptr, dll}, {L"ThreadingModel", L"Both"}}))
            return SELFREG_E_CLASS;
    }
    if (!engine_loaded()) return SELFREG_E_CLASS;
    std::vector<Voice> voices;
    {
        Channel c;
        if (c.open()) return SELFREG_E_CLASS;
        voices = c.voices();
    }
    std::vector<int> codes;
    if (chosen_languages(r, codes)) {
        voices.erase(std::remove_if(voices.begin(), voices.end(),
                                    [&](const Voice &v) {
                                        return std::find(codes.begin(), codes.end(), v.languageId) == codes.end();
                                    }),
                     voices.end());
    }
    if (voices.empty()) return SELFREG_E_CLASS;
    for (const Voice &v : voices) {
        WCHAR id[16];
        wsprintfW(id, L"%08x", v.uid);
        const std::wstring key = std::wstring(TOKENS) + L"\\" + TOKEN_PREFIX + id, name = voice_name(v);
        if (!write_key(r, key, {{nullptr, name}, {L"409", name}, {L"CLSID", engine}, {TOKEN_VOICE_VALUE, id}}) ||
            !write_key(r, key + L"\\Attributes",
                       {{L"Name", name},
                        {L"Vendor", TOKEN_VENDOR},
                        {L"Gender", v.gender == 1 ? L"Female" : L"Male"},
                        {L"Age", L"Adult"},
                        {L"Language", language_attribute(v.languageId)}}) ||
            !write_key(r, key + L"\\UI\\EngineProperties", {{L"CLSID", ui}}))
            return SELFREG_E_CLASS;
    }
    return S_OK;
}

} // namespace oosapi
