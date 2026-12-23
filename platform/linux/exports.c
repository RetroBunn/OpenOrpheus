/*
 * exports.c - libopenorpheus.so's functions: the original's TTSxxx and the
 * SDK's TTS_xxx (include/openorpheus/openorpheus.h), each calling the engine
 * (src/engine/api.c), as platform/windows/exports.c does for OpenOrpheus.dll.
 *
 * The engine's state is built when the library is loaded and let go of when
 * the program ends (what the original's runtime and DllMain do), unless the
 * engine's thread still runs then: Windows ends a program's threads first,
 * Linux does not. The library is linked to stay loaded until then.
 */
#include "openorpheus/openorpheus.h"

#include "engine/api.h"
#include "engine/channel.h"
#include "engine/globals.h"
#include "linux_platform.h"

#define EXPORT __attribute__((visibility("default")))

#define SAME(a, b) _Static_assert(sizeof(a) == sizeof(b), "openorpheus.h and the engine's own records")
SAME(TTSPARAM, oo_tts_param);
SAME(TTSPARDESC, oo_param_desc);
SAME(TTSVERSIONINFO, oo_version_info);
SAME(TTSVOICEINFO_EX, oo_voice_info);
SAME(TTSVOICEINFO, oo_sdk_voice_info);
SAME(TTSWAVEFORMAT, oo_wave_format);
SAME(AUCTL, oo_mark);
_Static_assert(sizeof(TTSLANGINFO) == 140, "a language's record");

__attribute__((constructor)) static void library_loaded(void) { oo_engine_load(); }

__attribute__((destructor)) static void library_ended(void)
{
    if (!oo_linux_engine_running()) oo_engine_unload();
}

EXPORT int32_t TTSStartUp(void) { return oo_tts_startup(); }

EXPORT int32_t TTSCloseDown(void) { return oo_tts_close_down(); }

EXPORT int32_t TTSVersion(TTSVERSIONINFO *info) { return oo_tts_version((oo_version_info *)info); }

EXPORT int32_t TTSGetLangs(int32_t *count, const TTSLANGINFO **langs)
{
    return oo_tts_get_langs(count, (const void **)langs);
}

EXPORT int32_t TTSOpen(uint32_t *channel, int32_t method, TTSAUDIOFN callback)
{
    return oo_tts_open(channel, method, (oo_audio_fn)callback);
}

EXPORT int32_t TTSClose(uint32_t channel) { return oo_tts_close(channel); }

EXPORT int32_t TTSGetVoices(uint32_t channel, int32_t language, int32_t *count, TTSVOICEINFO_EX **voices)
{
    return oo_tts_get_voices(channel, language, count, (oo_voice_info **)voices);
}

EXPORT int32_t TTSGetWaveFormat(uint32_t channel, TTSWAVEFORMAT *format)
{
    return oo_tts_get_wave_format(channel, (oo_wave_format *)format);
}

EXPORT int32_t TTSSetWaveFormat(uint32_t channel, const TTSWAVEFORMAT *format)
{
    return oo_tts_set_wave_format(channel, (const oo_wave_format *)format);
}

EXPORT int32_t TTSGetAudioMethod(uint32_t channel, int32_t *method)
{
    return oo_tts_get_audio_method(channel, method);
}

EXPORT int32_t TTSSetAudioMethod(uint32_t channel, int32_t method, TTSAUDIOFN callback)
{
    return oo_tts_set_audio_method(channel, method, (oo_audio_fn)callback);
}

EXPORT int32_t TTSSpeak(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t ntext,
                        const uint16_t *text)
{
    return oo_tts_speak(channel, nparams, (const oo_tts_param *)params, ntext, text);
}

EXPORT int32_t TTSAppend(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t ntext,
                         const uint16_t *text)
{
    return oo_tts_append(channel, nparams, (const oo_tts_param *)params, ntext, text);
}

EXPORT int32_t TTSAppendInContext(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t ntext,
                                  const uint16_t *text, uint32_t begin, uint32_t end)
{
    return oo_tts_append_in_context(channel, nparams, (const oo_tts_param *)params, ntext, text, begin, end);
}

EXPORT int32_t TTSSpeakAppend(uint32_t channel) { return oo_tts_speak_append(channel); }

EXPORT int32_t TTSMute(uint32_t channel) { return oo_tts_mute(channel); }

