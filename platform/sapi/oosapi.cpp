/*
 * oosapi.cpp - OpenOrpheus as a SAPI 5 voice: the COM in-process server
 * OpenOrpheusSAPI5.dll, built 32-bit and 64-bit (docs/sapi.md).
 *
 * Its interface is Panthera Speech's SAPI adapter, by Tamas Geczy
 * (https://github.com/tgeczy/panthera-speech, sapi/panthera_sapi.cpp, MIT; its
 * notice is in NOTICE beside this file): the fragments regrouped into runs, one
 * per state of the application's markup; bookmarks answered where they fall,
 * and even when there is nothing to say; JAWS's bookmark between every word,
 * whose text is a name and not words; silences; sentence skips; what SAPI does
 * not take of a block offered again; the volume as a share of the
 * application's; a short tail of silence for hosts that stop the device as
 * Speak returns; no exception out of a COM method; one voice speaking at a time.
 * Panthera's adapter talks to an emulated engine over a pipe; this one calls
 * OpenOrpheus.dll beside it (orpheus.cpp), whose index marks place the
 * bookmarks, words and sentences at the sample they fall on.
 *
 * Nothing here is Meridian One's: its own SAPI 5 server (OrpPlusSapi5.dll) has
 * other class ids, file names and token names, so both can be installed.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <sapi.h>
#include <sapiddk.h>
#include <sperror.h>
#include <olectl.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <string>
#include <vector>

#include "oosapi.h"
#include "orpheus.h"

using namespace oosapi;

namespace {

long g_objects;
/* One voice speaks at a time in a process: the engine's unit search is one
 * for the whole engine (CLAUDE.md), as Panthera's host is one for all voices. */
HANDLE g_turn;

const GUID WaveFormatExId = {0xc31adbae, 0x527f, 0x4ff5, {0xa2, 0x30, 0xf6, 0x2b, 0xb6, 0x1f, 0xf7, 0x0c}};

std::wstring token_string(ISpObjectToken *t, const wchar_t *name)
{
    wchar_t *v = nullptr;
    std::wstring r;
    if (t && SUCCEEDED(t->GetStringValue(name, &v)) && v) {
        r = v;
        CoTaskMemFree(v);
    }
    return r;
}

/* The engine's pitch for a voice moved adj steps of SAPI's -10..+10: five steps
 * of the NVDA driver's pitch setting each (0-100 for 50-500 Hz in even ratios),
 * so the ends are about three times the voice's pitch either way; at 0, the
 * voice's own, exactly. */
int pitch_hz(const Voice &v, long adj)
{
    if (adj < -10) adj = -10;
    if (adj > 10) adj = 10;
    int own = v.pitch < 50 ? 50 : v.pitch > 500 ? 500 : v.pitch;
    if (!adj) return own;
    double home = std::round(100.0 * std::log10(own / 50.0));
    double p = home + 5.0 * adj;
    p = p < 0 ? 0 : p > 100 ? 100 : p;
    return (int)std::lround(50.0 * std::pow(10.0, p / 100.0));
}

/* The engine's speed for SAPI's rate, -10..+10, as the NVDA driver's rate
 * slider: a quarter of the normal speed at -10, ten times it at +10. */
int speed(long rate)
{
    if (rate < -10) rate = -10;
    if (rate > 10) rate = 10;
    double s = rate <= 0 ? 100.0 * std::pow(4.0, rate / 10.0) : 100.0 * std::pow(10.0, rate / 10.0);
    int v = (int)std::lround(s);
    return v < 10 ? 10 : v > 1000 ? 1000 : v;
}

/* What an index mark stands for. */
enum Act { ACT_BOOKMARK, ACT_WORD, ACT_SENTENCE, ACT_END };
struct Action {
    Act act;
    size_t mark;       /* the bookmark's number in its run */
    ULONG src, len;    /* a word or sentence: where in the application's text, how long */
    size_t sentence;   /* a sentence: its number in the call */
};

