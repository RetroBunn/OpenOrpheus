/*
 * orpheus.cpp - OpenOrpheus.dll for the SAPI server: loaded once per process
 * from the server's folder, never unloaded, and its channels' audio handed
 * from the engine's thread to the thread SAPI speaks on.
 */
#include "orpheus.h"

namespace oosapi {

namespace {

typedef DWORD(WINAPI *AudioFn)(DWORD, short *, DWORD, AuCtl *, DWORD);

struct Api {
    HMODULE dll = nullptr;
    INT32(WINAPI *open)(UINT32 *, INT32, AudioFn) = nullptr;
    INT32(WINAPI *close)(UINT32) = nullptr;
    INT32(WINAPI *mute)(UINT32) = nullptr;
    INT32(WINAPI *append)(UINT32, UINT32, TtsParam *, UINT32, const WCHAR *) = nullptr;
    INT32(WINAPI *speak_append)(UINT32) = nullptr;
    INT32(WINAPI *read_status)(UINT32, INT32 *) = nullptr;
    INT32(WINAPI *wave_format)(UINT32, WaveFormat *) = nullptr;
    INT32(WINAPI *langs)(INT32 *, LangInfo **) = nullptr;
    INT32(WINAPI *get_voices)(UINT32, INT32, INT32 *, VoiceInfo **) = nullptr;
};

HMODULE g_self;
Api g_api;
std::once_flag g_once;
bool g_loaded;


/* The engine's channels' objects, by number, for the callback. */
std::mutex g_table_lock;
Channel *g_table[32];

template <typename F> bool bind(F &f, const char *name)
{
    f = reinterpret_cast<F>(GetProcAddress(g_api.dll, name));
    return f != nullptr;
}

void load()
{
    std::wstring path = module_folder() + L"\\OpenOrpheus.dll";
    /* LOAD_WITH_ALTERED_SEARCH_PATH: anything the engine needs is looked for beside it */
    g_api.dll = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!g_api.dll) return;
    g_loaded = bind(g_api.open, "TTSOpen") && bind(g_api.close, "TTSClose") && bind(g_api.mute, "TTSMute") &&
               bind(g_api.append, "TTSAppend") && bind(g_api.speak_append, "TTSSpeakAppend") &&
               bind(g_api.read_status, "TTSReadStatus") && bind(g_api.wave_format, "TTSGetWaveFormat") &&
               bind(g_api.langs, "TTSGetLangs") && bind(g_api.get_voices, "TTSGetVoices");
}

/* A call that may find the channel's lock held: tried again, as the NVDA driver does. */
template <typename F> INT32 retry(F f)
{
    INT32 r = ERR_BUSY;
    for (int k = 0; k < 40 && r == ERR_BUSY; ++k) r = f();
    return r;
}

} // namespace

void set_module(HMODULE h) { g_self = h; }

bool engine_loaded_already() { return g_api.dll != nullptr; }

std::wstring module_folder()
{
    WCHAR path[MAX_PATH];
    DWORD n = GetModuleFileNameW(g_self, path, MAX_PATH);
    if (!n || n == MAX_PATH) return L".";
    std::wstring s(path, n);
    size_t slash = s.find_last_of(L'\\');
    return slash == std::wstring::npos ? s : s.substr(0, slash);
}