EXPORT int32_t TTSReadStatus(uint32_t channel, TTSSTATUS *status)
{
    return oo_tts_read_status(channel, (int32_t *)status);
}

EXPORT int32_t TTSSetStatus(uint32_t channel, const TTSSTATUS *status)
{
    return oo_tts_set_status(channel, (const int32_t *)status);
}

EXPORT int32_t TTSDescParams(uint32_t channel, int32_t *count, const TTSPARDESC **descs)
{
    return oo_tts_desc_params(channel, count, (const oo_param_desc **)descs);
}

EXPORT int32_t TTSGetParams(uint32_t channel, int32_t values[20]) { return oo_tts_get_params(channel, values); }

EXPORT int32_t TTSGetParamValue(uint32_t channel, int32_t param, int32_t value, int32_t *kept)
{
    return oo_tts_get_param_value(channel, param, value, kept);
}

EXPORT int32_t TTSInjectParams(uint32_t channel, uint32_t nparams, const TTSPARAM *params)
{
    return oo_tts_inject_params(channel, nparams, (const oo_tts_param *)params);
}

EXPORT int32_t TTSGetCharSet(uint32_t channel, int32_t *count, uint16_t **chars, uint32_t which)
{
    return oo_tts_get_charset(channel, count, chars, which);
}

EXPORT int32_t TTSTTP(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t ntext,
                      const uint16_t *text, uint16_t **grammar, uint16_t **phonemes, uint16_t **prosody)
{
    return oo_tts_ttp(channel, nparams, (const oo_tts_param *)params, ntext, text, grammar, phonemes, prosody);
}

EXPORT int32_t TTSPTS(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes,
                      const uint16_t *phonemes, uint32_t nprosody, const uint16_t *prosody)
{
    return oo_tts_pts(channel, nparams, (const oo_tts_param *)params, nphonemes, phonemes, nprosody, prosody);
}

EXPORT int32_t TTSGetPros(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes,
                          const uint16_t *phonemes, uint32_t nprosody, const uint16_t *prosody, uint32_t **durations,
                          uint16_t **pitches)
{
    return oo_tts_get_pros(channel, nparams, (const oo_tts_param *)params, nphonemes, phonemes, nprosody, prosody,
                           durations, pitches);
}

EXPORT int32_t TTSGetUnits(uint32_t channel, uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes,
                           const uint16_t *phonemes, uint32_t nprosody, const uint16_t *prosody, void **units)
{
    return oo_tts_get_units(channel, nparams, (const oo_tts_param *)params, nphonemes, phonemes, nprosody, prosody,
                            (struct oo_position **)units);
}

EXPORT int32_t TTSGetVoiceDataPtr(uint32_t channel, const void **data)
{
    return oo_tts_get_voice_data_ptr(channel, data);
}

EXPORT int32_t TTSGetInstallDesc(const void **desc) { return oo_tts_get_install_desc(desc); }

EXPORT int32_t TTSConfig(void) { return oo_tts_config(); }

EXPORT int32_t TTSDialog(int32_t a, int32_t b, uint32_t pages, int32_t c, int32_t d)
{
    return oo_tts_dialog(a, b, pages, c, d);
}

EXPORT int32_t TTS_Init(void) { return oo_sdk_open(); }

EXPORT int32_t TTS_Open(void) { return oo_sdk_open(); }

EXPORT int32_t TTS_Close(void) { return oo_sdk_close(); }

EXPORT int32_t TTS_Version(void) { return oo_sdk_version(); }

EXPORT int32_t TTS_Config(void) { return oo_sdk_config(); }

EXPORT int32_t TTS_Dialog(int32_t a, int32_t b, uint32_t pages, int32_t c, int32_t d)
{
    return oo_sdk_dialog(a, b, pages, c, d);
}

EXPORT int32_t TTS_GetLangs(int32_t *count, const TTSLANGINFO **langs)
{
    return oo_sdk_get_langs((void *)count, (void *)langs);
}

EXPORT int32_t TTS_GetVoices(int32_t language, uint32_t *count, TTSVOICEINFO **voices)
{
    return oo_sdk_get_voices(language, count, (oo_sdk_voice_info **)voices);
}

EXPORT int32_t TTS_GetVoicesEx(int32_t language, int32_t *count, TTSVOICEINFO_EX **voices)
{
    return oo_sdk_get_voices_ex(language, count, (oo_voice_info **)voices);
}

