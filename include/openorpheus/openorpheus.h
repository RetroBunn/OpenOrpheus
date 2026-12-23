/*
 * openorpheus.h - the engine's API, for programs that use OpenOrpheus:
 * libopenorpheus.so on Linux, OpenOrpheus.dll on Windows. It is Orpheus TTS
 * 3.06's, with its names; docs/api.md describes it.
 *
 * Text is UTF-16, given with its length. Functions return 0 (TTS_SUCCESS) or
 * one of the errors below. Strings and arrays the engine gives are its own,
 * good until the next call of the same function on the channel.
 *
 * To speak: TTSOpen a channel with TTSM_CALLBACK and a function that takes
 * the sound, TTSSpeak text with its parameters, and TTSClose it. The function
 * is called on the engine's thread, a block at a time (some 60 ms), and
 * returns 0 when it took the block; any other value has the engine keep it and
 * offer it again a few milliseconds later.
 */
#ifndef OPENORPHEUS_H
#define OPENORPHEUS_H

#include <stdint.h>

#if defined(_WIN32)
#define OPENORPHEUS_CALL __stdcall
#else
#define OPENORPHEUS_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Errors */
enum {
    TTS_SUCCESS = 0,
    TTS_OPEN = 1,         /* channel 0 is open already */
    TTS_NO_AUDIO = 2,     /* no internal audio device (always, on Linux) */
    TTS_CLOSED = 4,       /* no such channel */
    TTS_EXCEPT = 5,       /* a missing pointer, or a fault caught */
    TTS_MEMORY = 6,
    TTS_PARNUM = 7,       /* no such parameter */
    TTS_NO_LANG = 8,      /* no voices found, or no such language */
    TTS_ARGUMENT = 9,
    TTS_INVALID_INST = 14,
    TTS_FAIL = 15,        /* the engine was busy with the channel for 50 ms: try again */
    TTS_NO_CHANNEL = 18   /* no free channel, or the engine did not start */
};

/* Parameters: what TTSPARAM's ParamIndex and TTSGetParams's array count */
enum {
    TTSP_SPEED = 0,         /* 10 to 1000, 100 the voice's normal speed */
    TTSP_PITCHBASE = 1,     /* 50 to 500 Hz; a change of voice sets the voice's own */
    TTSP_SPELLING = 2,      /* 0, or 3 for letters and digits one at a time */
    TTSP_SKIM = 3,
    TTSP_PAUSE = 4,         /* a pause here, 0 to 100 ms */
    TTSP_WORDPAUSE = 5,     /* 0 to 1000 ms */
    TTSP_PHRASEPAUSE = 6,   /* 0 to 2000 ms */
    TTSP_VOICE = 7,         /* the voice's place in TTSGetVoices's list for the language */
    TTSP_VOLUME = 8,        /* 0 to 100 */
    TTSP_BALANCE = 9,       /* -100 to 100, for a device that plays two channels */
    TTSP_BASSTONE = 10,     /* -100 to 100 */
    TTSP_HIGHTONE = 11,     /* -100 to 100 */
    TTSP_LANGUAGE = 12,     /* the language's place in TTSGetLangs's list */
    TTSP_SFX = 13,          /* play a sound effect here */
    TTSP_MARK = 14,         /* an index mark here, any number */
    TTSP_EXCEPTIONS = 15,   /* 1 to use the user's exceptions */
    TTSP_ANOMALIES = 16,    /* 1 to read numbers, abbreviations and signs */
    TTSP_PROSODYSCALE = 17  /* 0 to 100, how far the pitch moves */
};

/* Audio methods */
enum {
    TTSM_INTERNAL = 0, /* the engine's own device, on Windows only */
    TTSM_CALLBACK = 1,
    TTSM_DISCARD = 128
};

/* A parameter's change, at a character of the text (TextIndex) or, for
 * TTSPTS, a phoneme (PhonIndex). In ascending order; of several changes of one
 * parameter at one place, the last counts. */
typedef struct TTSPARAM {
    uint32_t TextIndex;
    uint32_t PhonIndex;
    int32_t ParamIndex;
    int32_t PValue;
} TTSPARAM;

typedef struct TTSPARDESC {
    uint32_t PType; /* 0 a choice, 1 a range, 2 an index mark */
    int32_t MinValue;
    int32_t MaxValue;
    const uint16_t *Name;
} TTSPARDESC;

typedef struct TTSSTATUS {
    int32_t Talking;
    uint32_t LastMark;
} TTSSTATUS;

typedef struct TTSVERSIONINFO {
    uint16_t VerMaj;
    uint16_t VerMin;
    uint32_t Flags;
} TTSVERSIONINFO;

/* An installed language: IDNum is its number, 1 for US English */
typedef struct TTSLANGINFO {
    int32_t IDNum;
    uint16_t Name[64];
    uint16_t Ver[4];
} TTSLANGINFO;

enum { TTSVF_DEFAULTVOICE = 0x1000 }; /* the language's default voice */

