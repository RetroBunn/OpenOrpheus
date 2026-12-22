/*
 * exports.c - OpenOrpheus.dll's exports: the original's TTSxxx functions and
 * the SDK's TTS_xxx wrappers, each __stdcall as the original's, calling the
 * engine (src/engine/api.c). exports.def gives them their names and the
 * original's ordinals.
 */
#include "windows_platform.h"

#include "engine/api.h"
#include "engine/channel.h"

int32_t __stdcall oo_export_tts_get_install_desc(const void **desc)
{
    return oo_tts_get_install_desc(desc);
}

int32_t __stdcall oo_export_tts_append(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n,
                                       const uint16_t *text)
{
    return oo_tts_append(number, n_params, params, n, text);
}

int32_t __stdcall oo_export_tts_append_in_context(uint32_t number, uint32_t n_params, const oo_tts_param *params,
                                                  uint32_t n, const uint16_t *text, uint32_t context, uint32_t end)
{
    return oo_tts_append_in_context(number, n_params, params, n, text, context, end);
}

int32_t __stdcall oo_export_tts_close(uint32_t number)
{
    return oo_tts_close(number);
}

int32_t __stdcall oo_export_tts_close_down(void)
{
    return oo_tts_close_down();
}

int32_t __stdcall oo_export_tts_config(void)
{
    return oo_tts_config();
}

int32_t __stdcall oo_export_tts_desc_params(uint32_t number, int32_t *count, const oo_param_desc **descs)
{
    return oo_tts_desc_params(number, count, descs);
}

int32_t __stdcall oo_export_tts_dialog(int32_t a1, int32_t a2, uint32_t pages, int32_t a4, int32_t a5)
{
    return oo_tts_dialog(a1, a2, pages, a4, a5);
}

int32_t __stdcall oo_export_tts_get_audio_method(uint32_t number, int32_t *method)
{
    return oo_tts_get_audio_method(number, method);
}

int32_t __stdcall oo_export_tts_get_charset(uint32_t number, int32_t *count, uint16_t **chars, uint32_t which)
{
    return oo_tts_get_charset(number, count, chars, which);
}

int32_t __stdcall oo_export_tts_get_langs(int32_t *count, const void **langs)
{
    return oo_tts_get_langs(count, langs);
}

int32_t __stdcall oo_export_tts_get_param_value(uint32_t number, int32_t k, int32_t value, int32_t *out)
{
    return oo_tts_get_param_value(number, k, value, out);
}

int32_t __stdcall oo_export_tts_get_params(uint32_t number, int32_t *params)
{
    return oo_tts_get_params(number, params);
}

int32_t __stdcall oo_export_tts_get_pros(uint32_t number, uint32_t n_params, const oo_tts_param *params,
                                         uint32_t n_phonemes, const uint16_t *phonemes, uint32_t n_prosody,
                                         const uint16_t *prosody, uint32_t **durations, uint16_t **pitches)
{
    return oo_tts_get_pros(number, n_params, params, n_phonemes, phonemes, n_prosody, prosody, durations, pitches);
}

int32_t __stdcall oo_export_tts_get_units(uint32_t number, uint32_t n_params, const oo_tts_param *params,
                                          uint32_t n_phonemes, const uint16_t *phonemes, uint32_t n_prosody,
                                          const uint16_t *prosody, oo_position **units)
{
    return oo_tts_get_units(number, n_params, params, n_phonemes, phonemes, n_prosody, prosody, units);
}

int32_t __stdcall oo_export_tts_get_voice_data_ptr(uint32_t number, const void **data)
{
    return oo_tts_get_voice_data_ptr(number, data);
}

int32_t __stdcall oo_export_tts_get_voices(uint32_t number, int32_t language, int32_t *count, oo_voice_info **infos)
{
    return oo_tts_get_voices(number, language, count, infos);
}

int32_t __stdcall oo_export_tts_get_wave_format(uint32_t number, oo_wave_format *format)
{
    return oo_tts_get_wave_format(number, format);
}

int32_t __stdcall oo_export_tts_inject_params(uint32_t number, uint32_t n_params, const oo_tts_param *params)
{
    return oo_tts_inject_params(number, n_params, params);
}

int32_t __stdcall oo_export_tts_mute(uint32_t number)
{
    return oo_tts_mute(number);
}

int32_t __stdcall oo_export_tts_open(uint32_t *number, int32_t method, oo_audio_fn callback)
{
    return oo_tts_open(number, method, callback);
}

int32_t __stdcall oo_export_tts_pts(uint32_t number, uint32_t n_params, const oo_tts_param *params,
                                    uint32_t n_phonemes, const uint16_t *phonemes, uint32_t n_prosody,
                                    const uint16_t *prosody)
{
    return oo_tts_pts(number, n_params, params, n_phonemes, phonemes, n_prosody, prosody);
}

int32_t __stdcall oo_export_tts_read_status(uint32_t number, int32_t *status)
{
    return oo_tts_read_status(number, status);
}

int32_t __stdcall oo_export_tts_set_audio_method(uint32_t number, int32_t method, oo_audio_fn callback)
{
    return oo_tts_set_audio_method(number, method, callback);
}

int32_t __stdcall oo_export_tts_set_status(uint32_t number, const int32_t *status)
{
    return oo_tts_set_status(number, status);
}

int32_t __stdcall oo_export_tts_set_wave_format(uint32_t number, const oo_wave_format *format)
{
    return oo_tts_set_wave_format(number, format);
}

