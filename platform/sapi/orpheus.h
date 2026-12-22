/*
 * orpheus.h - the SAPI server's view of the engine: OpenOrpheus.dll, loaded
 * from the server's own folder by its full path, and one channel of it.
 *
 * A COM server is loaded by full path and its folder is not searched for the
 * DLLs it needs, so the engine is loaded by name from there, not linked.
 * The functions are the original's API (docs/api.md), __stdcall.
 */
#pragma once

#include <windows.h>

#include <deque>
#include <mutex>
#include <condition_variable>
#include <string>
#include <vector>

namespace oosapi {

/* The engine's parameters (docs/api.md) */
enum Param {
    P_SPEED = 0,
    P_PITCH = 1,
    P_SPELLING = 2,
    P_VOICE = 7,
    P_VOLUME = 8,
    P_LANGUAGE = 12,
    P_MARK = 14,
    P_PROSODY_SCALE = 17,
};

enum {
    METHOD_CALLBACK = 1, /* audio to a callback */
    MARK_INDEX = 2,      /* an index mark in the callback's controls */
    ERR_BUSY = 15,       /* the channel's lock was held longer than a call waits */
    SPELL_CHARACTERS = 3,
};

#pragma pack(push, 1)
struct LangInfo { /* TTSGetLangs's record, 140 bytes */
    INT32 id;
    WCHAR name[64];
    UINT16 version[4];
};
struct VoiceInfo { /* TTSGetVoices's record, 148 bytes */
    WCHAR name[64];
    INT32 pitch;
    INT32 prosodyScale;
    INT16 gender;
    INT16 age;
    UINT32 flags;
    UINT32 uid;
};
#pragma pack(pop)

struct TtsParam { /* TTSPARAM, 16 bytes */
    UINT32 textIndex, phonIndex, param;
    INT32 value;
};
struct AuCtl { /* AUCTL */
    INT32 pos, type, value;
};
struct WaveFormat {
    UINT16 tag, channels;
    UINT32 rate, bytesPerSec;
    UINT16 align, bits, extra, unused;
};

/* A voice the engine has: its language's place (parameter 12) and its own
 * (parameter 7) among the installed ones. */
struct Voice {
    int languageIndex = 0, languageId = 0, index = 0;
    std::wstring languageName, name;
    UINT32 uid = 0;
    int pitch = 100, prosodyScale = 50, gender = 0;
};

/* This DLL's own handle, from DllMain. */
void set_module(HMODULE h);
/* Whether OpenOrpheus.dll could be loaded (loading it the first time); the other
 * calls need it. engine_loaded_already: whether that has happened. */
bool engine_loaded();
bool engine_loaded_already();
/* The folder this DLL is in, and the one with the engine's Language folder
 * (the same, or the one above for the 64-bit server). */
std::wstring module_folder();
std::wstring data_folder();

/* One block of audio from the engine, with the index marks in it. */
struct Block {
    std::vector<short> pcm;
    std::vector<std::pair<int, UINT32>> marks; /* (sample offset, mark value) */
    bool end = false;                          /* not audio: the channel stopped talking */
};

/* A channel of the engine, its audio to a queue. */
class Channel {
public:
    Channel();
    ~Channel();
    /* 0, or the engine's error */
    int open();
    bool is_open() const { return number_ != 0xFFFFFFFFu; }
    UINT32 rate() const { return rate_; }
    /* The installed voices, in the engine's order. */
    std::vector<Voice> voices();
    /* Text with its parameters, (UTF-16 position, parameter, value), queued and spoken. */
    int speak(const std::wstring &text, const std::vector<TtsParam> &params);
    void mute();
    /* 1 talking, 0 not, -1 busy */
    int talking();
    /* The next block, waiting up to ms; false when none came. */
    bool next(Block &b, DWORD ms);
    /* Drop what is queued. */
    void clear();
    /* how much audio the queue may hold before the engine is asked to wait, in samples */
    size_t limit = 22050;

private:
    static DWORD WINAPI on_audio(DWORD channel, short *pcm, DWORD samples, AuCtl *ctl, DWORD nctl);
    DWORD audio(short *pcm, DWORD samples, AuCtl *ctl, DWORD nctl);

    UINT32 number_ = 0xFFFFFFFFu;
    UINT32 rate_ = 22050;
    std::mutex lock_;
    std::condition_variable ready_;
    std::deque<Block> queue_;
    size_t queued_ = 0;
    bool dropping_ = false;
};

} // namespace oosapi