typedef struct TTSVOICEINFO_EX {
    uint16_t Name[64];
    int32_t DefPitch;     /* Hz */
    int32_t ProsodyScale;
    int16_t Gender;       /* 0 not said, 1 female, 2 male */
    int16_t Age;
    uint32_t Flags;
    uint32_t Uid;         /* the language's number, and the voice's in the low 16 bits */
} TTSVOICEINFO_EX;

/* TTS_GetVoices's record: the one above without the prosody scale */
typedef struct TTSVOICEINFO {
    uint16_t Name[64];
    int32_t DefPitch;
    int16_t Gender;
    int16_t Age;
    uint32_t Flags;
    uint32_t Uid;
} TTSVOICEINFO;

typedef struct TTSWAVEFORMAT {
    uint16_t Tag; /* 1, PCM */
    uint16_t Channels;
    uint32_t SamplesPerSec;
    uint32_t AvgBytesPerSec;
    uint16_t BlockAlign;
    uint16_t BitsPerSample;
    uint16_t Extra;
    uint16_t Unused;
} TTSWAVEFORMAT;

/* An event in a block of sound: at a sample, an index mark (TTSC_MARK) or a
 * change of volume */
typedef struct AUCTL {
    int32_t Pos;
    int32_t Type;
    int32_t Value;
} AUCTL;

enum { TTSC_VOLUME = 1, TTSC_MARK = 2 };

typedef uint32_t(OPENORPHEUS_CALL *TTSAUDIOFN)(uint32_t channel, int16_t *pcm, uint32_t samples, AUCTL *marks,
                                               uint32_t nmarks);
typedef uint32_t(OPENORPHEUS_CALL *CLIENTAUDIOFN)(int16_t *pcm, uint32_t samples, AUCTL *marks, uint32_t nmarks);

/* ---- the functions with a channel: up to 32 at once ---- */

int32_t OPENORPHEUS_CALL TTSStartUp(void);
int32_t OPENORPHEUS_CALL TTSCloseDown(void);
int32_t OPENORPHEUS_CALL TTSVersion(TTSVERSIONINFO *info);
int32_t OPENORPHEUS_CALL TTSGetLangs(int32_t *count, const TTSLANGINFO **langs);
int32_t OPENORPHEUS_CALL TTSOpen(uint32_t *channel, int32_t method, TTSAUDIOFN callback);
int32_t OPENORPHEUS_CALL TTSClose(uint32_t channel);
int32_t OPENORPHEUS_CALL TTSGetVoices(uint32_t channel, int32_t language, int32_t *count, TTSVOICEINFO_EX **voices);
int32_t OPENORPHEUS_CALL TTSGetWaveFormat(uint32_t channel, TTSWAVEFORMAT *format);
int32_t OPENORPHEUS_CALL TTSSetWaveFormat(uint32_t channel, const TTSWAVEFORMAT *format);
int32_t OPENORPHEUS_CALL TTSGetAudioMethod(uint32_t channel, int32_t *method);
int32_t OPENORPHEUS_CALL TTSSetAudioMethod(uint32_t channel, int32_t method, TTSAUDIOFN callback);

/* Speak text at once, what the channel was saying dropped */
int32_t OPENORPHEUS_CALL TTSSpeak(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t ntext,
                                  const uint16_t *text);
/* Text for the channel to say after what it has, once TTSSpeakAppend is called */
int32_t OPENORPHEUS_CALL TTSAppend(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t ntext,
                                   const uint16_t *text);
int32_t OPENORPHEUS_CALL TTSAppendInContext(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t ntext,
                                            const uint16_t *text, uint32_t begin, uint32_t end);
int32_t OPENORPHEUS_CALL TTSSpeakAppend(uint32_t channel);
int32_t OPENORPHEUS_CALL TTSMute(uint32_t channel);
int32_t OPENORPHEUS_CALL TTSReadStatus(uint32_t channel, TTSSTATUS *status);
int32_t OPENORPHEUS_CALL TTSSetStatus(uint32_t channel, const TTSSTATUS *status);

int32_t OPENORPHEUS_CALL TTSDescParams(uint32_t channel, int32_t *count, const TTSPARDESC **descs);
int32_t OPENORPHEUS_CALL TTSGetParams(uint32_t channel, int32_t values[20]);
int32_t OPENORPHEUS_CALL TTSGetParamValue(uint32_t channel, int32_t param, int32_t value, int32_t *kept);
int32_t OPENORPHEUS_CALL TTSInjectParams(uint32_t channel, uint32_t nparams, const TTSPARAM *params);
int32_t OPENORPHEUS_CALL TTSGetCharSet(uint32_t channel, int32_t *count, uint16_t **chars, uint32_t which);

/* Text to phonemes, and phonemes to speech */
int32_t OPENORPHEUS_CALL TTSTTP(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t ntext,
                                const uint16_t *text, uint16_t **grammar, uint16_t **phonemes, uint16_t **prosody);