EXPORT int32_t TTS_GetWaveFormat(TTSWAVEFORMAT *format) { return oo_sdk_get_wave_format((oo_wave_format *)format); }

EXPORT int32_t TTS_SetWaveFormat(const TTSWAVEFORMAT *format)
{
    return oo_sdk_set_wave_format((const oo_wave_format *)format);
}

EXPORT int32_t TTS_GetAudioMethod(int32_t *method) { return oo_sdk_get_audio_method(method); }

EXPORT int32_t TTS_SetAudioMethod(int32_t method, CLIENTAUDIOFN callback)
{
    return oo_sdk_set_audio_method(method, (oo_sdk_audio_fn)callback);
}

EXPORT int32_t TTS_Speak(uint32_t nparams, const TTSPARAM *params, uint32_t ntext, const uint16_t *text)
{
    return oo_sdk_speak(nparams, (const oo_tts_param *)params, ntext, text);
}

EXPORT int32_t TTS_Append(uint32_t nparams, const TTSPARAM *params, uint32_t ntext, const uint16_t *text)
{
    return oo_sdk_append(nparams, (const oo_tts_param *)params, ntext, text);
}

EXPORT int32_t TTS_AppendInContext(uint32_t nparams, const TTSPARAM *params, uint32_t ntext, const uint16_t *text,
                                   uint32_t begin, uint32_t end)
{
    return oo_sdk_append_in_context(nparams, (const oo_tts_param *)params, ntext, text, begin, end);
}

EXPORT int32_t TTS_SpeakAppend(void) { return oo_sdk_speak_append(); }

EXPORT int32_t TTS_Mute(uint32_t unused) { return oo_sdk_mute(unused); }

EXPORT int32_t TTS_ReadStatus(TTSSTATUS *status) { return oo_sdk_read_status((int32_t *)status); }

EXPORT int32_t TTS_SetStatus(const TTSSTATUS *status) { return oo_sdk_set_status((const int32_t *)status); }

EXPORT int32_t TTS_DescParams(int32_t *count, const TTSPARDESC **descs)
{
    return oo_sdk_desc_params(count, (const oo_param_desc **)descs);
}

EXPORT int32_t TTS_GetParams(int32_t values[20]) { return oo_sdk_get_params(values); }

EXPORT int32_t TTS_GetParamValue(int32_t param, int32_t value, int32_t *kept)
{
    return oo_sdk_get_param_value(param, value, kept);
}

EXPORT int32_t TTS_InjectParams(uint32_t nparams, const TTSPARAM *params)
{
    return oo_sdk_inject_params(nparams, (const oo_tts_param *)params);
}

EXPORT int32_t TTS_GetCharSet(int32_t *count, uint16_t **chars, uint32_t which)
{
    return oo_sdk_get_charset(count, chars, which);
}

EXPORT int32_t TTS_TTP(uint32_t nparams, const TTSPARAM *params, uint32_t ntext, const uint16_t *text,
                       uint16_t **grammar, uint16_t **phonemes, uint16_t **prosody)
{
    return oo_sdk_ttp(nparams, (const oo_tts_param *)params, ntext, text, grammar, phonemes, prosody);
}

EXPORT int32_t TTS_PTS(uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes, const uint16_t *phonemes,
                       uint32_t nprosody, const uint16_t *prosody)
{
    return oo_sdk_pts(nparams, (const oo_tts_param *)params, nphonemes, phonemes, nprosody, prosody);
}

EXPORT int32_t TTS_GetPros(uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes, const uint16_t *phonemes,
                           uint32_t nprosody, const uint16_t *prosody, uint32_t **durations, uint16_t **pitches)
{
    return oo_sdk_get_pros(nparams, (const oo_tts_param *)params, nphonemes, phonemes, nprosody, prosody, durations,
                           pitches);
}

EXPORT int32_t TTS_GetUnits(uint32_t nparams, const TTSPARAM *params, uint32_t nphonemes, const uint16_t *phonemes,
                            uint32_t nprosody, const uint16_t *prosody, void **units)
{
    return oo_sdk_get_units(nparams, (const oo_tts_param *)params, nphonemes, phonemes, nprosody, prosody,
                            (struct oo_position **)units);
}

EXPORT int32_t TTS_GetVoiceDataPtr(const void **data) { return oo_sdk_get_voice_data_ptr(data); }