int32_t __stdcall oo_export_tts_speak(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n,
                                      const uint16_t *text)
{
    return oo_tts_speak(number, n_params, params, n, text);
}

int32_t __stdcall oo_export_tts_speak_append(uint32_t number)
{
    return oo_tts_speak_append(number);
}

int32_t __stdcall oo_export_tts_startup(void)
{
    return oo_tts_startup();
}

int32_t __stdcall oo_export_tts_ttp(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n,
                                    const uint16_t *text, uint16_t **grammar, uint16_t **phonemes, uint16_t **prosody)
{
    return oo_tts_ttp(number, n_params, params, n, text, grammar, phonemes, prosody);
}

int32_t __stdcall oo_export_tts_version(oo_version_info *info)
{
    return oo_tts_version(info);
}

int32_t __stdcall oo_export_sdk_append(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text)
{
    return oo_sdk_append(n_params, params, n, text);
}

int32_t __stdcall oo_export_sdk_append_in_context(uint32_t n_params, const oo_tts_param *params, uint32_t n,
                                                  const uint16_t *text, uint32_t context, uint32_t end)
{
    return oo_sdk_append_in_context(n_params, params, n, text, context, end);
}

int32_t __stdcall oo_export_sdk_close(void)
{
    return oo_sdk_close();
}

int32_t __stdcall oo_export_sdk_config(void)
{
    return oo_sdk_config();
}

int32_t __stdcall oo_export_sdk_desc_params(int32_t *count, const oo_param_desc **descs)
{
    return oo_sdk_desc_params(count, descs);
}

int32_t __stdcall oo_export_sdk_dialog(int32_t a1, int32_t a2, uint32_t pages, int32_t a4, int32_t a5)
{
    return oo_sdk_dialog(a1, a2, pages, a4, a5);
}

int32_t __stdcall oo_export_sdk_get_audio_method(int32_t *method)
{
    return oo_sdk_get_audio_method(method);
}

int32_t __stdcall oo_export_sdk_get_charset(int32_t *count, uint16_t **chars, uint32_t which)
{
    return oo_sdk_get_charset(count, chars, which);
}

int32_t __stdcall oo_export_sdk_get_langs(void *count, void *langs)
{
    return oo_sdk_get_langs(count, langs);
}

int32_t __stdcall oo_export_sdk_get_param_value(int32_t k, int32_t value, int32_t *out)
{
    return oo_sdk_get_param_value(k, value, out);
}

int32_t __stdcall oo_export_sdk_get_params(int32_t *params)
{
    return oo_sdk_get_params(params);
}

int32_t __stdcall oo_export_sdk_get_pros(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                                         const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody,
                                         uint32_t **durations, uint16_t **pitches)
{
    return oo_sdk_get_pros(n_params, params, n_phonemes, phonemes, n_prosody, prosody, durations, pitches);
}

int32_t __stdcall oo_export_sdk_get_units(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                                          const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody,
                                          oo_position **units)
{
    return oo_sdk_get_units(n_params, params, n_phonemes, phonemes, n_prosody, prosody, units);
}

int32_t __stdcall oo_export_sdk_get_voice_data_ptr(const void **data)
{
    return oo_sdk_get_voice_data_ptr(data);
}

int32_t __stdcall oo_export_sdk_get_voices(int32_t language, uint32_t *count, oo_sdk_voice_info **infos)
{
    return oo_sdk_get_voices(language, count, infos);
}

int32_t __stdcall oo_export_sdk_get_voices_ex(int32_t language, int32_t *count, oo_voice_info **infos)
{
    return oo_sdk_get_voices_ex(language, count, infos);
}

int32_t __stdcall oo_export_sdk_get_wave_format(oo_wave_format *format)
{
    return oo_sdk_get_wave_format(format);
}

int32_t __stdcall oo_export_sdk_open(void)
{
    return oo_sdk_open();
}

int32_t __stdcall oo_export_sdk_inject_params(uint32_t n_params, const oo_tts_param *params)
{
    return oo_sdk_inject_params(n_params, params);
}

int32_t __stdcall oo_export_sdk_mute(uint32_t unused)
{
    return oo_sdk_mute(unused);
}

int32_t __stdcall oo_export_sdk_pts(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                                    const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody)
{
    return oo_sdk_pts(n_params, params, n_phonemes, phonemes, n_prosody, prosody);
}

int32_t __stdcall oo_export_sdk_read_status(int32_t *status)
{
    return oo_sdk_read_status(status);
}

int32_t __stdcall oo_export_sdk_set_audio_method(int32_t method, oo_sdk_audio_fn callback)
{
    return oo_sdk_set_audio_method(method, callback);
}

int32_t __stdcall oo_export_sdk_set_status(const int32_t *status)
{
    return oo_sdk_set_status(status);
}

int32_t __stdcall oo_export_sdk_set_wave_format(const oo_wave_format *format)
{
    return oo_sdk_set_wave_format(format);
}

int32_t __stdcall oo_export_sdk_speak(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text)
{
    return oo_sdk_speak(n_params, params, n, text);
}

int32_t __stdcall oo_export_sdk_speak_append(void)
{
    return oo_sdk_speak_append();
}

int32_t __stdcall oo_export_sdk_ttp(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text,
                                    uint16_t **grammar, uint16_t **phonemes, uint16_t **prosody)
{
    return oo_sdk_ttp(n_params, params, n, text, grammar, phonemes, prosody);
}

int32_t __stdcall oo_export_sdk_version(void)
{
    return oo_sdk_version();
}