/* The first index mark's value; the engine's own marks are the application's
 * business, and NVDA's driver used the same range. */
const UINT32 FIRST_TOKEN = 0x10000;

class Engine : public ISpTTSEngine, public ISpObjectWithToken {
    LONG refs_ = 1;
    ISpObjectToken *token_ = nullptr;
    Channel channel_;
    Voice voice_;

public:
    Engine() { InterlockedIncrement(&g_objects); }
    ~Engine()
    {
        if (token_) token_->Release();
        InterlockedDecrement(&g_objects);
    }
    STDMETHODIMP QueryInterface(REFIID i, void **p) override
    {
        if (!p) return E_POINTER;
        *p = nullptr;
        if (i == IID_IUnknown || i == IID_ISpTTSEngine)
            *p = static_cast<ISpTTSEngine *>(this);
        else if (i == IID_ISpObjectWithToken)
            *p = static_cast<ISpObjectWithToken *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG n = InterlockedDecrement(&refs_);
        if (!n) delete this;
        return n;
    }

    /* The token names its voice by uid. A voice that cannot speak fails here,
     * not later in silence: a screen reader told "no" falls back to a voice
     * that can (Panthera's lesson). */
    STDMETHODIMP SetObjectToken(ISpObjectToken *t) override
    {
        if (!t) return E_INVALIDARG;
        if (token_) return SPERR_ALREADY_INITIALIZED;
        try {
            std::wstring id = token_string(t, TOKEN_VOICE_VALUE);
            UINT32 uid = (UINT32)wcstoul(id.c_str(), nullptr, 16);
            if (!engine_loaded()) return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
            if (channel_.open()) return E_FAIL;
            bool found = false;
            for (const Voice &v : channel_.voices())
                if (v.uid == uid) {
                    voice_ = v;
                    found = true;
                    break;
                }
            if (!found) return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
            token_ = t;
            t->AddRef();
            return S_OK;
        } catch (...) {
            return E_FAIL;
        }
    }
    STDMETHODIMP GetObjectToken(ISpObjectToken **t) override
    {
        if (!t) return E_POINTER;
        *t = token_;
        if (token_) token_->AddRef();
        return token_ ? S_OK : S_FALSE;
    }

    STDMETHODIMP GetOutputFormat(const GUID *, const WAVEFORMATEX *, GUID *id, WAVEFORMATEX **wf) override
    {
        if (!id || !wf) return E_POINTER;
        *id = WaveFormatExId;
        UINT32 rate = channel_.is_open() ? channel_.rate() : 22050;
        WAVEFORMATEX f = {WAVE_FORMAT_PCM, 1, rate, rate * 2, 2, 16, 0};
        *wf = (WAVEFORMATEX *)CoTaskMemAlloc(sizeof f);
        if (!*wf) return E_OUTOFMEMORY;
        **wf = f;
        return S_OK;
    }

    STDMETHODIMP Speak(DWORD flags, REFGUID, const WAVEFORMATEX *, const SPVTEXTFRAG *frags,
                       ISpTTSEngineSite *site) override
    {
        /* A COM method lets no exception out: SAPI has no handler for one and its
         * application dies of it (Panthera's lesson). */
        try {
            return speak(flags, frags, site);
        } catch (...) {
            channel_.mute();
            return E_FAIL;
        }
    }

private:
    struct Mark {
        std::wstring name;
        size_t pos; /* in the run's text; npos: after a silence */
    };
    /* The longest stretch of fragments in one state: the application's rate,
     * pitch and volume, and whether it is spelled; or a silence. */
    struct Run {
        long rateAdj = 0, pitchAdj = 0;
        USHORT volume = 100;
        bool spell = false;
        ULONG silenceMs = 0;
        std::wstring text;
        std::vector<ULONG> src; /* each character's offset in the application's text */
        std::vector<Mark> marks;
        std::vector<size_t> starts; /* where its sentences start */
        size_t firstSentence = 0;
        bool same(const SPVSTATE &s, bool sp) const
        {
            return !silenceMs && spell == sp && rateAdj == s.RateAdj && pitchAdj == s.PitchAdj.MiddleAdj &&
                   volume == s.Volume;
        }
    };