int32_t OPENORPHEUS_CALL TTSPTS(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes,
                                const uint16_t *phonemes, uint32_t nprosody, const uint16_t *prosody);
int32_t OPENORPHEUS_CALL TTSGetPros(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes,
                                    const uint16_t *phonemes, uint32_t nprosody, const uint16_t *prosody,
                                    uint32_t **durations, uint16_t **pitches);
int32_t OPENORPHEUS_CALL TTSGetUnits(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes,
                                     const uint16_t *phonemes, uint32_t nprosody, const uint16_t *prosody, void **units);

int32_t OPENORPHEUS_CALL TTSGetVoiceDataPtr(uint32_t channel, const void **data);
int32_t OPENORPHEUS_CALL TTSGetInstallDesc(const void **desc);
int32_t OPENORPHEUS_CALL TTSConfig(void);
int32_t OPENORPHEUS_CALL TTSDialog(int32_t a, int32_t b, uint32_t pages, int32_t c, int32_t d);

/* ---- the same on channel 0, as the original's SDK documents them ---- */

int32_t OPENORPHEUS_CALL TTS_Init(void);
int32_t OPENORPHEUS_CALL TTS_Open(void);
int32_t OPENORPHEUS_CALL TTS_Close(void);
int32_t OPENORPHEUS_CALL TTS_Version(void);
int32_t OPENORPHEUS_CALL TTS_Config(void);
int32_t OPENORPHEUS_CALL TTS_Dialog(int32_t a, int32_t b, uint32_t pages, int32_t c, int32_t d);
int32_t OPENORPHEUS_CALL TTS_GetLangs(int32_t *count, const TTSLANGINFO **langs);
int32_t OPENORPHEUS_CALL TTS_GetVoices(int32_t language, uint32_t *count, TTSVOICEINFO **voices);
int32_t OPENORPHEUS_CALL TTS_GetVoicesEx(int32_t language, int32_t *count, TTSVOICEINFO_EX **voices);
int32_t OPENORPHEUS_CALL TTS_GetWaveFormat(TTSWAVEFORMAT *format);
int32_t OPENORPHEUS_CALL TTS_SetWaveFormat(const TTSWAVEFORMAT *format);
int32_t OPENORPHEUS_CALL TTS_GetAudioMethod(int32_t *method);
int32_t OPENORPHEUS_CALL TTS_SetAudioMethod(int32_t method, CLIENTAUDIOFN callback);
int32_t OPENORPHEUS_CALL TTS_Speak(uint32_t nparams, const TTSPARAM *params, uint32_t ntext, const uint16_t *text);
int32_t OPENORPHEUS_CALL TTS_Append(uint32_t nparams, const TTSPARAM *params, uint32_t ntext, const uint16_t *text);
int32_t OPENORPHEUS_CALL TTS_AppendInContext(uint32_t nparams, const TTSPARAM *params, uint32_t ntext,
                                             const uint16_t *text, uint32_t begin, uint32_t end);
int32_t OPENORPHEUS_CALL TTS_SpeakAppend(void);
int32_t OPENORPHEUS_CALL TTS_Mute(uint32_t unused);
int32_t OPENORPHEUS_CALL TTS_ReadStatus(TTSSTATUS *status);
int32_t OPENORPHEUS_CALL TTS_SetStatus(const TTSSTATUS *status);
int32_t OPENORPHEUS_CALL TTS_DescParams(int32_t *count, const TTSPARDESC **descs);
int32_t OPENORPHEUS_CALL TTS_GetParams(int32_t values[20]);
int32_t OPENORPHEUS_CALL TTS_GetParamValue(int32_t param, int32_t value, int32_t *kept);
int32_t OPENORPHEUS_CALL TTS_InjectParams(uint32_t nparams, const TTSPARAM *params);
int32_t OPENORPHEUS_CALL TTS_GetCharSet(int32_t *count, uint16_t **chars, uint32_t which);
int32_t OPENORPHEUS_CALL TTS_TTP(uint32_t nparams, const TTSPARAM *params, uint32_t ntext, const uint16_t *text,
                                 uint16_t **grammar, uint16_t **phonemes, uint16_t **prosody);
int32_t OPENORPHEUS_CALL TTS_PTS(uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes,
                                 const uint16_t *phonemes, uint32_t nprosody, const uint16_t *prosody);
int32_t OPENORPHEUS_CALL TTS_GetPros(uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes,
                                     const uint16_t *phonemes, uint32_t nprosody, const uint16_t *prosody,
                                     uint32_t **durations, uint16_t **pitches);
int32_t OPENORPHEUS_CALL TTS_GetUnits(uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes,
                                      const uint16_t *phonemes, uint32_t nprosody, const uint16_t *prosody,
                                      void **units);
int32_t OPENORPHEUS_CALL TTS_GetVoiceDataPtr(const void **data);

#ifdef __cplusplus
}
#endif

#endif /* OPENORPHEUS_H */
