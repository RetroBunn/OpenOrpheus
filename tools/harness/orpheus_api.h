// Orpheus TTS engine API, as exported by A3s.dll 3.06.
//
// Sources: the Orpheus SDK help (OrpheusSDK.chm, documents the single-channel
// TTS_xxx API) and the disassembly (the multi-channel TTSxxx API, which takes
// a channel handle as its first argument). Numeric values the SDK does not
// give were taken from the code; each is noted where it comes from.
#pragma once
#include <windows.h>

// The SDK says arrays of these structures are byte-packed. All members are
// naturally aligned anyway; the static_asserts check the sizes the code uses.
#pragma pack(push, 1)

struct TTSPARAM {           // 16 bytes
    DWORD TextIndex;        // position in text (all speak functions except PTS)
    DWORD PhonIndex;        // position in phonemes (TTS_PTS only)
    DWORD ParamIndex;       // one of TTSP_*
    LONG  PValue;
};
static_assert(sizeof(TTSPARAM) == 16, "TTSPARAM");

#pragma pack(pop)
// Naturally aligned, as the engine's oo_param_desc: 16 bytes on x86, 24 on x64
// (the name after 4 bytes of padding).
struct TTSPARDESC {
    DWORD          PType;   // number / index (selector) / handle
    LONG           MinValue;
    LONG           MaxValue;
    const wchar_t* Name;    // UK English
};
static_assert(sizeof(TTSPARDESC) == (sizeof(void*) == 4 ? 16 : 24), "TTSPARDESC");
#pragma pack(push, 1)

struct TTSSTATUS {
    BOOL  Talking;
    DWORD LastMark;
};

struct TTSVERSIONINFO {
    WORD  VerMaj;
    WORD  VerMin;
    DWORD flags;            // 1 = evaluation copy, 2 = ?, 4 = no Orpheus.dll in the engine's folder
};

// Language record returned by TTSGetLangs. The SDK lists IDNum, Name and three
// WORDs (EngVerMaj, VerMaj, VerMin); the code steps through the array in
// 140-byte records, so there are four WORDs after the name.
struct TTSLANGINFO {
    DWORD   IDNum;          // Dolphin language code, e.g. 1 = US English, 44 = UK English
    wchar_t Name[64];
    WORD    Ver[4];         // SDK: EngVerMaj, VerMaj, VerMin, (+1 undocumented)
};
static_assert(sizeof(TTSLANGINFO) == 140, "TTSLANGINFO");

// Voice record returned by the multi-channel TTSGetVoices (148 bytes). The
// public TTS_GetVoices converts these to the SDK's 144-byte TTSVOICEINFO by
// dropping `unknown132`.
struct TTSVOICEINFO_EX {
    wchar_t Name[64];
    LONG    DefPitch;
    DWORD   unknown132;
    WORD    Gender;
    WORD    Age;
    DWORD   Flags;          // masked with 0x1070: CONCATAVAIL / ANLYSAVAIL / HMSAVAIL / DEFAULTVOICE
    DWORD   Uid;            // HIWORD = language code, LOWORD = voice number
};
static_assert(sizeof(TTSVOICEINFO_EX) == 148, "TTSVOICEINFO_EX");

struct AUCTL {              // audio control event inside a callback buffer
    DWORD pos;              // sample position within the buffer
    DWORD type;             // SCCIDTAG (index mark) or SCCVOLABS (volume %)
    DWORD value;
};
static_assert(sizeof(AUCTL) == 12, "AUCTL");

#pragma pack(pop)

// Parameter numbers. The SDK table lists them in this order and the code agrees:
// 7 = voice and 12 = language (voice selection), 14 = index mark,
// TTSInjectParams accepts exactly 0, 1, 8-11.
enum : DWORD {
    TTSP_SPEED = 0, TTSP_PITCHBASE, TTSP_SPELLING, TTSP_SKIM, TTSP_PAUSE,
    TTSP_WORDPAUSE, TTSP_PHRASEPAUSE, TTSP_VOICE, TTSP_VOLUME, TTSP_BALANCE,
    TTSP_BASSTONE, TTSP_HIGHTONE, TTSP_LANGUAGE, TTSP_SFX, TTSP_MARK,
    TTSP_EXCEPTIONS, TTSP_ANOMALIES,
};

// Audio methods (SDK names; values from the code in sub_23401AA0 / sub_23406E20).
enum : DWORD {
    AUDMETHOD_INTERNAL = 0, // via the audio DLL (DOLABF/DOLDSF, here OrpABF/OrpDSF)
    AUDMETHOD_CALLBACK = 1,
    AUDMETHOD_EXTERNAL = 2, // default for a new channel; never delivers
    AUDMETHOD_DISCARD  = 128, // undocumented: buffers are dropped
};