std::wstring data_folder()
{
    std::wstring here = module_folder();
    DWORD a = GetFileAttributesW((here + L"\\Language").c_str());
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return here;
    size_t slash = here.find_last_of(L'\\');
    if (slash != std::wstring::npos) {
        std::wstring up = here.substr(0, slash);
        a = GetFileAttributesW((up + L"\\Language").c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return up;
    }
    return here;
}

bool engine_loaded()
{
    std::call_once(g_once, load);
    return g_loaded;
}

Channel::Channel() {}

Channel::~Channel()
{
    if (is_open()) {
        {
            std::lock_guard<std::mutex> g(lock_);
            dropping_ = true;
        }
        g_api.close(number_);
        std::lock_guard<std::mutex> t(g_table_lock);
        if (number_ < 32 && g_table[number_] == this) g_table[number_] = nullptr;
    }
}

int Channel::open()
{
    if (is_open()) return 0;
    if (!engine_loaded()) return -1;
    UINT32 n = 0;
    INT32 r;
    {
        /* the engine calls back only once speech is queued, after the table has the channel */
        std::lock_guard<std::mutex> t(g_table_lock);
        r = g_api.open(&n, METHOD_CALLBACK, &Channel::on_audio);
        if (r) return r;
        if (n < 32) g_table[n] = this;
    }
    number_ = n;
    WaveFormat f = {};
    if (g_api.wave_format(number_, &f) == 0 && f.rate) rate_ = f.rate;
    limit = rate_; /* a second */
    return 0;
}

std::vector<Voice> Channel::voices()
{
    std::vector<Voice> out;
    if (!is_open()) return out;
    INT32 nl = 0;
    LangInfo *langs = nullptr;
    if (g_api.langs(&nl, &langs) || !langs) return out;
    std::vector<LangInfo> copy(langs, langs + nl);
    for (int li = 0; li < nl; ++li) {
        INT32 nv = 0;
        VoiceInfo *v = nullptr;
        if (retry([&] { return g_api.get_voices(number_, copy[li].id, &nv, &v); }) || !v) continue;
        for (int vi = 0; vi < nv; ++vi) {
            Voice x;
            x.languageIndex = li;
            x.languageId = copy[li].id;
            x.languageName.assign(copy[li].name, wcsnlen(copy[li].name, 64));
            x.index = vi;
            x.name.assign(v[vi].name, wcsnlen(v[vi].name, 64));
            x.uid = v[vi].uid;
            x.pitch = v[vi].pitch;
            x.prosodyScale = v[vi].prosodyScale;
            x.gender = v[vi].gender;
            out.push_back(x);
        }
    }
    return out;
}

int Channel::speak(const std::wstring &text, const std::vector<TtsParam> &params)
{
    if (!is_open()) return -1;
    {
        std::lock_guard<std::mutex> g(lock_);
        dropping_ = false;
    }
    std::vector<TtsParam> p(params);
    if (p.empty()) p.push_back(TtsParam{0, 0, P_VOLUME, 100});
    std::wstring t(text);
    t.push_back(0);
    INT32 r = retry([&] { return g_api.append(number_, (UINT32)p.size(), p.data(), (UINT32)text.size(), t.c_str()); });
    if (r) return r;
    return retry([&] { return g_api.speak_append(number_); });
}

void Channel::mute()
{
    if (!is_open()) return;
    {
        std::lock_guard<std::mutex> g(lock_);
        dropping_ = true;
        queue_.clear();
        queued_ = 0;
    }
    ready_.notify_all();
    g_api.mute(number_);
}

int Channel::talking()
{
    if (!is_open()) return 0;
    INT32 status[2] = {0, 0};
    INT32 r = g_api.read_status(number_, status);
    if (r == ERR_BUSY) return -1;
    if (r) return 0;
    return status[0] ? 1 : 0;
}

bool Channel::next(Block &b, DWORD ms)
{
    std::unique_lock<std::mutex> g(lock_);
    if (queue_.empty()) ready_.wait_for(g, std::chrono::milliseconds(ms));
    if (queue_.empty()) return false;
    b = std::move(queue_.front());
    queue_.pop_front();
    queued_ -= b.pcm.size();
    return true;
}

void Channel::clear()
{
    std::lock_guard<std::mutex> g(lock_);
    queue_.clear();
    queued_ = 0;
}

DWORD WINAPI Channel::on_audio(DWORD channel, short *pcm, DWORD samples, AuCtl *ctl, DWORD nctl)
{
    Channel *c = nullptr;
    {
        std::lock_guard<std::mutex> t(g_table_lock);
        if (channel < 32) c = g_table[channel];
    }
    return c ? c->audio(pcm, samples, ctl, nctl) : 0;
}

/* On the engine's thread: the block copied to the queue, or refused (1) while the
 * queue holds more than its limit, and offered again a tick later. */
DWORD Channel::audio(short *pcm, DWORD samples, AuCtl *ctl, DWORD nctl)
{
    std::lock_guard<std::mutex> g(lock_);
    if (dropping_) return 0;
    if (queued_ > limit) return 1;
    Block b;
    if (samples && pcm) b.pcm.assign(pcm, pcm + samples);
    for (DWORD i = 0; i < nctl && ctl; ++i)
        if (ctl[i].type == MARK_INDEX) {
            int at = ctl[i].pos < 0 ? 0 : ctl[i].pos > (int)samples ? (int)samples : ctl[i].pos;
            b.marks.push_back({at, (UINT32)ctl[i].value});
        }
    queued_ += b.pcm.size();
    queue_.push_back(std::move(b));
    ready_.notify_all();
    return 0;
}

} // namespace oosapi