    HRESULT speak(DWORD, const SPVTEXTFRAG *frags, ISpTTSEngineSite *site)
    {
        if (!token_ || !site) return E_UNEXPECTED;
        std::vector<Run> runs;
        std::vector<Mark> pending;
        int cur = -1;
        auto open_run = [&](const SPVSTATE &s, bool sp, ULONG silence) {
            Run r;
            r.rateAdj = s.RateAdj;
            r.pitchAdj = s.PitchAdj.MiddleAdj;
            r.volume = (USHORT)(s.Volume > 100 ? 100 : s.Volume);
            r.spell = sp;
            r.silenceMs = silence;
            r.marks.swap(pending); /* marks waiting for a start */
            for (auto &m : r.marks) m.pos = 0;
            runs.push_back(std::move(r));
            cur = (int)runs.size() - 1;
        };
        for (const SPVTEXTFRAG *f = frags; f; f = f->pNext) {
            const SPVSTATE &st = f->State;
            if (st.eAction == SPVA_Bookmark) {
                /* a bookmark's text is its name, not words to say */
                if (f->pTextStart && f->ulTextLen) {
                    Mark m{std::wstring(f->pTextStart, f->ulTextLen), 0};
                    if (cur < 0)
                        pending.push_back(m);
                    else {
                        Run &r = runs[cur];
                        m.pos = r.silenceMs ? std::wstring::npos : r.text.size();
                        r.marks.push_back(m);
                    }
                }
                continue;
            }
            if (st.eAction == SPVA_Silence) {
                open_run(st, false, st.SilenceMSecs ? st.SilenceMSecs : 1);
                continue;
            }
            if (st.eAction != SPVA_Speak && st.eAction != SPVA_SpellOut && st.eAction != SPVA_Pronounce) continue;
            if (!f->pTextStart || !f->ulTextLen) continue;
            bool spell = st.eAction == SPVA_SpellOut;
            if (cur < 0 || !runs[cur].same(st, spell)) open_run(st, spell, 0);
            Run &r = runs[cur];
            /* JAWS sends each word as a fragment of its own: a space at the seam
             * when neither side brought one */
            if (!r.text.empty() && !iswspace(r.text.back()) && !iswspace(f->pTextStart[0])) {
                r.text.push_back(L' ');
                r.src.push_back(f->ulTextSrcOffset);
            }
            r.text.append(f->pTextStart, f->ulTextLen);
            for (ULONG k = 0; k < f->ulTextLen; ++k) r.src.push_back(f->ulTextSrcOffset + k);
        }
        /* bookmarks are answered even when there is nothing to say: an index that
         * never arrives is an utterance a client gives up on */
        if (runs.empty() && pending.empty()) return S_OK;

        /* where each run's sentences start: after . ? ! and a space */
        size_t sentences = 0;
        for (auto &r : runs) {
            if (r.silenceMs) continue;
            r.firstSentence = sentences++;
            r.starts.assign(1, 0);
            if (r.spell) continue;
            for (size_t i = 0; i + 1 < r.text.size(); ++i) {
                wchar_t c = r.text[i];
                if ((c == L'.' || c == L'?' || c == L'!') && iswspace(r.text[i + 1])) {
                    size_t j = i + 1;
                    while (j < r.text.size() && iswspace(r.text[j])) ++j;
                    if (j < r.text.size()) {
                        r.starts.push_back(j);
                        ++sentences;
                    }
                    i = j - 1;
                }
            }
        }

        ULONGLONG interest = 0;
        site->GetEventInterest(&interest);
        /* the one bit: SPFEI() also sets the two check bits every mask has */
        const bool words = (interest & (1ull << SPEI_WORD_BOUNDARY)) != 0;
        const bool marksOfSentences = (interest & (1ull << SPEI_SENTENCE_BOUNDARY)) != 0;

        /* Wait for the voice speaking ahead of this one, unless the application
         * cancels this one meanwhile. */
        for (;;) {
            DWORD got = WaitForSingleObject(g_turn, 10);
            if (got == WAIT_OBJECT_0 || got == WAIT_ABANDONED) break;
            if (got != WAIT_TIMEOUT) return E_FAIL;
            if (site->GetActions() & SPVES_ABORT) return S_OK;
        }
        struct Held {
            ~Held() { ReleaseMutex(g_turn); }
        } held;

        const UINT32 rate = channel_.rate();
        ULONGLONG total = 0; /* bytes given to SAPI */
        bool aborted = false, skipping = false, failed = false;
        size_t sentence = 0; /* the one being spoken */

        auto fire_bookmark = [&](const Mark &m, ULONGLONG at) {
            SPEVENT ev = {};
            ev.eEventId = SPEI_TTS_BOOKMARK;
            ev.elParamType = SPET_LPARAM_IS_STRING;
            ev.ullAudioStreamOffset = at;
            ev.wParam = (WPARAM)_wtol(m.name.c_str());
            ev.lParam = (LPARAM)m.name.c_str();
            site->AddEvents(&ev, 1);
        };
        auto fire_text = [&](SPEVENTENUM id, ULONG src, ULONG len, ULONGLONG at) {
            SPEVENT ev = {};
            ev.eEventId = id;
            ev.elParamType = SPET_LPARAM_IS_UNDEFINED;
            ev.ullAudioStreamOffset = at;
            ev.wParam = len;
            ev.lParam = (LPARAM)src;
            site->AddEvents(&ev, 1);
        };
        /* Everything is given to SAPI in full: Write may take part of a block,
         * or none while the device's buffer is full, and the rest is offered
         * again after a short wait, the abort and skip flags looked at between. */
        auto write_out = [&](const BYTE *p, ULONG n, bool mayskip) -> bool {
            while (n) {
                DWORD act = site->GetActions();
                if (act & SPVES_ABORT) {
                    aborted = true;
                    return true;
                }
                if (mayskip && (act & SPVES_SKIP)) {
                    skipping = true;
                    return true;
                }
                ULONG took = 0;
                if (FAILED(site->Write(p, n, &took))) return false;
                if (took > n) took = n;
                if (!took) {
                    Sleep(5);
                    continue;
                }
                p += took;
                n -= took;
                total += took;
            }
            return true;
        };

        /* One run, from `from` in its text: true to go on, false when a skip
         * request is to be answered. */
        auto speak_run = [&](Run &r, size_t from) -> bool {
            if (r.silenceMs) {
                for (auto &m : r.marks)
                    if (m.pos != std::wstring::npos) fire_bookmark(m, total);
                std::vector<BYTE> zero((size_t)r.silenceMs * rate / 1000 * 2);
                if (!write_out(zero.data(), (ULONG)zero.size(), true)) failed = true;
                if (aborted || failed) return true;
                if (skipping) return false;
                for (auto &m : r.marks)
                    if (m.pos == std::wstring::npos) fire_bookmark(m, total);
                return true;
            }
            sentence = r.firstSentence;
            for (size_t k = 1; k < r.starts.size(); ++k)
                if (r.starts[k] <= from) sentence = r.firstSentence + k;
            std::wstring body = r.text.substr(from);
            if (std::all_of(body.begin(), body.end(), [](wchar_t c) { return iswspace(c) != 0; })) {
                /* nothing to say: its marks, and on */
                for (auto &m : r.marks)
                    if (m.pos >= from) fire_bookmark(m, total);
                return true;
            }

            /* the index marks: one token for each place, with what it stands for */
            std::vector<std::pair<size_t, Action>> at; /* (place in body, action) */
            for (size_t i = 0; i < r.marks.size(); ++i)
                if (r.marks[i].pos >= from) {
                    /* a mark on the space between two words goes to the next word: the
                     * engine takes a space and the letter after it for one place and
                     * keeps one mark there, so a mark on the space and a word's mark on
                     * its first letter would lose the first */
                    size_t p = r.marks[i].pos - from;
                    while (p < body.size() && iswspace(body[p])) ++p;
                    at.push_back({p, {ACT_BOOKMARK, i, 0, 0, 0}});
                }
            for (size_t k = 0; k < r.starts.size(); ++k)
                if (r.starts[k] >= from && r.starts[k] < r.text.size()) {
                    size_t s = r.starts[k], e = k + 1 < r.starts.size() ? r.starts[k + 1] : r.text.size();
                    while (e > s + 1 && iswspace(r.text[e - 1])) --e;
                    at.push_back({s - from, {ACT_SENTENCE, 0, r.src[s], (ULONG)(r.src[e - 1] - r.src[s] + 1),
                                             r.firstSentence + k}});
                }
            if (words)
                for (size_t i = 0; i < body.size(); ++i)
                    if (!iswspace(body[i]) && (i == 0 || iswspace(body[i - 1]))) {
                        size_t e = i;
                        while (e < body.size() && !iswspace(body[e])) ++e;
                        at.push_back({i, {ACT_WORD, 0, r.src[from + i],
                                          (ULONG)(r.src[from + e - 1] - r.src[from + i] + 1), 0}});
                    }
            at.push_back({body.size(), {ACT_END, 0, 0, 0, 0}});
            std::stable_sort(at.begin(), at.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
            std::vector<std::vector<Action>> tokens;
            std::vector<TtsParam> params;
            const long hostRate = [&] {
                long v = 0;
                site->GetRate(&v);
                return v;
            }();
            params.push_back({0, 0, P_LANGUAGE, voice_.languageIndex});
            params.push_back({0, 0, P_VOICE, voice_.index});
            params.push_back({0, 0, P_PITCH, pitch_hz(voice_, r.pitchAdj)});
            params.push_back({0, 0, P_PROSODY_SCALE, voice_.prosodyScale});
            params.push_back({0, 0, P_SPEED, speed(hostRate + r.rateAdj)});
            params.push_back({0, 0, P_VOLUME, 100});
            params.push_back({0, 0, P_SPELLING, r.spell ? SPELL_CHARACTERS : 0});
            for (size_t k = 0; k < at.size(); ++k) {
                if (k && at[k].first == at[k - 1].first)
                    tokens.back().push_back(at[k].second);
                else {
                    tokens.push_back({at[k].second});
                    params.push_back({(UINT32)at[k].first, 0, P_MARK, (INT32)(FIRST_TOKEN + tokens.size() - 1)});
                }
            }
            std::vector<bool> fired(r.marks.size(), false);
            channel_.clear();
            if (channel_.speak(body, params)) {
                failed = true;
                return true;
            }
            bool ended = false;
            DWORD quiet = GetTickCount();
            for (;;) {
                Block b;
                bool got = channel_.next(b, 10);
                /* done once the end mark has come, the engine has stopped talking
                 * (it stops only after its last block reached the callback), and
                 * the queue is empty */
                if (!got && ended && channel_.talking() == 0 && !(got = channel_.next(b, 0))) break;
                if (got) {
                    quiet = GetTickCount();
                    /* events go to SAPI before the audio they belong to */
                    for (auto &m : b.marks) {
                        if (m.second < FIRST_TOKEN || m.second - FIRST_TOKEN >= tokens.size()) continue;
                        ULONGLONG off = total + (ULONGLONG)m.first * 2;
                        for (const Action &a : tokens[m.second - FIRST_TOKEN]) switch (a.act) {
                            case ACT_BOOKMARK:
                                if (!fired[a.mark]) fire_bookmark(r.marks[a.mark], off);
                                fired[a.mark] = true;
                                break;
                            case ACT_WORD:
                                fire_text(SPEI_WORD_BOUNDARY, a.src, a.len, off);
                                break;
                            case ACT_SENTENCE:
                                sentence = a.sentence;
                                if (marksOfSentences) fire_text(SPEI_SENTENCE_BOUNDARY, a.src, a.len, off);
                                break;
                            case ACT_END:
                                ended = true;
                                break;
                            }
                    }
                    if (!b.pcm.empty()) {
                        /* the run's volume markup as a share of the application's volume */
                        USHORT volume = 100;
                        site->GetVolume(&volume);
                        if (volume > 100) volume = 100;
                        unsigned gain = (unsigned)volume * (r.volume > 100 ? 100 : r.volume);
                        if (gain != 10000)
                            for (short &s : b.pcm) s = (short)((long long)s * gain / 10000);
                        if (!write_out((const BYTE *)b.pcm.data(), (ULONG)(b.pcm.size() * 2), true)) {
                            failed = true;
                            break;
                        }
                    }
                } else {
                    DWORD act = site->GetActions();
                    if (act & SPVES_ABORT)
                        aborted = true;
                    else if (act & SPVES_SKIP)
                        skipping = true;
                    /* an engine silent for ten seconds will not speak again */
                    else if (GetTickCount() - quiet > 10000)
                        failed = true;
                }
                if (aborted || skipping || failed) break;
            }
            if (aborted || skipping || failed) {
                channel_.mute();
                if (aborted || failed) return true;
                return false;
            }
            for (size_t i = 0; i < r.marks.size(); ++i)
                if (!fired[i] && r.marks[i].pos >= from) fire_bookmark(r.marks[i], total);
            return true;
        };

        for (auto &m : pending) fire_bookmark(m, 0); /* marks and nothing else */
        size_t ri = 0, from = 0;
        bool stopped = false;
        while (ri < runs.size() && !failed && !aborted) {
            if (speak_run(runs[ri], from)) {
                ++ri;
                from = 0;
                continue;
            }
            /* A skip (ISpVoice::Skip): how many sentences from the one being
             * spoken, in which direction. The number that could be skipped is
             * reported, and speech goes on from there; when the text has fewer
             * sentences than that, it ends. */
            skipping = false;
            SPVSKIPTYPE type = SPVST_SENTENCE;
            long n = 0;
            if (FAILED(site->GetSkipInfo(&type, &n)) || type != SPVST_SENTENCE) {
                site->CompleteSkip(0);
                stopped = true;
                break;
            }
            long target = (long)sentence + n;
            if (target < 0 || target >= (long)sentences) {
                site->CompleteSkip(target < 0 ? -(long)sentence : (long)sentences - 1 - (long)sentence);
                stopped = true;
                break;
            }
            site->CompleteSkip(n);
            for (size_t j = 0; j < runs.size(); ++j) {
                Run &q = runs[j];
                if (q.silenceMs) continue;
                if ((size_t)target >= q.firstSentence && (size_t)target < q.firstSentence + q.starts.size()) {
                    ri = j;
                    from = q.starts[(size_t)target - q.firstSentence];
                    break;
                }
            }
        }
        if (!aborted && !stopped) {
            /* a run that failed still answers the marks after it */
            for (size_t j = ri; j < runs.size(); ++j)
                for (auto &m : runs[j].marks) fire_bookmark(m, total);
            /* a tail of 50 ms of silence, which hosts that stop the device as
             * Speak returns cut instead of the last word */
            if (total && !failed) {
                std::vector<BYTE> pad((size_t)rate / 20 * 2);
                if (!write_out(pad.data(), (ULONG)pad.size(), false)) failed = true;
                if (aborted) channel_.mute();
            }
        }
        return aborted || !failed ? S_OK : E_FAIL;
    }
};

/* The Settings button of a voice in Windows' Speech control panel: OpenOConfig. */
class Ui : public ISpTokenUI {
    LONG refs_ = 1;

public:
    Ui() { InterlockedIncrement(&g_objects); }
    ~Ui() { InterlockedDecrement(&g_objects); }
    STDMETHODIMP QueryInterface(REFIID i, void **p) override
    {
        if (!p) return E_POINTER;
        *p = nullptr;
        if (i == IID_IUnknown || i == IID_ISpTokenUI)
            *p = static_cast<ISpTokenUI *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG n = InterlockedDecrement(&refs_);
        if (!n) delete this;
        return n;
    }
    STDMETHODIMP IsUISupported(LPCWSTR type, void *, ULONG, IUnknown *, BOOL *supported) override
    {
        if (!type || !supported) return E_POINTER;
        *supported = wcscmp(type, SPDUI_EngineProperties) == 0 &&
                     GetFileAttributesW(config_program().c_str()) != INVALID_FILE_ATTRIBUTES;
        return S_OK;
    }
    STDMETHODIMP DisplayUI(HWND parent, LPCWSTR, LPCWSTR type, void *, ULONG, ISpObjectToken *, IUnknown *) override
    {
        if (!type) return E_POINTER;
        if (wcscmp(type, SPDUI_EngineProperties) != 0) return E_INVALIDARG;
        std::wstring program = config_program();
        HINSTANCE r = ShellExecuteW(parent, L"open", program.c_str(), nullptr, data_folder().c_str(), SW_SHOWNORMAL);
        return (INT_PTR)r > 32 ? S_OK : E_FAIL;
    }

private:
    static std::wstring config_program() { return data_folder() + L"\\OpenOConfig.exe"; }
};

template <typename T> class Factory : public IClassFactory {
    LONG refs_ = 1;

public:
    Factory() { InterlockedIncrement(&g_objects); }
    ~Factory() { InterlockedDecrement(&g_objects); }
    STDMETHODIMP QueryInterface(REFIID i, void **p) override
    {
        if (!p) return E_POINTER;
        *p = nullptr;
        if (i == IID_IUnknown || i == IID_IClassFactory)
            *p = static_cast<IClassFactory *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG n = InterlockedDecrement(&refs_);
        if (!n) delete this;
        return n;
    }
    STDMETHODIMP CreateInstance(IUnknown *outer, REFIID i, void **p) override
    {
        if (!p) return E_POINTER;
        *p = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        T *o = new (std::nothrow) T;
        if (!o) return E_OUTOFMEMORY;
        HRESULT h = o->QueryInterface(i, p);
        o->Release();
        return h;
    }
    STDMETHODIMP LockServer(BOOL lock) override
    {
        if (lock)
            InterlockedIncrement(&g_objects);
        else
            InterlockedDecrement(&g_objects);
        return S_OK;
    }
};

} // namespace