// Error codes, in the SDK's table order; the code returns matching values
// (4 bad handle, 5 bad pointer, 8 no language, 9 bad argument, 16 expired).
// 17 and 18 are undocumented; 18 comes from the activation check.
inline const char* TtsErrorName(DWORD e) {
    static const char* names[] = {
        "TTS_SUCCESS", "TTS_OPEN", "TTS_NO_AUDIO", "TTS_NO_TIMER", "TTS_CLOSED",
        "TTS_EXCEPT", "TTS_MEMORY", "TTS_PARNUM", "TTS_NO_LANG", "TTS_ARGUMENT",
        "TTS_INVALID_TEXT", "TTS_INVALID_GRAM", "TTS_INVALID_PHON", "TTS_INVALID_PROS",
        "TTS_INVALID_INST", "TTS_FAIL", "TTS_DEMO_EXPIRED", "error 17", "error 18 (activation?)",
    };
    return e < sizeof(names) / sizeof(names[0]) ? names[e] : "unknown error";
}

// Channel callback used by the multi-channel API. The SDK's 4-argument
// CLIENTAUDIOFN is the same without `channel` (TTS_SetAudioMethod wraps it).
// The engine treats a return of 0 as "buffer consumed"; any other value makes
// it keep the buffer and retry. (The SDK text says to return the number of
// samples written, which the 3.06 code does not match.)
typedef DWORD(WINAPI* TTSAUDIOFN)(DWORD channel, short* buff, DWORD written,
                                  AUCTL* ctrlbuff, DWORD ctrls);

// Multi-channel exports (stdcall). Channel 0 is the one the TTS_xxx wrappers use.
typedef DWORD(WINAPI* PFN_TTSStartUp)(void);
typedef DWORD(WINAPI* PFN_TTSCloseDown)(void);
typedef DWORD(WINAPI* PFN_TTSVersion)(TTSVERSIONINFO*);
typedef DWORD(WINAPI* PFN_TTSOpen)(DWORD* channel, DWORD method, TTSAUDIOFN fn);
typedef DWORD(WINAPI* PFN_TTSClose)(DWORD channel);
typedef DWORD(WINAPI* PFN_TTSGetLangs)(DWORD* num, TTSLANGINFO** langs);
typedef DWORD(WINAPI* PFN_TTSGetVoices)(DWORD channel, DWORD langCode, DWORD* num, TTSVOICEINFO_EX** voices);
typedef DWORD(WINAPI* PFN_TTSDescParams)(DWORD channel, DWORD* num, TTSPARDESC** desc);
typedef DWORD(WINAPI* PFN_TTSGetParams)(DWORD channel, LONG* block);
typedef DWORD(WINAPI* PFN_TTSGetWaveFormat)(DWORD channel, WAVEFORMATEX* fmt);
typedef DWORD(WINAPI* PFN_TTSSpeak)(DWORD channel, DWORD numParams, const TTSPARAM* params,
                                    DWORD numText, const wchar_t* text);
typedef DWORD(WINAPI* PFN_TTSReadStatus)(DWORD channel, TTSSTATUS* status);
// Stop what the channel says and drop what it has queued.
typedef DWORD(WINAPI* PFN_TTSMute)(DWORD channel);
// Text to grammar, phonemes and prosody (synchronous, caller's thread). Output
// order follows the SDK (Gram, Phon, Pros); buffers belong to the engine and
// stay valid until the next TTSTTP or TTSClose. Writes PhonIndex into params.
typedef DWORD(WINAPI* PFN_TTSGetPros)(DWORD channel, DWORD numParams, const TTSPARAM* params, DWORD numPhon,
                                      const wchar_t* phon, DWORD numPros, const wchar_t* pros, long** durn,
                                      WORD** pitch);
typedef DWORD(WINAPI* PFN_TTSGetUnits)(DWORD channel, DWORD numParams, const TTSPARAM* params, DWORD numPhon,
                                       const wchar_t* phon, DWORD numPros, const wchar_t* pros, void** units);
typedef DWORD(WINAPI* PFN_TTSPTS)(DWORD channel, DWORD numParams, const TTSPARAM* params, DWORD numPhon,
                                  const wchar_t* phon, DWORD numPros, const wchar_t* pros);
typedef DWORD(WINAPI* PFN_TTSTTP)(DWORD channel, DWORD numParams, TTSPARAM* params, DWORD numText,
                                  const wchar_t* text, wchar_t** gram, wchar_t** phon, wchar_t** pros);
