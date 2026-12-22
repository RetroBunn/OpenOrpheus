/*
 * api.h - the text API (docs/api.md): text to phonemes (TTSTTP), text into
 * a channel (TTSAppendInContext), spoken (TTSSpeakAppend), or both after a
 * mute (TTSSpeak). The exports' own arguments; each returns 0 or an error:
 * 4 no such channel, 5 a bad argument or an exception caught, 6 no memory
 * or room, 15 the channel's lock not taken within 50 ms. Decompiled from
 * A3s.dll 3.06.
 */
#ifndef OO_ENGINE_API_H
#define OO_ENGINE_API_H

#include <stdint.h>

#include "engine/params.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The text's grammar, phonemes and prosody as strings the channel keeps,
 * through the channel's second queue; the changes are applied to the
 * channel's parameters too. (0x23403930) */
int32_t oo_tts_ttp(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text,
                   uint16_t **grammar, uint16_t **phonemes, uint16_t **prosody);

/* Text and its changes into the channel's input, not skimmed before
 * `context` or from `end` on. (0x23404120) */
int32_t oo_tts_append_in_context(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n,
                                 const uint16_t *text, uint32_t context, uint32_t end);

/* The input to the main queue, and the engine thread woken. (0x23404420) */
int32_t oo_tts_speak_append(uint32_t number);

/* Mute, then the text in and spoken. (0x23404550) */
int32_t oo_tts_speak(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text);

/* The text in without context (TTSAppend). (0x23405AA0) */
int32_t oo_tts_append(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text);

/* The channel muted: the engine thread told, then up to 100 waits of 5 ms
 * for it to clear the flag. Returns 0. (0x23403800) */
int32_t oo_tts_mute(uint32_t number);

/* A voice as TTSGetVoices describes it (148 bytes). */
typedef struct oo_voice_info {
    uint16_t name[64];     /* +0x00 */
    int32_t pitch;         /* +0x80  its base pitch */
    int32_t prosody_scale; /* +0x84  dropped by TTS_GetVoices */
    int16_t f88;           /* +0x88  (?) */
    int16_t f8A;           /* +0x8A  (?) */
    uint32_t flags;        /* +0x8C  (?) the bits 0x1070 of its entry's flags */
    uint32_t uid;          /* +0x90  language code and voice number */
} oo_voice_info;

/* The channel's 20 parameters; the address of its parameter descriptions
 * and their count (18); the synthesiser's voice header; the audio method
 * set (oo_channel_set_method) or read; the wave format read, or checked
 * (it cannot change: 0, else 9); the device's status set (9 for the
 * internal device); the engine's install description (10 for no pointer);
 * a parameter's value as the channel would keep it (the language's id
 * for 12, as it is for 14; 7 for no such parameter); parameter changes
 * applied at once (0, 1, 8 to 11; 7 when none of those); the status (1
 * and the queued mark, else talking and the last mark; 18 when a debugger
 * is seen); a language's voices (their count alone for -1; 8 for no such
 * language), or its characters of the kinds `which` picks (8 when no
 * voice is loaded). (0x234033F0, 0x234032E0, 0x23404620, 0x23404A20,
 * 0x23404920, 0x23404720, 0x23404820, 0x23404B20, 0x23402FA0,
 * 0x234034F0, 0x234045A0, 0x23403890, 0x23404CD0, 0x234035D0) */
int32_t oo_tts_get_params(uint32_t number, int32_t *params);
int32_t oo_tts_desc_params(uint32_t number, int32_t *count, const oo_param_desc **descs);
int32_t oo_tts_get_voice_data_ptr(uint32_t number, const void **data);
int32_t oo_tts_set_audio_method(uint32_t number, int32_t method, oo_audio_fn callback);
int32_t oo_tts_get_audio_method(uint32_t number, int32_t *method);
int32_t oo_tts_get_wave_format(uint32_t number, oo_wave_format *format);
int32_t oo_tts_set_wave_format(uint32_t number, const oo_wave_format *format);
int32_t oo_tts_set_status(uint32_t number, const int32_t status[2]);
int32_t oo_tts_get_install_desc(const void **desc);
int32_t oo_tts_get_param_value(uint32_t number, int32_t k, int32_t value, int32_t *out);
int32_t oo_tts_inject_params(uint32_t number, uint32_t n_params, const oo_tts_param *params);
int32_t oo_tts_read_status(uint32_t number, int32_t status[2]);
int32_t oo_tts_get_voices(uint32_t number, int32_t language, int32_t *count, oo_voice_info **infos);
int32_t oo_tts_get_charset(uint32_t number, int32_t *count, uint16_t **chars, uint32_t which);