/* ---- the DLL's exports ---- */

STDAPI DllCanUnloadNow()
{
    /* the engine, once loaded, stays: its thread may still be ending */
    return g_objects || engine_loaded_already() ? S_FALSE : S_OK;
}

STDAPI DllGetClassObject(REFCLSID c, REFIID i, void **p)
{
    if (!p) return E_POINTER;
    *p = nullptr;
    IClassFactory *f = nullptr;
    if (c == CLSID_OpenOrpheusEngine)
        f = new (std::nothrow) Factory<Engine>;
    else if (c == CLSID_OpenOrpheusEngineUI)
        f = new (std::nothrow) Factory<Ui>;
    else
        return CLASS_E_CLASSNOTAVAILABLE;
    if (!f) return E_OUTOFMEMORY;
    HRESULT h = f->QueryInterface(i, p);
    f->Release();
    return h;
}

STDAPI DllRegisterServer() { return register_server(true); }
STDAPI DllUnregisterServer() { return register_server(false); }

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID)
{
    if (why == DLL_PROCESS_ATTACH) {
        set_module(h);
        DisableThreadLibraryCalls(h);
        g_turn = CreateMutexW(nullptr, FALSE, nullptr);
        if (!g_turn) return FALSE;
    }
    return TRUE;
}