/* What TTSVersion gives: 3.06, and flags: 1 for an evaluation copy (the
 * install description's byte +0x0E, which also makes the engine thread
 * name its window "Orpheus TTS Evaluation"), 2 from its byte +0x10, and 4
 * when the engine's folder has no Orpheus.dll. */
typedef struct oo_version_info {
    uint16_t major; /* +0x00 */
    uint16_t minor; /* +0x02 */
    uint32_t flags; /* +0x04 */
} oo_version_info;

/* The engine's version (NULL leaves it out), started for it and stopped
 * after; the installed languages' count and records, which leaves the
 * engine running; and the configuration program, opened at its About page
 * or at the page `pages` asks for (0x20000 audio, 0x40000 language,
 * 0x80000 advanced, 0x100000 voice, 0x200000 activation), or brought
 * forward when it is open: 1 when it ended with a code other than 0.
 * TTSDialog's other arguments are not read. (0x23402FF0, 0x23404C20,
 * 0x23403140, 0x234031C0) */
int32_t oo_tts_version(oo_version_info *info);
int32_t oo_tts_get_langs(int32_t *count, const void **langs);
int32_t oo_tts_config(void);
int32_t oo_tts_dialog(int32_t a1, int32_t a2, uint32_t pages, int32_t a4, int32_t a5);

/* Phonemes and prosody to speech, as TTSTTP gives them, on the caller's
 * thread: 4 for no such channel, 5 for parameters without their array, 0
 * at once without phonemes or prosody, 15 when the channel's lock is not
 * had in 50 ms, 8 when the synthesiser's language and voice (parameters
 * 12 and 7) have no language data (looking them up takes a user that is
 * never given back). The characters become symbols through the language's
 * DFPH and DFPR tables, prosody marks the phonemes' stress, each parameter
 * marks the phoneme at its PhonIndex (the last one past the end), the
 * parameters are queued in the synthesiser, the phonemes go to the unit
 * queue, and one pump synthesises the first block of audio; the engine
 * thread makes the rest. (0x23405270) */
int32_t oo_tts_pts(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                   const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody);

/* The same start (the same refusals, the phonemes to the unit queue), then
 * no audio: the utterances synthesised here at once, their sound thrown
 * away, for what they leave in the synthesiser's positions.
 * TTSGetUnits gives the first utterance's positions (204 bytes each, as
 * many as its count + 4), in the channel's buffer +0x94; with none, no
 * pointer at all. TTSGetPros gives, for each phoneme, a duration (ms) and a
 * target pitch (Hz) from the positions (two arrays in the channel's buffers
 * +0x8C and +0x90, 0 for phonemes without one), utterance after utterance. Both return 5,
 * the phonemes left queued, when their buffers cannot be had. When an
 * utterance has more positions than phonemes are left, the original's
 * TTSGetPros goes on past its arrays and can crash; this one stops at the
 * last phoneme, which changes none of the values. It can leave the channel
 * reporting talking until it is muted: its utterances never go through the
 * pump's end.
 * (0x23403D40, 0x234054F0) */
int32_t oo_tts_get_units(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                         const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody,
                         struct oo_position **units);
int32_t oo_tts_get_pros(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                        const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody, uint32_t **durations,
                        uint16_t **pitches);

/* The engine started (TTSStartUp: 0, or the start's error), and a channel
 * opened: the engine started; 18 with 32 open, a debugger seen, or speech
 * off; 16 when the evaluation has ended (the install description's byte
 * +0x11). Method 0 (the internal device) takes channel 0, 1 when that is
 * open, after loading the device; the others the first free channel from 1
 * to 31, 18 when there is none. The channel is made (0x3830 bytes) and
 * given its method; when that fails it is destroyed and the method's error
 * returned. Otherwise it goes into the table, its number to *number, and
 * it is unlocked and muted. (0x23402F70, 0x23404F60) */
int32_t oo_tts_startup(void);
int32_t oo_tts_open(uint32_t *number, int32_t method, oo_audio_fn callback);

/* A channel closed: muted, let go by the engine thread (up to 10 waits of
 * 10 ms), the internal device unloaded for channel 0, its sound effects
 * unloaded, destroyed and freed, the table's counts lowered, and the
 * engine thread stopped when it was the last; TTSCloseDown closes channels
 * 0 to 31 so. The stop itself: 1 while channels are open, else the engine
 * thread told to end and waited for (5 s). (0x23405140, 0x23405AD0,
 * 0x234063F0) */
int32_t oo_tts_close(uint32_t number);
int32_t oo_tts_close_down(void);
int32_t oo_engine_stop(void);

/* ---- the SDK's single-channel API (TTS_xxx) ----
 * Each is its TTSxxx on channel 0. TTS_Open (also exported as TTS_Init)
 * opens it with the internal device; TTS_Mute's argument is not used;
 * TTS_GetVoices gives the SDK's records, TTS_GetVoicesEx the engine's;
 * TTS_SetAudioMethod takes the SDK's callback, without the channel.
 * (A3s.dll 0x23407CB0 to 0x23408110) */

/* A voice as the SDK's TTSVOICEINFO has it (144 bytes): the engine's
 * record without its prosody scale. */
typedef struct oo_sdk_voice_info {
    uint16_t name[64]; /* +0x00 */
    int32_t pitch;     /* +0x80 */
    int16_t f84;       /* +0x84  the engine's f88 */
    int16_t f86;       /* +0x86  the engine's f8A */
    uint32_t flags;    /* +0x88 */
    uint32_t uid;      /* +0x8C */
} oo_sdk_voice_info;

/* The SDK's audio callback (CLIENTAUDIOFN). */
typedef uint32_t(OO_STDCALL *oo_sdk_audio_fn)(int16_t *pcm, uint32_t n, oo_mark *marks, uint32_t nmarks);

int32_t oo_sdk_open(void);
int32_t oo_sdk_close(void);
int32_t oo_sdk_version(void);
int32_t oo_sdk_config(void);
int32_t oo_sdk_dialog(int32_t a1, int32_t a2, uint32_t pages, int32_t a4, int32_t a5);
int32_t oo_sdk_desc_params(int32_t *count, const oo_param_desc **descs);
int32_t oo_sdk_get_params(int32_t *params);
int32_t oo_sdk_get_param_value(int32_t k, int32_t value, int32_t *out);
int32_t oo_sdk_get_charset(int32_t *count, uint16_t **chars, uint32_t which);
int32_t oo_sdk_mute(uint32_t unused);
int32_t oo_sdk_read_status(int32_t status[2]);
int32_t oo_sdk_ttp(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text, uint16_t **grammar,
                   uint16_t **phonemes, uint16_t **prosody);
int32_t oo_sdk_pts(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes, const uint16_t *phonemes,
                   uint32_t n_prosody, const uint16_t *prosody);
int32_t oo_sdk_get_pros(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes, const uint16_t *phonemes,
                        uint32_t n_prosody, const uint16_t *prosody, uint32_t **durations, uint16_t **pitches);
int32_t oo_sdk_get_units(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                         const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody,
                         struct oo_position **units);
int32_t oo_sdk_append(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text);
int32_t oo_sdk_append_in_context(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text,
                                 uint32_t context, uint32_t end);
int32_t oo_sdk_speak_append(void);
int32_t oo_sdk_speak(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text);
int32_t oo_sdk_inject_params(uint32_t n_params, const oo_tts_param *params);
int32_t oo_sdk_get_voice_data_ptr(const void **data);
int32_t oo_sdk_get_wave_format(oo_wave_format *format);
int32_t oo_sdk_set_wave_format(const oo_wave_format *format);
int32_t oo_sdk_get_audio_method(int32_t *method);
int32_t oo_sdk_set_status(const int32_t status[2]);
int32_t oo_sdk_get_langs(void *count, void *langs);
int32_t oo_sdk_get_voices(int32_t language, uint32_t *count, oo_sdk_voice_info **infos);
int32_t oo_sdk_get_voices_ex(int32_t language, int32_t *count, oo_voice_info **infos);
int32_t oo_sdk_set_audio_method(int32_t method, oo_sdk_audio_fn callback);

/* The channel's callback TTS_SetAudioMethod installs: the SDK's, without
 * the channel; 16 when there is none. (0x234080E0) */
uint32_t OO_STDCALL oo_sdk_audio_callback(uint32_t channel, int16_t *pcm, uint32_t n, oo_mark *marks, uint32_t nmarks);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_API_H */
