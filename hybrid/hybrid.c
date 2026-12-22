/*
 * hybrid.c - run decompiled C inside the original engine.
 *
 * oo_hybrid.dll is loaded into a process that has already loaded the
 * original A3s.dll. oo_hybrid_install() overwrites the entry of each
 * original function that has been decompiled with a jump to the C version,
 * so every caller inside the original uses the new code. The reference
 * corpus then checks each decompiled function against the original
 * output while the rest of the engine is still original code.
 *
 * The original's internal functions mostly use __thiscall (object in ecx).
 * C cannot declare that, so each is wrapped as __fastcall with an unused
 * second register argument: the stack layout and callee cleanup are the
 * same. Windows x86, MSVC only. Built with OO_HYBRID and
 * OO_X87_HARDWARE_STATE, so the x87 model follows the real FPU control word
 * that the original code also changes.
 *
 * This file also provides the host services of src/platform.h, by calling
 * what the original calls (including its own device code).
 *
 * Environment:
 *   OO_HYBRID_DISABLE=name,name,...  skip those patches ("all" skips every one)
 *   OO_HYBRID_SELFTEST=name          perturb that function's output on purpose:
 *                                    the run must NOT match the reference, which
 *                                    proves the C code is in the signal path
 *                                    (supported: biquad_run, channel_emit,
 *                                    channel_tick, resample)
 *   OO_HYBRID_ORIG_CRT=1             the C code calls the original's exp/cos
 *                                    instead of the ports
 */
#include <windows.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio/biquad.h"
#include "audio/fade.h"
#include "audio/g722.h"
#include "audio/resample.h"
#include "audio/tone.h"
#include "common/buffer.h"
#include "common/coverage.h"
#include "common/crtrand.h"
#include "engine/api.h"
#include "engine/block.h"
#include "engine/channel.h"
#include "engine/device.h"
#include "engine/engine.h"
#include "engine/install.h"
#include "engine/lifecycle.h"
#include "engine/output.h"
#include "engine/params.h"
#include "engine/pending.h"
#include "engine/prompts.h"
#include "engine/pump.h"
#include "engine/settings.h"
#include "engine/sfx.h"
#include "engine/voicedata.h"
#include "fp/crtmath.h"
#include "fp/x87.h"
#include "platform.h"
#include "synth/analysis.h"
#include "synth/cursor.h"
#include "synth/formant.h"
#include "synth/fsynth.h"
#include "synth/lunt.h"
#include "synth/parametric.h"
#include "synth/prosody.h"
#include "synth/synth.h"
#include "synth/timing.h"
#include "synth/select.h"
#include "synth/units.h"
#include "synth/utterance.h"
#include "synth/words.h"
#include "text/rules.h"
#include "text/symbols.h"

#define ORIG_IMAGE_BASE 0x23400000u
#define ORIG_TIMESTAMP 0x5498B569u /* A3s.dll 3.06.116.01 */

static uint8_t *g_base;
#define ORIG(va) ((void *)(g_base + ((uint32_t)(va) - ORIG_IMAGE_BASE)))

/* ---- layouts: the objects are shared with original code ------------------- */

#define LAYOUT(type, field, off) typedef char layout_##type##_##field[offsetof(type, field) == (off) ? 1 : -1]
#define SIZE(type, size) typedef char size_##type[sizeof(type) == (size) ? 1 : -1]
LAYOUT(oo_biquad, zero_order, 0x18);
LAYOUT(oo_biquad, rate, 0x30);
LAYOUT(oo_biquad, gain, 0x40);
LAYOUT(oo_biquad, b1, 0x60);
LAYOUT(oo_biquad, w2, 0x70);
LAYOUT(oo_biquad, w1, 0x68);
SIZE(oo_biquad, 0x78);
SIZE(oo_biquad, 0x78);
LAYOUT(oo_tone, bass, 0x78);
LAYOUT(oo_channel, sfx, 0x14);
LAYOUT(oo_channel, sfx18, 0x18);
LAYOUT(oo_channel, sfx_interp, 0x1C);
LAYOUT(oo_channel, sfx_decim, 0x20);
LAYOUT(oo_channel, sfx_buf, 0x2C);
LAYOUT(oo_channel, input, 0x30);
LAYOUT(oo_channel, text, 0x34);
LAYOUT(oo_channel, synth, 0x38);
LAYOUT(oo_channel, fsynth, 0x3C);
LAYOUT(oo_channel, units, 0x48);
LAYOUT(oo_channel, mute, 0x54);
LAYOUT(oo_channel, talking, 0x5C);
LAYOUT(oo_channel, last_mark, 0x60);
LAYOUT(oo_channel, queued_flag, 0x64);
LAYOUT(oo_channel, queued_mark, 0x68);
LAYOUT(oo_channel, device_status, 0x6C);
LAYOUT(oo_channel, tone, 0xB0);
LAYOUT(oo_channel, volume_scale, 0x1A0);
LAYOUT(oo_channel, wave_format, 0x1A4);
LAYOUT(oo_channel, audio_method, 0x1B8);
LAYOUT(oo_channel, index, 0x1BC);
LAYOUT(oo_channel, callback, 0x1C0);
LAYOUT(oo_channel, synthesizing, 0x1C4);
LAYOUT(oo_channel, mode, 0x1C8);
LAYOUT(oo_channel, active_mode, 0x1CC);
LAYOUT(oo_channel, next_mode, 0x1D0);
LAYOUT(oo_channel, warmup, 0x1D4);
LAYOUT(oo_channel, countdown, 0x1D6);
LAYOUT(oo_channel, block, 0x1D8);
LAYOUT(oo_channel, block_count, 0x1764);
LAYOUT(oo_channel, device_marks, 0x1768);
LAYOUT(oo_channel, marks, 0x1DA8);
LAYOUT(oo_channel, pending_marks, 0x2258);
LAYOUT(oo_channel, pending_count, 0x2278);
LAYOUT(oo_channel, out, 0x227C);
LAYOUT(oo_channel, out_count, 0x3808);
LAYOUT(oo_channel, out_full, 0x380C);
LAYOUT(oo_channel, mark_count, 0x3810);
LAYOUT(oo_channel, capacity, 0x3814);
LAYOUT(oo_channel, busy, 0x3818);
LAYOUT(oo_channel, use_mixer, 0x381B);
LAYOUT(oo_channel, device_state, 0x381C);
LAYOUT(oo_channel, t_start, 0x3820);
LAYOUT(oo_channel, t_first_audio, 0x3824);
SIZE(oo_channel, 0x3830);
LAYOUT(oo_unit_queue, busy, 0x2C);
LAYOUT(oo_synth, balance, 0x44E14);
LAYOUT(oo_synth, balance_set, 0x45DC4);
LAYOUT(oo_synth, mark_value, 0x461B0);
LAYOUT(oo_synth, mark_set, 0x47160);
LAYOUT(oo_synth, rate, 0x61A9C);
LAYOUT(oo_synth, f61AAC, 0x61AAC);
LAYOUT(oo_synth, f61AB0, 0x61AB0);
LAYOUT(oo_synth, cursor, 0x61AB8);
LAYOUT(oo_synth, method, 0x61B28);
LAYOUT(oo_synth, pos, 0x61B38);
LAYOUT(oo_synth, samples_a, 0x61B48);
LAYOUT(oo_synth, time_a, 0x61B4C);
LAYOUT(oo_synth, samples_b, 0x61B50);
LAYOUT(oo_synth, time_b, 0x61B54);
LAYOUT(oo_synth, time_b_prev, 0x61B58);
LAYOUT(oo_synth, samples_c, 0x61B60);
LAYOUT(oo_synth, time_c, 0x61B64);
LAYOUT(oo_synth, voice, 0x61B74);
LAYOUT(oo_position, code, 0x02);
LAYOUT(oo_position, flags, 0x04);
LAYOUT(oo_position, place, 0x0E);
LAYOUT(oo_position, parts, 0x28);
LAYOUT(oo_position, part, 0x2C);
LAYOUT(oo_position, f80, 0x80);
LAYOUT(oo_position, w8A, 0x8A);
LAYOUT(oo_position, w98, 0x98);
LAYOUT(oo_position, kind, 0x9C);
LAYOUT(oo_position, level, 0xC4);
LAYOUT(oo_unit_record, peak, 0x00);
LAYOUT(oo_segment, params, 0x04);
LAYOUT(oo_segment, duration, 0x1E);
LAYOUT(oo_position, join, 0x88);
LAYOUT(oo_position, pitch, 0x16);
LAYOUT(oo_position, ratio_num, 0x08);
LAYOUT(oo_position, ratio_den, 0x18);
LAYOUT(oo_position, sfx_pending, 0x84);
LAYOUT(oo_voice_header, encoding, 0x10E);
LAYOUT(oo_voice_header, flags, 0x110);
LAYOUT(oo_voice_header, units, 0x1A0);
LAYOUT(oo_g722, xd, 0x10);
LAYOUT(oo_g722, nbl, 0x70);
LAYOUT(oo_g722, ilb, 0xD4);
LAYOUT(oo_g722, nbh, 0x154);
LAYOUT(oo_g722, qm6, 0x174);
LAYOUT(oo_g722, qm4, 0x284);
LAYOUT(oo_g722, low, 0x2C4);
LAYOUT(oo_g722, high, 0x36C);
SIZE(oo_g722, 0x414);
SIZE(oo_g722_band, 0xA8);
LAYOUT(oo_unit_record, params, 0x02);
LAYOUT(oo_unit_record, start, 0x20);
LAYOUT(oo_unit_record, length, 0x22);
LAYOUT(oo_segment, link, 0x30);
SIZE(oo_segment, 0x38);
LAYOUT(oo_unit_cache, count, 0x04);
LAYOUT(oo_unit_cache, max_size, 0x08);
LAYOUT(oo_unit_cache, next, 0x0C);
LAYOUT(oo_unit_cache_entry, size, 0x04);
LAYOUT(oo_unit_cache_entry, data, 0x08);
SIZE(oo_unit_cache_entry, 0x0C);
LAYOUT(oo_voice_header, segment_count, 0x12C);
LAYOUT(oo_voice_header, data_size, 0x134);
LAYOUT(oo_voice_header, segments, 0x19C);
LAYOUT(oo_voice_header, data, 0x1AC);
LAYOUT(oo_voice_header, unit_header, 0x1B4);
LAYOUT(oo_position, segment, 0xA0);
LAYOUT(oo_position, first_sample, 0xA8);
LAYOUT(oo_position, unit_count, 0xBC);
LAYOUT(oo_synth, unit_pos, 0xBF68);
LAYOUT(oo_synth, no_units, 0xBF99);
LAYOUT(oo_synth, unit_decim, 0xBFB0);
LAYOUT(oo_synth, unit_interp, 0xBFB4);
LAYOUT(oo_synth, unit_buf, 0xBFB8);
LAYOUT(oo_synth, cache, 0x11730);
LAYOUT(oo_synth, decoder, 0x11738);
SIZE(oo_unit_record, 0x24);
LAYOUT(oo_position, join, 0x88);
LAYOUT(oo_position, unit, 0xA4);
LAYOUT(oo_position, kind, 0x9C);
SIZE(oo_position, 0xCC);
LAYOUT(oo_synth, unit_index, 0xBF50);
LAYOUT(oo_synth, level, 0xBFA0);
LAYOUT(oo_synth, overlap, 0x12240);
LAYOUT(oo_synth, overlap_prev, 0x12D08);
LAYOUT(oo_synth, overlap_next, 0x12D0C);
LAYOUT(oo_synth, unit_filter, 0x12D88);
LAYOUT(oo_synth, positions, 0x12E04);
LAYOUT(oo_synth, unit_params, 0x61B7C);
LAYOUT(oo_synth, tracks, 0x00);
LAYOUT(oo_synth, first_block, 0x116FC);
LAYOUT(oo_synth, last_block, 0x116FD);
LAYOUT(oo_synth, shape, 0x61B0C);
LAYOUT(oo_synth, end_time, 0x61B5C);
LAYOUT(oo_shape, shift, 0x10);
LAYOUT(oo_shape, level, 0x14);
LAYOUT(oo_shape, source, 0x18);
SIZE(oo_shape, 0x1C);
LAYOUT(oo_tracks, end, 0x0C);
LAYOUT(oo_tracks, after, 0x20);
LAYOUT(oo_tracks, state, 0x54);
LAYOUT(oo_tracks, attack_ms, 0x88);
LAYOUT(oo_tracks, release_ms, 0xC4);
LAYOUT(oo_tracks, start, 0xE2);
LAYOUT(oo_tracks, target, 0x100);
LAYOUT(oo_tracks, final, 0x11E);
LAYOUT(oo_tracks, out, 0x13C);
LAYOUT(oo_voice_header, source_count, 0x290);
LAYOUT(oo_voice_header, sources, 0x294);

SIZE(oo_source, 12);
LAYOUT(oo_source, pulse, 8);
/* the original's object, then OpenOrpheus's own fields (src/synth/fsynth.h) */
LAYOUT(oo_fsynth, prev_params, 0x785C4);
LAYOUT(oo_fsynth, exact, 0x785E8);
SIZE(oo_res_tables, 24);
LAYOUT(oo_res_tables, a2, 4);
LAYOUT(oo_res_tables, cos_count, 8);
LAYOUT(oo_res_tables, r, 16);
LAYOUT(oo_res_tables, refs, 20);
SIZE(oo_fsettings, 0xBC);
SIZE(oo_window, 8);
LAYOUT(oo_window, refs, 4);
/* what the channel's destructor frees */
LAYOUT(oo_channel, text_lang, 0x00);
LAYOUT(oo_channel, text_lang700, 0x04);
LAYOUT(oo_channel, text_header, 0x08);
LAYOUT(oo_channel, text_voice, 0x0C);
LAYOUT(oo_channel, synth_voice, 0x10);
LAYOUT(oo_channel, f50, 0x50);
SIZE(oo_channel_aux, 0xB9C);
LAYOUT(oo_channel_aux, descs, 0xA00);
LAYOUT(oo_channel_aux, fB40, 0xB40);
SIZE(oo_param_desc, 16);
LAYOUT(oo_param_desc, name, 0xC);
SIZE(oo_wave_format, 20);
LAYOUT(oo_wave_format, rate, 4);
LAYOUT(oo_wave_format, bits, 0xE);
LAYOUT(oo_wave_format, extra, 0x10);
LAYOUT(oo_channel, aux, 0x24);
LAYOUT(oo_channel, sfx_mem, 0x28);
LAYOUT(oo_channel, charset, 0x40);
LAYOUT(oo_channel, voice_infos, 0x44);
LAYOUT(oo_voice_entry, voice_name, 0x68);
LAYOUT(oo_voice_list, f008, 0x08);
LAYOUT(oo_voice_list, buf, 0x21C);
LAYOUT(oo_voice_list, f010, 0x10);
LAYOUT(oo_voice_entry, flags, 0xE8);
LAYOUT(oo_voice_entry, shape, 0xF4);
LAYOUT(oo_shape, f08, 0x08);
LAYOUT(oo_shape, f0C, 0x0C);
LAYOUT(oo_voice_info, flags, 0x8C);
LAYOUT(oo_sdk_voice_info, uid, 0x8C);
LAYOUT(oo_channel, text2, 0x4C);
LAYOUT(oo_channel, lock, 0x58);
LAYOUT(oo_channel, bufs, 0x80);
LAYOUT(oo_channel, buf_data, 0x98);
LAYOUT(oo_channel_aux, fB44, 0xB44);
LAYOUT(oo_channel_aux, fB48, 0xB48);
SIZE(oo_buffer, 16);
LAYOUT(oo_buffer, bytes, 0xC);
LAYOUT(oo_list, count, 0x10);
SIZE(oo_sym, 20);
LAYOUT(oo_sym, flags, 0x04);
LAYOUT(oo_sym, voice_key, 0x08);
LAYOUT(oo_sym, f12, 0x12);
SIZE(oo_symbol, 0x60);
LAYOUT(oo_symbol, header, 0x04);
LAYOUT(oo_symbol, voice, 0x0C);
LAYOUT(oo_symbol, buf14, 0x14);
LAYOUT(oo_symbol, syms, 0x1C);
LAYOUT(oo_symbol, list, 0x24);
LAYOUT(oo_symbol, params, 0x28);
LAYOUT(oo_symbol, aux, 0x2C);
LAYOUT(oo_symbol, cur, 0x34);
LAYOUT(oo_symbol, pending, 0x40);
LAYOUT(oo_symbol, letter, 0x44);
LAYOUT(oo_symbol, rules, 0x30);
LAYOUT(oo_symbol, reserved, 0x3C);
LAYOUT(oo_symbol, acc_count, 0x48);
LAYOUT(oo_char_table, entries, 8);
LAYOUT(oo_symbol, space, 0x4A);
LAYOUT(oo_symbol, voice_key, 0x4C);
LAYOUT(oo_symbol, kind, 0x54);
LAYOUT(oo_symbol, f58, 0x58);
LAYOUT(oo_symbol, f5C, 0x5C);
SIZE(oo_text_queue, 0x3C);
LAYOUT(oo_text_queue, f04, 0x04);
LAYOUT(oo_text_queue, stage, 0x08);
LAYOUT(oo_unit_queue, busy, 0x2C);
LAYOUT(oo_sfx_source, samples_buf, 0x08);
LAYOUT(oo_sfx_source, lengths_buf, 0x0C);
SIZE(oo_effects, 0x2A0);
LAYOUT(oo_effects, files_buf, 0x20);
LAYOUT(oo_effects, views_buf, 0x28);
LAYOUT(oo_effects, files, 0x2C);
LAYOUT(oo_effects, maps, 0x30);
LAYOUT(oo_effects, views, 0x34);
LAYOUT(oo_effects, beep, 0x294);
LAYOUT(oo_effects, silence_buf, 0x298);
LAYOUT(oo_effects, filters, 0x38);
LAYOUT(oo_effects, beep_buf, 0x290);
LAYOUT(oo_effects, silence, 0x29C);
LAYOUT(oo_synth, changes, 0x0C);
LAYOUT(oo_synth, parts, 0x2774);
LAYOUT(oo_synth, hist, 0xBFA4);
SIZE(oo_history, 0x10);
SIZE(oo_list, 0x34);
LAYOUT(oo_list, rd_item, 0x14);
LAYOUT(oo_list, wr_pos, 0x20);
LAYOUT(oo_list, item_count, 0x24);
SIZE(oo_rule_parts, 28);
LAYOUT(oo_rule_parts, after2, 0x18);
LAYOUT(oo_list, busy, 0x2C);
LAYOUT(oo_list, initial, 0x30);
SIZE(oo_synth_slot, 20);
LAYOUT(oo_synth_slot, f8, 8);
LAYOUT(oo_synth_slot, w12, 0x12);
LAYOUT(oo_synth, phonemes, 0x04);
LAYOUT(oo_synth, aux, 0x10);
LAYOUT(oo_synth, slots, 0x14);
SIZE(oo_pitch, 0x12F4);
LAYOUT(oo_pitch, question, 0x12E4);
LAYOUT(oo_pitch, prev_ending, 0x12F0);
SIZE(oo_contour, 0x44);
LAYOUT(oo_synth, contours, 0x3A70);
LAYOUT(oo_synth, lengthen, 0xBF40);
LAYOUT(oo_synth, seek_span, 0xBF80);
LAYOUT(oo_synth, seek_scale, 0xBF94);
LAYOUT(oo_synth, by_time, 0xBF98);
LAYOUT(oo_synth, first_half, 0xBF9D);
LAYOUT(oo_synth, f116F8, 0x116F8);
LAYOUT(oo_synth, overrun, 0x11700);
LAYOUT(oo_synth, sfx, 0x11710);
LAYOUT(oo_synth, phon, 0x11718);
LAYOUT(oo_synth, word_next, 0x1172C);
LAYOUT(oo_synth, dc_filter, 0x12D10);
LAYOUT(oo_synth, unit_filter_gain, 0x12E00);
LAYOUT(oo_synth, staged, 0x4754C);
LAYOUT(oo_synth, staged_balance, 0x606EC);
LAYOUT(oo_synth, staged_balance_set, 0x60ECC);
LAYOUT(oo_synth, staged_mark_value, 0x610C4);
LAYOUT(oo_synth, staged_mark_set, 0x618A4);
LAYOUT(oo_synth, slot_count, 0x61AA0);
LAYOUT(oo_synth, events, 0x61AB4);
LAYOUT(oo_synth, marks, 0x1170C);
LAYOUT(oo_synth, words, 0x08);
LAYOUT(oo_position, place2, 0x1E);
LAYOUT(oo_position, stress, 0x0A);
LAYOUT(oo_position, tone, 0x0C);
LAYOUT(oo_position, word_f08, 0x10);
LAYOUT(oo_position, word_f04, 0x12);
LAYOUT(oo_synth, param_values, 0x61ABC);
LAYOUT(oo_synth, part, 0x61B30);
LAYOUT(oo_synth, next_pos, 0x61B3C);
LAYOUT(oo_synth, lang_data, 0x61B70);
LAYOUT(oo_synth, voice_slot, 0x61B78);
SIZE(oo_tracks, 0x15C);
LAYOUT(oo_tracks, next_end, 0x10);
SIZE(oo_tree, 0x38);
LAYOUT(oo_tree, link_put, 0x18);
LAYOUT(oo_tree, node_cap, 0x2C);
LAYOUT(oo_tree, links, 0x30);
LAYOUT(oo_tree, nodes, 0x34);
SIZE(oo_tree_node, 32);
SIZE(oo_tree_link, 12);
LAYOUT(oo_tree_node, parent, 0x18);
LAYOUT(oo_tree_node, cand, 0x14);
SIZE(oo_search, 12);
SIZE(oo_language_rec, 140);
LAYOUT(oo_language_rec, version, 0x84);
SIZE(oo_language_list, 8 + 100 * 140);
LAYOUT(oo_synth, search, 0xBF44);
LAYOUT(oo_position, cost_target, 0xAC);
LAYOUT(oo_position, cost_join, 0xB8);
LAYOUT(oo_synth_part, phonemes, 0x0C);
LAYOUT(oo_synth_part, ph_flags, 0x14);
LAYOUT(oo_synth_part, ph_ms, 0x1C);
LAYOUT(oo_synth_part, ph_units, 0x24);
LAYOUT(oo_synth_part, units, 0x28);
LAYOUT(oo_synth_part, duration, 0x2C);
LAYOUT(oo_synth_part, unit, 0x38);
LAYOUT(oo_synth_part, tone, 0x3C);
LAYOUT(oo_synth_part, contour, 0x40);
SIZE(oo_synth_part, 0x84);
SIZE(oo_part_unit, 16);
SIZE(oo_contour, 68);
SIZE(oo_pitch_info, 8);
LAYOUT(oo_contour, end_level, 0x08);
LAYOUT(oo_contour, no_clamp, 0x14);
LAYOUT(oo_contour, dur, 0x30);
LAYOUT(oo_pitch_info, final, 0x06);
LAYOUT(oo_tracks, rec, 0x14);
LAYOUT(oo_tracks, cur, 0x04);
LAYOUT(oo_tracks, hold_ms, 0xA6);
LAYOUT(oo_track_rec, target, 0x02);
LAYOUT(oo_track_rec, base, 0x1C);
LAYOUT(oo_track_rec, percent, 0x36);
LAYOUT(oo_track_rec, own_ms, 0x50);
LAYOUT(oo_track_rec, other_ms, 0x6A);
SIZE(oo_track_rec, 132);
LAYOUT(oo_segment, w1C, 0x1C);
LAYOUT(oo_segment, unit, 0x2C);
LAYOUT(oo_segment, unit_count, 0x34);
LAYOUT(oo_position, w06, 0x06);
LAYOUT(oo_position, seek_ms, 0xC0);
LAYOUT(oo_synth, seek_t1, 0xBF88);
LAYOUT(oo_synth, seek_dt, 0xBF8C);
LAYOUT(oo_synth, seg_after_space, 0xBF9B);
LAYOUT(oo_synth, pos_after_space, 0xBF9C);
LAYOUT(oo_synth, next_part, 0x61B34);
LAYOUT(oo_shape, prosody_scale, 0x04);
SIZE(oo_shape, 0x1C);
SIZE(oo_g722_enc, 0x464);
LAYOUT(oo_decoder, enc, 0x18);
LAYOUT(oo_decoder, g722, 0x47C);
LAYOUT(oo_dec_store, d200, 0x200);
LAYOUT(oo_dec_store, w20C, 0x20C);
LAYOUT(oo_dec_store, w214, 0x214);
LAYOUT(oo_voice_entry, shape, 0xF4);
LAYOUT(oo_voice_entry, method, 0x110);
LAYOUT(oo_channel_aux, params, 0xB4C);
SIZE(oo_synth_part, 0x84);
LAYOUT(oo_synth_part, buf34, 0x34);
SIZE(oo_unit_cache, 16);
SIZE(oo_unit_cache_entry, 12);
SIZE(oo_decoder, 0xB08);
LAYOUT(oo_decoder, d010, 0x10);
LAYOUT(oo_decoder, store, 0x890);
LAYOUT(oo_decoder, aux, 0xAB0);
LAYOUT(oo_decoder, count1, 0xAD0);
LAYOUT(oo_decoder, memAD8, 0xAD8);
LAYOUT(oo_decoder, table1, 0xAE4);
LAYOUT(oo_decoder, memAF0, 0xAF0);
LAYOUT(oo_decoder, dAF8, 0xAF8);
LAYOUT(oo_decoder, frame, 0xB04);
LAYOUT(oo_decoder, wAEC, 0xAEC);
LAYOUT(oo_dec_entry, w0A, 0x0A);
LAYOUT(oo_dec_entry, d, 0x00);
LAYOUT(oo_dec_entry, a, 0x0C);
SIZE(oo_dec_entry, 0x18);
SIZE(oo_prompt, 8);
SIZE(oo_product, 0x54C);
LAYOUT(oo_product, location, 0x134);
LAYOUT(oo_product, language, 0x33C);
LAYOUT(oo_product, beta, 0x348);
LAYOUT(oo_product, user, 0x34C);
LAYOUT(oo_product, company, 0x44C);
SIZE(oo_install_desc, 0x76C);
LAYOUT(oo_install_desc, status, 0x08);
LAYOUT(oo_install_desc, from_store, 0x0C);
LAYOUT(oo_install_desc, evaluation, 0x0E);
LAYOUT(oo_install_desc, expired, 0x11);
LAYOUT(oo_install_desc, folder, 0x12);
LAYOUT(oo_install_desc, product, 0x220);
SIZE(oo_dec_store, 0x220);
LAYOUT(oo_dec_store, aux, 0x210);
LAYOUT(oo_dec_store, mem218, 0x218);
SIZE(oo_dec_aux, 0x20);
LAYOUT(oo_dec_aux, x, 0x08);
LAYOUT(oo_dec_aux, c, 0x18);
LAYOUT(oo_dec_entry, count, 0x08);
LAYOUT(oo_dec_entry, b, 0x10);
LAYOUT(oo_position, mem7C, 0x7C);
LAYOUT(oo_voice_header, extra, 0x1B0);
SIZE(oo_file_view, 16);
SIZE(oo_cached_file, 0x224);
LAYOUT(oo_cached_file, view, 0x208);
LAYOUT(oo_cached_file, users, 0x218);
LAYOUT(oo_cached_file, id, 0x21C);
LAYOUT(oo_cached_file, mapped, 0x220);
SIZE(oo_voice_entry, 0x11C);
LAYOUT(oo_voice_entry, lang, 0x02);
LAYOUT(oo_voice_entry, file, 0x08);
LAYOUT(oo_voice_entry, index, 0x10);
LAYOUT(oo_voice_entry, header, 0x114);
LAYOUT(oo_voice_entry, lang_data, 0x118);
LAYOUT(oo_voice_entry, idle, 0x0C);
LAYOUT(oo_voice_entry, name, 0x14);
SIZE(oo_voice_list, 0x224);
LAYOUT(oo_voice_list, count, 0x04);
LAYOUT(oo_voice_list, folder, 0x14);
LAYOUT(oo_voice_list, entries, 0x220);
SIZE(oo_voice_header, 0x30C);
LAYOUT(oo_voice_header, revision, 0x100);
LAYOUT(oo_voice_header, gender, 0x108);
LAYOUT(oo_voice_header, pitch, 0x114);
LAYOUT(oo_voice_header, uid, 0x124);
LAYOUT(oo_voice_header, uhdr_count, 0x128);
LAYOUT(oo_voice_header, unit_count, 0x130);
LAYOUT(oo_voice_header, pho_scale, 0x138);
LAYOUT(oo_voice_header, pro_scale, 0x150);
LAYOUT(oo_voice_header, anl_scale, 0x160);
LAYOUT(oo_voice_header, npho, 0x184);
LAYOUT(oo_voice_header, weight, 0x190);
LAYOUT(oo_voice_header, lcnd, 0x194);
LAYOUT(oo_voice_header, uhdr, 0x198);
LAYOUT(oo_voice_header, puls, 0x1A4);
LAYOUT(oo_voice_header, spkr, 0x1A8);
LAYOUT(oo_voice_header, stva, 0x1B8);
LAYOUT(oo_voice_header, stvp, 0x1F8);
LAYOUT(oo_voice_header, lunt, 0x238);
LAYOUT(oo_voice_header, tpit, 0x278);
LAYOUT(oo_voice_header, tton, 0x280);
LAYOUT(oo_voice_header, tdur, 0x28C);
LAYOUT(oo_voice_header, spkr_count0, 0x2F4);
LAYOUT(oo_voice_header, spkr1, 0x300);
LAYOUT(oo_voice_header, spkr2, 0x308);
SIZE(oo_source, 12);
SIZE(oo_rule_table, 0x40);
LAYOUT(oo_rule_table, count0, 0x18);
LAYOUT(oo_rule_table, after0, 0x24);
LAYOUT(oo_rule_table, count2, 0x34);
SIZE(oo_file_header, 0x7C);
LAYOUT(oo_file_header, version, 0x74);
SIZE(oo_char_table, 12);
SIZE(oo_language_data, 0x34C);
LAYOUT(oo_language_data, rules, 0x7C);
LAYOUT(oo_language_data, chars, 0x2BC);
LAYOUT(oo_fsynth, noise, 0x10000);
LAYOUT(oo_fsynth, voice, 0x15630);
LAYOUT(oo_fsynth, pulses, 0x1AC60);
LAYOUT(oo_fsynth, work, 0x304F0);
LAYOUT(oo_fsynth, out, 0x35B20);
LAYOUT(oo_fsynth, chunk_vals, 0x3B150);
LAYOUT(oo_fsynth, band, 0x3DC48);
LAYOUT(oo_fsynth, bw_table, 0x68DC8);
LAYOUT(oo_fsynth, pitch_class, 0x6A0EC);
LAYOUT(oo_fsynth, chunk_len, 0x6A538);
LAYOUT(oo_fsynth, n, 0x6A984);
LAYOUT(oo_fsynth, chunk_count, 0x6A988);
LAYOUT(oo_fsynth, mode, 0x6A98C);
LAYOUT(oo_fsynth, noise_gain, 0x6A99C);
LAYOUT(oo_fsynth, burst, 0x6A9A0);
LAYOUT(oo_fsynth, burst_value, 0x6A9A4);
LAYOUT(oo_fsynth, burst_len, 0x6A9A8);
LAYOUT(oo_fsynth, burst_pos, 0x6A9AC);
LAYOUT(oo_fsynth, source, 0x6A9B4);
LAYOUT(oo_fsynth, source_1, 0x6A9B8);
LAYOUT(oo_fsynth, f6A9C0, 0x6A9C0);
LAYOUT(oo_fsynth, source_2, 0x6A9C8);
LAYOUT(oo_fsynth, pulse_len, 0x6A9CC);
LAYOUT(oo_fsynth, pulse_end, 0x6A9D0);
LAYOUT(oo_fsynth, pulse, 0x6A9D4);
LAYOUT(oo_fsynth, shape, 0x6A9D8);
LAYOUT(oo_fsynth, band_gain, 0x6A9E0);
LAYOUT(oo_fsynth, f6AA08, 0x6AA08);
LAYOUT(oo_fsynth, settings, 0x6AA10);
LAYOUT(oo_fsynth, amp, 0x6AA14);
LAYOUT(oo_fsynth, mix, 0x6AB14);
LAYOUT(oo_fsynth, high_f, 0x6AB94);
LAYOUT(oo_fsynth, high_hi, 0x6ABD4);
LAYOUT(oo_fsynth, bq, 0x6ABE8);
LAYOUT(oo_fsynth, high_count, 0x6C178);
LAYOUT(oo_fsynth, params, 0x6C17C);
LAYOUT(oo_fsynth, threshold, 0x6C19A);
LAYOUT(oo_fsynth, changed, 0x6C1B8);
LAYOUT(oo_fsynth, track_extra, 0x6C1D8);
LAYOUT(oo_fsynth, track, 0x6CA70);
LAYOUT(oo_fsynth, voicing, 0x74B58);
LAYOUT(oo_fsynth, phase, 0x74B60);
LAYOUT(oo_fsynth, pulse_acc, 0x74B68);
LAYOUT(oo_fsynth, carry, 0x74B78);
LAYOUT(oo_fsynth, shape_pos, 0x74B84);
LAYOUT(oo_fsynth, pulse_pos, 0x74B80);
LAYOUT(oo_fsynth, decim_phase, 0x74B88);
LAYOUT(oo_fsynth, unvoiced, 0x74B8C);
LAYOUT(oo_fsynth, full_voice, 0x74B8E);
LAYOUT(oo_fsynth, overlap_len, 0x74B90);
LAYOUT(oo_fsynth, overlap, 0x74B98);
LAYOUT(oo_fsynth, tail, 0x75660);
LAYOUT(oo_fsynth, tail_chunks, 0x78178);
LAYOUT(oo_fsynth, prev_params, 0x785C4);
LAYOUT(oo_synth, pitch, 0x277C);
LAYOUT(oo_pitch, ratio, 0x04);
LAYOUT(oo_pitch, center, 0x12C4);
LAYOUT(oo_pitch, declination, 0x12DC);
LAYOUT(oo_pitch, contour_value, 0x12E0);
LAYOUT(oo_pitch_info, range, 0x04);
LAYOUT(oo_contour, value0, 0x0C);
LAYOUT(oo_contour, no_clamp, 0x14);
LAYOUT(oo_contour, count, 0x18);
LAYOUT(oo_contour, value, 0x1C);
LAYOUT(oo_contour, dur, 0x30);
LAYOUT(oo_position, level, 0xC4);
LAYOUT(oo_position, start, 0xC8);
LAYOUT(oo_synth, unit_a, 0xBF54);
LAYOUT(oo_synth, unit_b, 0xBF58);
LAYOUT(oo_synth, weight_a, 0xBF5C);
LAYOUT(oo_synth, weight_b, 0xBF5E);
LAYOUT(oo_synth, unit_state, 0xBF60);
LAYOUT(oo_synth, unit_last, 0xBF64);
LAYOUT(oo_synth, prev_unit, 0xBF6C);
LAYOUT(oo_synth, unit_stop1, 0xBF70);
LAYOUT(oo_synth, unit_stop2, 0xBF74);
LAYOUT(oo_synth, seek_start, 0xBF78);
LAYOUT(oo_synth, seek_until, 0xBF7C);
LAYOUT(oo_synth, seek_t0, 0xBF84);
LAYOUT(oo_synth, seek_rate, 0xBF90);
LAYOUT(oo_synth, period_us, 0x11704);
LAYOUT(oo_synth, f61AA8, 0x61AA8);
LAYOUT(oo_synth, f61B40, 0x61B40);
LAYOUT(oo_synth, contour, 0x61B44);
LAYOUT(oo_synth, seek_end, 0x61B68);
LAYOUT(oo_synth, seek_time, 0x61B6C);
LAYOUT(oo_sfx_source, count, 0x02);
LAYOUT(oo_sfx_source, pos, 0x04);
LAYOUT(oo_sfx_source, samples, 0x10);
LAYOUT(oo_sfx_source, lengths, 0x14);
LAYOUT(oo_sfx_source, queue_buf, 0x18);
LAYOUT(oo_sfx_source, queue, 0x1C);
LAYOUT(oo_interpolator, phase_taps, 0x04);
LAYOUT(oo_interpolator, coef, 0x08);
LAYOUT(oo_interpolator, hist, 0x0C);
LAYOUT(oo_interpolator, outs, 0x10);
LAYOUT(oo_interpolator, up, 0x14);
LAYOUT(oo_interpolator, factor, 0x18);
SIZE(oo_interpolator, 0x1C);
LAYOUT(oo_decimator, coef, 0x04);
LAYOUT(oo_decimator, hist, 0x08);
LAYOUT(oo_decimator, down, 0x0C);
LAYOUT(oo_decimator, factor, 0x10);
SIZE(oo_decimator, 0x14);
LAYOUT(oo_synth, pending, 0x61AA4);
LAYOUT(oo_synth, flag61AB5, 0x61AB5);
LAYOUT(oo_synth, state61B2C, 0x61B2C);
LAYOUT(oo_text_input, pending, 0x40);
LAYOUT(oo_text_input, held_count, 0x50);
LAYOUT(oo_text_input, held_flags, 0x52);
LAYOUT(oo_synth, params, 0x61B9C);
SIZE(oo_mark, 12);
SIZE(oo_device_mark, 16);
SIZE(oo_pending_mark, 16);
SIZE(oo_settings, 0x41C);
LAYOUT(oo_synth, hist, 0xBFA4);
LAYOUT(oo_synth, unit_buf, 0xBFB8);
LAYOUT(oo_synth, unit_filter, 0x12D88);
LAYOUT(oo_settings, wave_device, 0x21C);
SIZE(oo_device_list, 0x142C);
LAYOUT(oo_device_list, caps, 0x1404);

/* ---- host services (src/platform.h) ---------------------------------------- */

uint32_t oo_plat_ticks(void) { return GetTickCount(); }

void oo_plat_debug(const char *text) { OutputDebugStringA(text); }

int64_t oo_plat_time(void) { return ((int64_t(__cdecl *)(int64_t *))ORIG(0x2342C4AA))(NULL); /* _time64 */ }

void *oo_plat_new(uint32_t size) { return ((void *(__cdecl *)(uint32_t))ORIG(0x2342ABE2))(size); /* operator new */ }

void oo_plat_free(void *p) { ((void(__cdecl *)(void *))ORIG(0x2342AB7A))(p); /* free */ }

void *oo_plat_malloc(uint32_t size) { return ((void *(__cdecl *)(uint32_t))ORIG(0x2342C7F9))(size); /* malloc */ }

void *oo_plat_realloc(void *p, uint32_t size)
{
    return ((void *(__cdecl *)(void *, uint32_t))ORIG(0x2342C516))(p, size); /* realloc */
}

void *oo_plat_find(const uint16_t *path, uint8_t *is_dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((LPCWSTR)path, &fd);
    *is_dir = (uint8_t)(h != INVALID_HANDLE_VALUE && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY));
    return h == INVALID_HANDLE_VALUE ? OO_NO_HANDLE : (void *)h;
}

void oo_plat_find_close(void *find) { FindClose((HANDLE)find); }

void *oo_plat_find_first(const uint16_t *pattern, uint32_t *attributes, uint16_t name[260])
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((LPCWSTR)pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return OO_NO_HANDLE;
    *attributes = fd.dwFileAttributes;
    memcpy(name, fd.cFileName, sizeof fd.cFileName);
    return (void *)h;
}

uint8_t oo_plat_find_next(void *find, uint32_t *attributes, uint16_t name[260])
{
    WIN32_FIND_DATAW fd;
    if (!FindNextFileW((HANDLE)find, &fd)) return 0;
    *attributes = fd.dwFileAttributes;
    memcpy(name, fd.cFileName, sizeof fd.cFileName);
    return 1;
}

uint8_t oo_plat_read(void *file, void *buf, uint32_t n, uint32_t *got)
{
    DWORD read = 0;
    const BOOL ok = ReadFile((HANDLE)file, buf, n, &read, NULL);
    *got = read;
    if (!ok) GetLastError(); /* as the original does */
    return (uint8_t)(ok != 0);
}

void *oo_plat_create(const uint16_t *path)
{
    return CreateFileW((LPCWSTR)path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

uint8_t oo_plat_write(void *file, const void *buf, uint32_t n, uint32_t *written)
{
    DWORD done = 0;
    const BOOL ok = WriteFile((HANDLE)file, buf, n, &done, NULL);
    *written = done;
    return (uint8_t)(ok != 0);
}

void oo_plat_delete(const uint16_t *path) { DeleteFileW((LPCWSTR)path); }

void *oo_plat_lock_new(void)
{
    void *cs = oo_plat_new(0x18);
    InitializeCriticalSection((LPCRITICAL_SECTION)cs); /* as the original does, even with none */
    return cs;
}

void oo_plat_lock_delete(void *lock)
{
    DeleteCriticalSection((LPCRITICAL_SECTION)lock);
    oo_plat_free(lock);
}

/* The settings store: the original's key, by the name it never sets (NULL), which opens
 * HKEY_CURRENT_USER itself. */
void *oo_plat_settings_open(void)
{
    HKEY key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, *(LPCWSTR *)ORIG(0x2347D6EC), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return NULL;
    return key;
}
int32_t oo_plat_settings_query(void *store, const uint16_t *name, void *data, uint32_t *size)
{
    DWORD n = *size;
    const LSTATUS r = RegQueryValueExW((HKEY)store, (LPCWSTR)name, NULL, NULL, (LPBYTE)data, &n);
    *size = n;
    return (int32_t)r;
}
void oo_plat_settings_close(void *store) { RegCloseKey((HKEY)store); }

/* the original's helper, which also gives up on a path that fills its room */
uint8_t oo_plat_engine_folder(uint16_t path[260])
{
    return ((uint8_t(__cdecl *)(HMODULE, uint16_t *))ORIG(0x23424970))(*(HMODULE *)ORIG(0x2346E504), path);
}

/* %APPDATA%\Orpheus, as the original makes it. SHGetFolderPathW goes through
 * A3s.dll's own import, which the harness redirects to a folder of its own: called
 * from here directly it would give the real one, the user's Orpheus settings. */
uint8_t oo_plat_user_folder(uint16_t path[262])
{
    typedef HRESULT(WINAPI * get_folder_fn)(HWND, int, HANDLE, DWORD, LPWSTR);
    const get_folder_fn get_folder = *(get_folder_fn *)ORIG(0x23441204);
    if (get_folder(NULL, 0x801A, NULL, 0, (LPWSTR)path) < 0) return 0;
    lstrcatW((LPWSTR)path, L"\\Orpheus");
    CreateDirectoryW((LPCWSTR)path, NULL);
    return 1;
}
void oo_plat_make_folder(const uint16_t *path) { CreateDirectoryW((LPCWSTR)path, NULL); }

/* The original's audio libraries beside the engine, with its own handles and
 * entry points (A3s.dll 0x2347D6F8 and 0x2347D700 for Wave Out's, 0x2347D6F4
 * and 0x2347D6FC for DirectSound's) and its helpers to load and free them. */
static HMODULE *driver_slot(int32_t kind) { return (HMODULE *)ORIG(kind ? 0x2347D6F4 : 0x2347D6F8); }
uint8_t oo_plat_audio_driver_open(int32_t kind)
{
    WCHAR path[260];
    HMODULE *const slot = driver_slot(kind);
    lstrcpyW(path, (LPCWSTR)ORIG(0x2347D2D0));
    lstrcatW(path, kind ? L"\\OrpDSF.dll" : L"\\OrpABF.dll");
    *slot = ((HMODULE(__cdecl *)(HMODULE *, LPCWSTR))ORIG(0x234248C0))(slot, path);
    return (uint8_t)(*slot != NULL);
}
uint8_t oo_plat_audio_driver_list(int32_t kind, void *list)
{
    FARPROC *const entry = (FARPROC *)ORIG(kind ? 0x2347D6FC : 0x2347D700);
    *entry = GetProcAddress(*driver_slot(kind), "AudioEnum");
    if (!*entry) return 0;
    ((void(WINAPI *)(void *))*entry)(list);
    return 1;
}
void oo_plat_audio_driver_close(int32_t kind) { ((void(__cdecl *)(HMODULE *))ORIG(0x234248F0))(driver_slot(kind)); }

/* the original's GetVersionExW, into its own global (A3s.dll 0x2347B968) */
int32_t oo_plat_os_platform(void)
{
    OSVERSIONINFOW *const v = (OSVERSIONINFOW *)ORIG(0x2347B968);
    ((BOOL(__cdecl *)(OSVERSIONINFOW *))ORIG(0x234248A0))(v);
    return (int32_t)v->dwPlatformId;
}
void oo_plat_alert(const uint16_t *text, const uint16_t *caption, uint32_t type)
{
    MessageBoxW(NULL, (LPCWSTR)text, (LPCWSTR)caption, type);
}
void oo_plat_beep(void) { MessageBeep(MB_ICONEXCLAMATION); }

/* ---- the engine thread, on the original's globals and code ----
 * Its handle and id (A3s.dll 0x2346E510, 0x2346E520), its events (0x2346E514,
 * 0x2346E518), its windows (0x2346E508, 0x2346E50C), its class "Orpheus TTS"
 * (0x234442D0) with the original's window procedure (0x23405EC0, its licence's
 * timer), registered by the original's 0x23406470; its hInstance (0x2346E504). */
#define HY_HINSTANCE (*(HINSTANCE *)ORIG(0x2346E504))
#define HY_CLASS ((LPCWSTR)ORIG(0x234442D0))
static MSG g_engine_msg; /* the engine thread's last message */
static DWORD WINAPI hy_engine_thread(LPVOID unused)
{
    (void)unused;
    return oo_engine_thread();
}
uint8_t oo_plat_engine_thread_start(void)
{
    HANDLE *const thread = (HANDLE *)ORIG(0x2346E510);
    if (*thread) return 0;
    *thread = CreateThread(NULL, 0, hy_engine_thread, NULL, 0, (DWORD *)ORIG(0x2346E520));
    return (uint8_t)(*thread != NULL);
}
void oo_plat_engine_thread_open(void)
{
    MSG m;
    PeekMessageW(&m, NULL, 0x400, 0x400, PM_NOREMOVE);
    ((char(__cdecl *)(LPCWSTR))ORIG(0x23406470))(HY_CLASS);
}
void oo_plat_install_desc_fill(void)
{
    ((void(__fastcall *)(void *, void *, HINSTANCE))ORIG(0x23422AC0))(ORIG(0x2347FAB8), NULL, HY_HINSTANCE);
}
void oo_plat_engine_windows(void)
{
    HWND *const first = (HWND *)ORIG(0x2346E508), *const second = (HWND *)ORIG(0x2346E50C);
    LPCWSTR title;
    if (!*first)
        *first = CreateWindowExW(0, HY_CLASS, (LPCWSTR)ORIG(0x23444380), 0xCF0000, CW_USEDEFAULT, CW_USEDEFAULT,
                                 CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, HY_HINSTANCE, NULL);
    if (*(uint8_t *)ORIG(0x2347FAC6)) title = (LPCWSTR)ORIG(0x23444350);          /* "Orpheus TTS Evaluation" */
    else if (*(int32_t *)ORIG(0x2347FAC0) == 4) title = (LPCWSTR)ORIG(0x23444324); /* "Orpheus TTS Temporary" */
    else title = (LPCWSTR)ORIG(0x2344430C);                                        /* "Orpheus TTS" */
    if (!*second)
        *second = CreateWindowExW(0, HY_CLASS, title, 0xCF0000, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                  CW_USEDEFAULT, NULL, NULL, HY_HINSTANCE, NULL);
}
uint8_t oo_plat_engine_event_new(int32_t k)
{
    HANDLE *const event = (HANDLE *)ORIG(k ? 0x2346E518 : 0x2346E514);
    *event = CreateEventW(NULL, FALSE, FALSE, NULL);
    return (uint8_t)(*event != NULL);
}
/* the original's watch over its licence, as its thread starts it */
void oo_plat_install_watch_start(void)
{
    int32_t *const status = (int32_t *)ORIG(0x2347FAC0);
    if (((char(__fastcall *)(void *, void *))ORIG(0x23422560))(ORIG(0x2347FAB8), NULL)) return;
    if (*status != 4) {
        ((void(__cdecl *)(HWND))ORIG(0x23428790))(*(HWND *)ORIG(0x2346E508));
        if (*status != 4) return;
    }
    if (oo_plat_config_is_host() || *(uint8_t *)ORIG(0x2347D6F1)) return;
    if (!oo_plat_config_raise()) {
        DWORD code;
        ((uint8_t(__cdecl *)(HINSTANCE, LPCWSTR, int32_t, DWORD *))ORIG(0x23424B90))(
            HY_HINSTANCE, (LPCWSTR)ORIG(0x234442C4), 0, &code); /* "-act" */
    }
}
uint32_t oo_plat_engine_wait(uint32_t ms)
{
    HANDLE events[2];
    DWORD woke;
    events[0] = *(HANDLE *)ORIG(0x2346E514);
    events[1] = *(HANDLE *)ORIG(0x2346E518);
    woke = MsgWaitForMultipleObjects(2, events, FALSE, ms, 0x4FF);
    if (InSendMessage()) ReplyMessage(1);
    return woke;
}
uint8_t oo_plat_engine_message(uint32_t *message, uint32_t *wparam)
{
    if (!PeekMessageW(&g_engine_msg, NULL, 0, 0, PM_REMOVE | PM_NOYIELD)) return 0;
    *message = g_engine_msg.message;
    *wparam = (uint32_t)g_engine_msg.wParam;
    return 1;
}
void oo_plat_engine_dispatch(void)
{
    TranslateMessage(&g_engine_msg);
    DispatchMessageW(&g_engine_msg);
}
void oo_plat_engine_thread_close(void)
{
    HANDLE *const events[2] = {(HANDLE *)ORIG(0x2346E514), (HANDLE *)ORIG(0x2346E518)};
    HWND *const first = (HWND *)ORIG(0x2346E508), *const second = (HWND *)ORIG(0x2346E50C);
    MSG m;
    int k;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE | PM_NOYIELD)) {
    }
    for (k = 0; k < 2; ++k)
        if (*events[k]) {
            CloseHandle(*events[k]);
            *events[k] = NULL;
        }
    ((void(__cdecl *)(HWND))ORIG(0x234287C0))(*first); /* the licence's timer */
    if (*(int32_t *)ORIG(0x2347FAC0))
        ((void(__fastcall *)(void *, void *, HINSTANCE))ORIG(0x23422570))(ORIG(0x2347FAB8), NULL, HY_HINSTANCE);
    if (*second) {
        DestroyWindow(*second);
        *second = NULL;
    }
    if (*first) {
        DestroyWindow(*first);
        *first = NULL;
    }
    UnregisterClassW(HY_CLASS, HY_HINSTANCE);
}

/* the original's check (its module's folder, which it also keeps in a global) */
void oo_plat_languages_ahead(const uint16_t *folder) { (void)folder; }
uint8_t oo_plat_all_voices(void) { return ((uint8_t(__cdecl *)(HMODULE))ORIG(0x234249C0))(*(HMODULE *)ORIG(0x2346E504)); }

/* Inside the original: its synthesis, exactly. */
uint8_t oo_plat_exact_synthesis(void) { return 1; }
uint8_t oo_plat_keeps_voice_keys(void) { return 0; }

/* The runtime's __iswctype_l from 256 up: GetStringTypeW's C1_SPACE, none
 * when it fails. */
uint8_t oo_plat_is_space(uint16_t c)
{
    WORD type = 0;
    if (!GetStringTypeW(CT_CTYPE1, (LPCWCH)&c, 1, &type)) type = 0;
    return (uint8_t)((type & C1_SPACE) != 0);
}

/* The original's flags: read access, shared for reading; a read-only
 * mapping and view of the whole file. */
void *oo_plat_open(const uint16_t *path)
{
    return CreateFileW((LPCWSTR)path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
}

void *oo_plat_map(void *file) { return CreateFileMappingW((HANDLE)file, NULL, PAGE_READONLY, 0, 0, NULL); }

const void *oo_plat_view(void *mapping) { return MapViewOfFile((HANDLE)mapping, FILE_MAP_READ, 0, 0, 0); }

void oo_plat_unmap(const void *view) { UnmapViewOfFile(view); }

void oo_plat_close(void *handle) { CloseHandle(handle); }

uint32_t oo_plat_file_size(void *file) { return GetFileSize((HANDLE)file, NULL); }

void oo_plat_lock(void *lock) { EnterCriticalSection((CRITICAL_SECTION *)lock); }

void oo_plat_unlock(void *lock) { LeaveCriticalSection((CRITICAL_SECTION *)lock); }

int32_t oo_plat_device_write(const int16_t *pcm, int32_t n, const oo_device_mark *marks, int32_t nmarks)
{
    /* the original calls its audio DLL through this pointer, passing its hInstance */
    typedef int32_t(__stdcall * write_fn)(HINSTANCE, const int16_t *, int32_t, const oo_device_mark *, int32_t);
    write_fn fn = *(write_fn *)ORIG(0x234540D4);
    return fn(*(HINSTANCE *)ORIG(0x2346E504), pcm, n, marks, nmarks);
}

void oo_plat_device_status(int32_t status[5])
{
    typedef void(__stdcall * status_fn)(int32_t *);
    (*(status_fn *)ORIG(0x234540D8))(status);
}

/* The internal device's library, on the original's globals: its module
 * (0x234540DC), the path it was loaded from (0x23453EC0), its five
 * functions (version 0x234540C8, open 0x234540CC, close 0x234540D0, write
 * 0x234540D4, status 0x234540D8) and the system's error it keeps
 * (0x234540E0). Its names are the original's (0x23450000 Wave Out's,
 * 0x23450004 DirectSound's), in the engine's folder (0x2347FACA). */
#define DEVICE_FN(k) (*(FARPROC *)ORIG(0x234540C8 + 4 * (k)))
uint8_t oo_plat_device_library_load(int32_t kind)
{
    WCHAR *const path = (WCHAR *)ORIG(0x23453EC0);
    HMODULE *const module = (HMODULE *)ORIG(0x234540DC);
    lstrcpyW(path, (LPCWSTR)ORIG(0x2347FACA));
    lstrcatW(path, *(LPCWSTR *)ORIG(kind ? 0x23450004 : 0x23450000));
    *module = ((HMODULE(__cdecl *)(HMODULE *, LPCWSTR))ORIG(0x234248C0))(module, path);
    return (uint8_t)(*module != NULL);
}
void oo_plat_device_library_error(void) { *(DWORD *)ORIG(0x234540E0) = GetLastError(); }
uint8_t oo_plat_device_library_bind(void)
{
    /* in the original's order, into its slots */
    static const char *const names[5] = {"AudioVersion", "AudioClose", "AudioOut", "AudioQuery", "AudioOpen"};
    static const int slots[5] = {0, 2, 3, 4, 1};
    const HMODULE module = *(HMODULE *)ORIG(0x234540DC);
    int k;
    for (k = 0; k < 5; ++k) DEVICE_FN(slots[k]) = GetProcAddress(module, names[k]);
    for (k = 0; k < 5; ++k)
        if (!DEVICE_FN(k)) break;
    if (k == 5) return 1;
    *(DWORD *)ORIG(0x234540E0) = GetLastError();
    oo_plat_device_library_unbind();
    return 0;
}
void oo_plat_device_library_unbind(void)
{
    int k;
    for (k = 0; k < 5; ++k) DEVICE_FN(k) = NULL;
}
void oo_plat_device_library_free(void) { ((DWORD(__cdecl *)(HMODULE *))ORIG(0x234248F0))((HMODULE *)ORIG(0x234540DC)); }
uint32_t oo_plat_device_version(void) { return ((uint32_t(WINAPI *)(void))DEVICE_FN(0))(); }
int32_t oo_plat_device_open(int32_t rate)
{
    return ((int32_t(WINAPI *)(HINSTANCE, int32_t))DEVICE_FN(1))(*(HINSTANCE *)ORIG(0x2346E504), rate);
}
void oo_plat_device_close(void) { ((int32_t(WINAPI *)(HINSTANCE))DEVICE_FN(2))(*(HINSTANCE *)ORIG(0x2346E504)); }

void *oo_plat_semaphore_new(void) { return CreateSemaphoreW(NULL, 0, 1, NULL); }

int32_t oo_plat_semaphore_release(void *semaphore) { return ReleaseSemaphore((HANDLE)semaphore, 1, NULL); }
uint8_t oo_plat_semaphore_wait(void *semaphore, uint32_t ms)
{
    return WaitForSingleObject((HANDLE)semaphore, ms) == WAIT_OBJECT_0;
}
/* The original's engine thread and its event (A3s.dll 0x2346E520, 0x2346E518). */
void oo_plat_engine_post(uint32_t message, uint32_t wparam)
{
    const DWORD thread = *(DWORD *)ORIG(0x2346E520);
    if (thread) PostThreadMessageW(thread, message, wparam, 0);
}
void oo_plat_engine_signal(void)
{
    const HANDLE event = *(HANDLE *)ORIG(0x2346E518);
    if (event) SetEvent(event);
}
void oo_plat_exchange(volatile int32_t *target, int32_t value) { InterlockedExchange((volatile LONG *)target, value); }
void oo_plat_sleep(uint32_t ms) { Sleep(ms); }
/* The original's own checks, as they are. */
uint8_t oo_plat_debugger_seen(void) { return ((uint8_t(__cdecl *)(void))ORIG(0x23402940))(); }
void oo_plat_refuse_debugger(int32_t variant)
{
    if (variant == 0) ((void(__cdecl *)(void))ORIG(0x2342AA10))();
    else ((void(__cdecl *)(void *))ORIG(0x234027F0))(NULL);
}
/* The engine thread's timer is still the original's; its thread's handle
 * is at 0x2346E510. */
void oo_plat_engine_kill_timer(void) { ((void(__cdecl *)(void))ORIG(0x23407980))(); }
void oo_plat_engine_join(uint32_t ms)
{
    HANDLE *const thread = (HANDLE *)ORIG(0x2346E510);
    if (!*thread) return;
    WaitForSingleObject(*thread, ms);
    CloseHandle(*thread);
    *thread = NULL;
}
/* The configuration program is the original's Oconfig.exe, found, raised
 * and run by the original's code (its hInstance is at 0x2346E504). */
uint8_t oo_plat_config_is_host(void) { return ((uint8_t(__cdecl *)(void))ORIG(0x23424DB0))(); }
uint8_t oo_plat_config_raise(void)
{
    HWND w = FindWindowW(L"OCONFIG", L"OCONFIG");
    if (!w) return 0;
    ((BOOL(__cdecl *)(HWND))ORIG(0x23402570))(w);
    return 1;
}
void oo_plat_config_run(const char *option, uint32_t *exit_code)
{
    wchar_t wide[16];
    int k;
    for (k = 0; k < 15 && option[k]; ++k) wide[k] = (wchar_t)(uint8_t)option[k];
    wide[k] = 0;
    ((uint8_t(__cdecl *)(HMODULE, const wchar_t *, int32_t, DWORD *))ORIG(0x23424B90))(
        *(HMODULE *)ORIG(0x2346E504), wide, 1, (DWORD *)exit_code);
}
int32_t oo_plat_guarded(int32_t (*fn)(void *), void *arg, int32_t failed)
{
    __try {
        return fn(arg);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return failed;
    }
}


/* ---- original functions not decompiled yet (src/engine/pending.h) ------------- */


/* __thiscall callees, called as __fastcall with an unused edx */
typedef void(__fastcall *orig_v0)(void *self, void *edx);
typedef void(__fastcall *orig_v1)(void *self, void *edx, uintptr_t a);
typedef void(__fastcall *orig_v2)(void *self, void *edx, uintptr_t a, uintptr_t b);
typedef uint8_t(__fastcall *orig_b0)(void *self, void *edx);
typedef uint8_t(__fastcall *orig_b1)(void *self, void *edx, uintptr_t a);
typedef void(__fastcall *orig_v3)(void *self, void *edx, uintptr_t a, uintptr_t b, uintptr_t c);
typedef void(__fastcall *orig_v4)(void *self, void *edx, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d);
#define V0(va, self) ((orig_v0)ORIG(va))((self), NULL)
#define V1(va, self, a) ((orig_v1)ORIG(va))((self), NULL, (uintptr_t)(a))
#define V2(va, self, a, b) ((orig_v2)ORIG(va))((self), NULL, (uintptr_t)(a), (uintptr_t)(b))
#define V3(va, self, a, b, c) ((orig_v3)ORIG(va))((self), NULL, (uintptr_t)(a), (uintptr_t)(b), (uintptr_t)(c))
#define V4(va, self, a, b, c, d) \
    ((orig_v4)ORIG(va))((self), NULL, (uintptr_t)(a), (uintptr_t)(b), (uintptr_t)(c), (uintptr_t)(d))

int32_t oo_global_rate(void) { return *(int32_t *)ORIG(0x2347B33C); }
int32_t oo_global_sfx_volume(void) { return *(int32_t *)ORIG(0x2347B340); }
int32_t oo_global_join_rule(void) { return *(int32_t *)ORIG(0x2346EA14); }
struct oo_window *oo_global_window(void) { return (struct oo_window *)ORIG(0x2347D704); }
const oo_segment *oo_global_no_segment(void) { return (const oo_segment *)ORIG(0x23451E38); }
const uint16_t *oo_global_no_params(void) { return (const uint16_t *)ORIG(0x23451DF4); }
const uint8_t *oo_global_no_candidate(void) { return (const uint8_t *)ORIG(0x23451E0C); }
const int16_t *oo_global_default_params(void) { return (const int16_t *)ORIG(0x23451AD0); }
const oo_unit_record *oo_global_default_unit(void) { return (const oo_unit_record *)ORIG(0x23451E14); }
const oo_source *oo_global_default_source(void) { return (const oo_source *)ORIG(0x23451A30); }
struct oo_res_tables *oo_global_res_tables(void) { return (struct oo_res_tables *)ORIG(0x2346E994); }
struct oo_voice_entry *oo_global_voices(void) { return *(struct oo_voice_entry **)ORIG(0x2346E978); }
struct oo_cached_file *oo_global_voice_files(void) { return (struct oo_cached_file *)ORIG(0x23483EE8); }
struct oo_cached_file *oo_global_tts_files(void) { return (struct oo_cached_file *)ORIG(0x2348D078); }
struct oo_cached_file *oo_global_exc_files(void) { return (struct oo_cached_file *)ORIG(0x23496208); }
void *oo_global_data_lock(void) { return *(void **)ORIG(0x23483E34); }
const uint16_t *oo_global_folder(void) { return (const uint16_t *)ORIG(0x2347FACA); }
struct oo_voice_list *oo_global_voice_list(void) { return (struct oo_voice_list *)ORIG(0x2346E758); }
const oo_track_rec *oo_global_track_defaults(void) { return (const oo_track_rec *)ORIG(0x23451338); }
struct oo_language_list *oo_global_language_list(void) { return (struct oo_language_list *)ORIG(0x234802E8); }
uint16_t *oo_global_settings_folder(void) { return (uint16_t *)ORIG(0x2347D4E0); }
struct oo_voice_list *oo_global_installed_voices(void) { return (struct oo_voice_list *)ORIG(0x2346E530); }
void **oo_global_data_lock_slot(void) { return (void **)ORIG(0x23483E34); }
struct oo_tree *oo_global_tree(void) { return (struct oo_tree *)ORIG(0x2347FA80); }
const void *oo_global_vtable(int32_t cls)
{
    static const uint32_t va[5] = {0x23444DAC, 0x23444DD0, 0x23444DF4, 0x23444E18, 0x23444E3C};
    return ORIG(va[cls]);
}
int32_t oo_global_language_count(void) { return *(int32_t *)ORIG(0x234802E8); }
int32_t oo_global_language_id(int32_t language) { return *(int32_t *)ORIG(0x234802F0 + 140 * (uint32_t)language); }
uint16_t *oo_global_install_folder(void) { return (uint16_t *)ORIG(0x2347D2D0); }
uint16_t *oo_global_lexicon_folder(void) { return (uint16_t *)ORIG(0x2347B758); }
uint16_t *oo_global_tts_folder(void) { return (uint16_t *)ORIG(0x234839A0); }
uint16_t *oo_global_exc_folder(void) { return (uint16_t *)ORIG(0x23483BA8); }
const int16_t *oo_global_default_shape(void) { return (const int16_t *)ORIG(0x23451A3C); }
struct oo_channel **oo_global_channels(void) { return (struct oo_channel **)ORIG(0x23456410); }
uint32_t *oo_global_open_channels(void) { return (uint32_t *)ORIG(0x2346E528); }
uint32_t *oo_global_channel_limit(void) { return (uint32_t *)ORIG(0x2346E52C); }
uint8_t *oo_global_engine_running(void) { return (uint8_t *)ORIG(0x2346E525); }
const void *oo_global_languages(void) { return ORIG(0x234802F0); }
uint8_t *oo_global_without_orpheus_dll(void) { return (uint8_t *)ORIG(0x23483DB0); }
int32_t oo_global_speech_on(void) { return *(int32_t *)ORIG(0x2347B338); }
struct oo_settings *oo_global_settings(void) { return (struct oo_settings *)ORIG(0x2347B338); }
struct oo_device_list *oo_global_devices(int32_t kind)
{
    return (struct oo_device_list *)ORIG(kind ? 0x2347BEA0 : 0x23479F08);
}
uint8_t *oo_global_direct_sound(void) { return (uint8_t *)ORIG(0x2347D6EA); }
uint8_t *oo_global_plays_8000(void) { return (uint8_t *)ORIG(0x2347D6EB); }
uint8_t *oo_global_plays_16000(void) { return (uint8_t *)ORIG(0x2347D6F0); }
uint8_t *oo_global_settings_loaded(void) { return (uint8_t *)ORIG(0x2347D6F3); }
oo_prompt *oo_global_prompts(void) { return (oo_prompt *)ORIG(0x23450050); }
uint16_t *oo_global_prompt_buffer(void) { return (uint16_t *)ORIG(0x23466800); }
int32_t oo_global_prompt_language(void) { return *(int32_t *)ORIG(0x23480014); }
/* the prompts' files and the user's locale, as the original asks for them */
uint8_t oo_plat_file_exists(const uint16_t *path) { return GetFileAttributesW((LPCWSTR)path) != INVALID_FILE_ATTRIBUTES; }
void oo_plat_profile_done(const uint16_t *path) { (void)path; }

void oo_plat_profile_new(const uint16_t *path)
{
    const DWORD mark = 0xFEFF;
    DWORD written = 0;
    const HANDLE file = CreateFileW((LPCWSTR)path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    WriteFile(file, &mark, 2, &written, NULL);
    CloseHandle(file);
}
void oo_plat_profile_write(const uint16_t *section, const uint16_t *key, const uint16_t *value, const uint16_t *path)
{
    WritePrivateProfileStringW((LPCWSTR)section, (LPCWSTR)key, (LPCWSTR)value, (LPCWSTR)path);
}
uint32_t oo_plat_profile_read(const uint16_t *section, const uint16_t *key, const uint16_t *def, uint16_t *out,
                              uint32_t size, const uint16_t *path)
{
    return GetPrivateProfileStringW((LPCWSTR)section, (LPCWSTR)key, (LPCWSTR)def, (LPWSTR)out, size, (LPCWSTR)path);
}
uint32_t oo_plat_user_locale(void) { return GetUserDefaultLCID(); }
volatile int32_t *oo_global_engine_ready(void) { return (volatile int32_t *)ORIG(0x2346E500); }
int32_t oo_global_install_status(void) { return *(volatile int32_t *)ORIG(0x2347FAC0); }
struct oo_settings *oo_global_settings_saved(void) { return (struct oo_settings *)ORIG(0x2347BA80); }
int32_t oo_global_tick_volume(void) { return *(volatile int32_t *)ORIG(0x234523BC); }
struct oo_install_desc *oo_global_install_desc(void) { return (struct oo_install_desc *)ORIG(0x2347FAB8); }
void oo_global_version(uint16_t *major, uint16_t *minor)
{
    *major = 3;
    *minor = 6;
}
const struct oo_product *oo_global_default_product(void) { return (const struct oo_product *)ORIG(0x23451E70); }
/* What the record is filled from, as the original reads it: the product from Meridian One's key for the
 * module's edition (0x234249C0), under HKEY_CURRENT_USER (0x234011C0) */
void oo_plat_module_path(void *module, uint16_t path[260]) { GetModuleFileNameW((HMODULE)module, (LPWSTR)path, 260); }
void oo_plat_short_path(uint16_t path[260]) { GetShortPathNameW((LPCWSTR)path, (LPWSTR)path, 260); }
uint8_t oo_plat_product_read(void *module, struct oo_product *product)
{
    const LPCWSTR key = ((char(__cdecl *)(HMODULE))ORIG(0x234249C0))((HMODULE)module)
                            ? (LPCWSTR)ORIG(0x23444268)  /* the Plus edition's */
                            : (LPCWSTR)ORIG(0x23444220); /* the formant-only edition's */
    return ((uint8_t(__fastcall *)(void *, void *, LPCWSTR))ORIG(0x234011C0))(product, NULL, key);
}
void oo_plat_licence_reset(void) { ((int(__cdecl *)(void))ORIG(0x234281E0))(); }
void *oo_global_engine_lock(void) { return *(void **)ORIG(0x2346E51C); }

/* ---- coverage (src/common/coverage.h) ---------------------------------------- */

/* Every OO_COVER() mark the C code passed, by name. Names are string
 * literals; the list is short, so a linear search under a lock will do. */
#define COVER_MAX 1024
static struct {
    const char *name;
    long n;
} g_cover[COVER_MAX];
static int g_cover_count;
static long g_cover_lost; /* hits on marks that found the table full */
static SRWLOCK g_cover_lock = SRWLOCK_INIT;

void oo_coverage_hit(const char *name)
{
    int i;
    AcquireSRWLockExclusive(&g_cover_lock);
    for (i = 0; i < g_cover_count; ++i)
        if (g_cover[i].name == name || !strcmp(g_cover[i].name, name)) break;
    if (i == g_cover_count && i < COVER_MAX) g_cover[g_cover_count++].name = name;
    if (i < COVER_MAX) g_cover[i].n++;
    else g_cover_lost++;
    ReleaseSRWLockExclusive(&g_cover_lock);
}

/* ---- adapters ---------------------------------------------------------------- */

enum {
    P_BIQUAD_RUN, P_BIQUAD_DESIGN, P_BIQUAD_INIT, P_BIQUAD_NORMALIZE, P_BIQUAD_RESPONSE,
    P_TONE_SET, P_TONE_RUN,
    P_CHANNEL_EMIT, P_CHANNEL_FLUSH, P_CHANNEL_DELIVER, P_CHANNEL_MORE_PENDING,
    P_CHANNEL_TICK, P_CHANNEL_PUMP, P_CHANNEL_UPDATE_STATUS, P_CHANNEL_CLEAR_BLOCK,
    P_CHANNEL_SYNTH_BLOCK, P_CHANNEL_AFTER_BLOCK, P_CHANNEL_SELECT_MODE, P_CHANNEL_QUEUE_EVENTS,
    P_SYNTH_ADVANCE,
    P_RESAMPLE, P_INTERP_CLEAR, P_DECIM_CLEAR, P_SFX_CLEAR,
    P_UNITS_JOIN_LONG, P_UNITS_GAIN, P_FADE_LINEAR, P_OVERLAP_ADD,
    P_UNITS_DATA_OFFSET, P_G722_RESET,
    P_UNITS_CHOOSE, P_UNITS_PARAMS, P_UNITS_LEVEL, P_PITCH_AT, P_MUL_Q14,
    P_FORMANT_SYNTH,
    P_BIQUAD_RUN_D, P_BIQUAD_RUN_D_NOB2, P_BIQUAD_ADD_D, P_BIQUAD_ADD_D_NOB2, P_BIQUAD_RUN_FIRST, P_BIQUAD_RUN_D16,
    P_BIQUAD_PRESET,
    P_FREQ_WARP, P_FREQ_UNWARP, P_ARGMIN_ABS, P_LEVEL_CORRECT, P_FS_SET_PARAMS, P_FS_CHANGES, P_FS_SMOOTH_ONE,
    P_FS_SMOOTH, P_FS_CLEAR_FILTERS, P_FS_NOISE, P_FS_BAND_MIX, P_FS_BAND_LEVEL,
    P_FS_PULSE_RESET, P_FS_PULSE, P_FS_PULSE_CHUNKS, P_FS_SOURCE, P_FS_CASCADE, P_FS_PARALLEL,
    P_FS_RESET, P_BIQUAD_SET_GAIN_AT, P_FS_CONSTRUCT,
    P_WINDOW_BUILD, P_WINDOW_RELEASE, P_FS_DESTRUCT,
    P_CHANNEL_DESTROY, P_CHANNEL_AUX_DESTROY, P_VOICE_RELEASE_LOCKED, P_VOICE_RELEASE, P_CACHED_FILE_RELEASE,
    P_CACHED_FILE_FIND, P_FILE_UNMAP, P_TEXTS_DESTROY, P_GRAMMAR_DESTROY, P_PHONEME_DESTROY, P_PROSODY_DESTROY,
    P_TEXT_QUEUE_DESTROY, P_EFFECTS_DESTROY, P_SFX_DESTROY, P_SYNTH_DESTROY, P_SYNTH_CLEAR_POSITIONS,
    P_SYNTH_PART_DESTROY, P_UNIT_CACHE_DESTROY, P_DECODER_DESTROY, P_DECODER_FREE, P_DEC_AUX_DESTROY,
    P_DEC_STORE_DESTROY, P_DEC_ENTRY_DESTROY, P_LIST_DESTROY, P_BUFFER_RELEASE, P_INTERP_DESTROY, P_INTERP_FREE,
    P_DECIM_DESTROY, P_INTERP_INIT, P_DECIM_INIT, P_RESAMPLE_SETUP, P_BUFFER_INIT, P_BUFFER_RESERVE,
    P_EFFECTS_INIT, P_EFFECTS_SETUP, P_EFFECTS_UNLOAD,
    P_SYNTH_INIT, P_SYNTH_SLOT_INIT, P_TRACKS_INIT, P_LIST_INIT, P_LIST_RESET, P_PARAMS_DEFAULTS, P_PARAMS_COPY,
    P_SYNTH_PART_RESET, P_SYNTH_RESET, P_SYNTH_RESET_POSITIONS, P_SYNTH_SET_VOICE,
    P_CHANNEL_INIT, P_CHANNEL_CLEAR_OUTPUT, P_SYNTH_RELOAD_PARAMS, P_CHANNEL_SET_METHOD, P_CHANNEL_UNLOCK,
    P_VOICE_LOOKUP, P_VOICE_LIST_FIND, P_VOICE_SELECT, P_CACHED_FILE_OPEN, P_LANGUAGE_FOLDERS_INIT,
    P_VOICE_HEADER_INIT, P_VOICE_HEADER_DEFAULTS, P_VOICE_HEADER_RESET, P_VOICE_HEADER_PARSE, P_FILE_HEADER_CHECK,
    P_SYMBOL_REFRESH, P_TEXT_QUEUE_RESET, P_SYM_BOUNDARY, P_SYM_BLANK, P_ISYMBOL_RESET, P_TEXTS_RESET,
    P_GRAMMAR_RESET, P_PHONEME_RESET,
    P_BUFFER_FREE, P_LIST_PEEK, P_LIST_ADVANCE, P_LIST_GET, P_LIST_PUSH, P_KEY_SEARCH, P_WCS_LAST, P_WCS_AFTER,
    P_SYM_MATCH, P_RULE_SPLIT, P_IS_CLAUSE_END, P_VOICE_LIST_FIND_KEY,
    P_SYMBOL_AT_FLAGLESS, P_TEXTS_MATCH, P_GRAMMAR_MATCH, P_PHONEME_MATCH, P_PROSODY_MATCH, P_TEXTS_SKIM,
    P_ISYMBOL_SKIM, P_TEXTS_ROOM, P_PHONEME_ROOM, P_ISYMBOL_ROOM, P_ISYMBOL_TERMINATE, P_ISYMBOL_ADD_CHARS,
    P_ISYMBOL_TAKE, P_GRAMMAR_TAKE, P_PHONEME_TAKE, P_SYMBOL_COPY, P_SYM_FROM_CHAR, P_CHAR_SEARCH,
    P_PARAMS_SET, P_PARAMS_APPLY_LIST, P_RULES_PARAM_CHANGES, P_RULES_RUNS, P_RULES_TRY, P_RULES_APPLY, P_RULES_RUN,
    P_RULES_STAGE, P_RULES_STAGE_INPUT, P_RULES_WORDS, P_RULES_WORD_CLASSES, P_RULES_MARKS, P_RULES_STRESS,
    P_RULES_STRESS_FROM, P_TEXT_SCAN_INPUT, P_TEXT_PIPELINE, P_TEXT_QUEUE_OUTPUT, P_TEXT_QUEUE_PUMP,
    P_TEXTS_ADD_TEXT, P_SYMBOL_ADD_NEWLINE, P_SYMBOL_LOAD_PARAMS, P_SYMBOL_QUEUE_CHANGE, P_SYMS_TO_TEXT, P_PARAM_MASK,
    P_VOICE_KEY_FIND, P_LANGUAGE_INDEX, P_TEXT_QUEUE_CLEAR, P_TEXT_QUEUE_INPUT, P_TEXT_QUEUE_LOAD_PARAMS,
    P_TEXT_QUEUE_CHANGES, P_TEXT_QUEUE_APPEND, P_TEXT_QUEUE_COUNTS, P_TEXT_QUEUE_STRINGS, P_PARAMS_APPLY_ARRAY,
    P_SYNTH_QUEUE_CHANGES, P_CHANNEL_LOCK, P_TTS_TTP, P_TTS_APPEND_IN_CONTEXT, P_TTS_SPEAK_APPEND, P_TTS_SPEAK,
    P_CHANNEL_GET_METHOD, P_CHANNEL_GET_FORMAT, P_CHANNEL_CHECK_FORMAT, P_CHANNEL_SET_STATUS, P_CHANNEL_INJECT,
    P_PARAMS_CLAMP, P_LANGUAGE_ID, P_VOICE_LIST_RECENT, P_VOICE_TAKE_RECENT, P_TTS_APPEND, P_TTS_MUTE,
    P_TTS_GET_PARAMS, P_TTS_DESC_PARAMS, P_TTS_GET_VOICE_DATA_PTR, P_TTS_SET_AUDIO_METHOD, P_TTS_GET_AUDIO_METHOD,
    P_TTS_GET_WAVE_FORMAT, P_TTS_SET_WAVE_FORMAT, P_TTS_SET_STATUS, P_TTS_GET_INSTALL_DESC, P_TTS_GET_PARAM_VALUE,
    P_TTS_INJECT_PARAMS, P_TTS_READ_STATUS, P_TTS_GET_VOICES, P_TTS_GET_CHARSET,
    P_SDK_OPEN, P_SDK_CLOSE, P_SDK_VERSION, P_SDK_CONFIG, P_SDK_DIALOG, P_SDK_DESC_PARAMS, P_SDK_GET_PARAMS,
    P_SDK_GET_PARAM_VALUE, P_SDK_GET_CHARSET, P_SDK_MUTE, P_SDK_READ_STATUS, P_SDK_TTP, P_SDK_PTS, P_SDK_GET_PROS,
    P_SDK_GET_UNITS, P_SDK_APPEND, P_SDK_APPEND_IN_CONTEXT, P_SDK_SPEAK_APPEND, P_SDK_SPEAK, P_SDK_INJECT_PARAMS,
    P_SDK_GET_VOICE_DATA_PTR, P_SDK_GET_WAVE_FORMAT, P_SDK_SET_WAVE_FORMAT, P_SDK_GET_AUDIO_METHOD, P_SDK_SET_STATUS,
    P_SDK_GET_LANGS, P_SDK_GET_VOICES, P_SDK_GET_VOICES_EX, P_SDK_AUDIO_CALLBACK, P_SDK_SET_AUDIO_METHOD,
    P_TTS_CLOSE, P_TTS_CLOSE_DOWN, P_ENGINE_STOP, P_TTS_VERSION, P_TTS_GET_LANGS, P_TTS_CONFIG, P_TTS_DIALOG,
    P_TTS_STARTUP, P_TTS_OPEN, P_TTS_PTS, P_SYMS_FROM_CHARS, P_TTS_GET_UNITS, P_TTS_GET_PROS,
    P_SYNTH_NEXT_UTTERANCE, P_SYNTH_SPLIT_POSITIONS, P_SYNTH_LEVELS, P_PITCH_RESET, P_PITCH_QUESTION, P_PITCH_ENDING,
    P_SYM_NEWLINE, P_SYNTH_CHOOSE_SEGMENTS, P_LUNT_FIND, P_SYNTH_START, P_SYNTH_STEP, P_TRACKS_SHIFT,
    P_TRACKS_SHIFT_END, P_TRACKS_PLAN, P_MS_AT_SPEED, P_UNIT_DURATION, P_WORD_FIT, P_WORD_CONTOUR,
    P_WORD_AT_SPEED, P_WORD_FOLLOW, P_PITCH_TUNE, P_PITCH_RANGE, P_SFX_QUEUE, P_SLOT_EVENTS, P_SYNTH_PAUSE,
    P_PAUSE_FOR_ENDING, P_SKIP_SLOTS, P_READ_WORD, P_BUILD_POSITIONS, P_TREE_INIT, P_TREE_FREE, P_TREE_LINK_AFTER,
    P_TREE_LINK_REMOVE, P_TREE_ADD_CHILD, P_TREE_DELETE, P_TREE_PRUNE, P_SEARCH_START, P_SEARCH_END, P_SEARCH_ADD,
    P_SEARCH_NO_RULE, P_SEARCH_KEEP, P_SEARCH_PATH, P_SEARCH_APPLY, P_SEARCH_FREE_LIST, P_SYNTH_SELECT_UNITS,
    P_LANGUAGE_LIST_BUILD, P_LANGUAGE_LIST_RELEASE, P_VOICE_LIST_READ, P_VOICE_LIST_WRITE, P_VL_INIT, P_VL_APPEND,
    P_VL_COPY_OBJECTS, P_VL_RELEASE_ENTRY, P_VL_SAME, P_VL_FIND_NAME, P_VL_CLEAR, P_VL_REMOVE, P_VL_COPY, P_VL_SORT,
    P_VL_RELEASE, P_VL_SCAN, P_VL_BUILD, P_VL_END, P_CACHED_FILES_RELEASE_ALL, P_SETTINGS_LOAD, P_SETTINGS_FOLDERS,
    P_ENGINE_START, P_ENGINE_TICK, P_CHANNEL_RESET, P_ENGINE_THREAD, P_ANALYSIS_BLOCK, P_ANALYSIS_HANDOVER,
    P_HISTORY_PUSH_INT, P_HISTORY_PUSH_PARAMS, P_DECODER_SETUP, P_UNIT_DECODE,
    P_PARAMETRIC_BLOCK, P_PARAMETRIC_HANDOVER, P_DEVICE_LOAD, P_DEVICE_UNLOAD, P_DEVICE_OPEN, P_DEVICE_CLOSE,
    P_DEVICE_RESET, P_MIXER_QUERY, P_MIXER_STOP, P_LANGUAGE_CODE, P_USER_LANGUAGE_CODE, P_ACTIVATION_LANGUAGE,
    P_PROMPTS_PATH, P_PROMPTS_READ, P_PROMPTS_LOAD, P_INSTALL_DESC_INIT, P_INSTALL_PRODUCT, P_SYNTH_HAS_WORK,
    P_COUNT
};

static volatile LONG g_calls[P_COUNT]; /* calls from anywhere into each patched entry */
#define COUNT(p) InterlockedIncrement(&g_calls[p])
static int g_selftest = -1;            /* patch index to perturb, or -1 */

static void __fastcall hy_biquad_run(oo_biquad *f, void *edx, const int16_t *in, int16_t *out, int n)
{
    (void)edx;
    COUNT(P_BIQUAD_RUN);
    oo_biquad_run(f, in, out, n);
    /* +1, not a bit flip: at default settings both tone stages are exact
     * identities, so a flip in each would cancel out */
    if (g_selftest == P_BIQUAD_RUN && n > 0) out[0] = (int16_t)(out[0] == 32767 ? 32766 : out[0] + 1);
}

static void __fastcall hy_biquad_design(oo_biquad *f, void *edx, int po, int pf, int pb, int zo, int zf, int zb,
                                        int rate)
{
    (void)edx;
    COUNT(P_BIQUAD_DESIGN);
    oo_biquad_design(f, po, pf, pb, zo, zf, zb, rate);
}

static oo_biquad *__fastcall hy_biquad_init(oo_biquad *f, void *edx, int po, int pf, int pb, int zo, int zf,
                                            int zb, int rate)
{
    (void)edx;
    COUNT(P_BIQUAD_INIT);
    return oo_biquad_init(f, po, pf, pb, zo, zf, zb, rate);
}

static void __fastcall hy_biquad_normalize(oo_biquad *f, void *edx, int freq)
{
    (void)edx;
    COUNT(P_BIQUAD_NORMALIZE);
    oo_biquad_normalize(f, freq);
}

/* The original returns the response in ST(0) at full x87 precision and its
 * callers use it as is, so the adapter must load our exact 80-bit value. */
static void __fastcall response_bits(oo_biquad *f, void *edx, int freq, uint8_t *out)
{
    (void)edx;
    COUNT(P_BIQUAD_RESPONSE);
    x87_to_bits(oo_biquad_response(f, freq), out);
}

static __declspec(naked) void hy_biquad_response(void)
{
    __asm {
        sub esp, 12              ; 10-byte result buffer
        mov eax, esp
        push eax                 ; out
        push dword ptr [esp+20]  ; freq (caller's first stack argument)
        xor edx, edx             ; ecx still holds the object
        call response_bits       ; __fastcall: pops its two stack arguments
        fld tbyte ptr [esp]
        add esp, 12
        ret 4
    }
}

/* Channel object: +0x38 synthesis object, whose +0x61B9C points to the
 * parameter block; the tone filters are at +0xB0. */
static void __fastcall hy_tone_set(oo_channel *ch, void *edx, int rate)
{
    (void)edx;
    COUNT(P_TONE_SET);
    oo_tone_set(&ch->tone, ch->synth->params[10], ch->synth->params[11], rate);
}

static void __fastcall hy_tone_run(oo_channel *ch, void *edx, int16_t *buf, int n)
{
    (void)edx;
    COUNT(P_TONE_RUN);
    oo_tone_run(&ch->tone, buf, (int16_t)n);
}

static int __fastcall hy_channel_emit(oo_channel *ch, void *edx, const int16_t *in, int n)
{
    int32_t before = ch->out_count;
    int r;
    (void)edx;
    COUNT(P_CHANNEL_EMIT);
    r = oo_channel_emit(ch, in, n);
    if (g_selftest == P_CHANNEL_EMIT && r && ch->out_count > before)
        ch->out[before] = (int16_t)(ch->out[before] == 32767 ? 32766 : ch->out[before] + 1);
    return r;
}

static int __fastcall hy_channel_flush(oo_channel *ch, void *edx)
{
    (void)edx;
    COUNT(P_CHANNEL_FLUSH);
    return oo_channel_flush(ch);
}

static int __fastcall hy_channel_deliver(oo_channel *ch, void *edx)
{
    (void)edx;
    COUNT(P_CHANNEL_DELIVER);
    return oo_channel_deliver(ch);
}

static int __fastcall hy_channel_more_pending(oo_channel *ch, void *edx)
{
    (void)edx;
    COUNT(P_CHANNEL_MORE_PENDING);
    return oo_channel_more_pending(ch);
}

static int __fastcall hy_channel_tick(oo_channel *ch, void *edx, int32_t volume_scale)
{
    (void)edx;
    COUNT(P_CHANNEL_TICK);
    /* self-test: volume scale + 1 moves every sample off the special volume
     * paths, through the whole C chain tick -> pump -> emit */
    return oo_channel_tick(ch, g_selftest == P_CHANNEL_TICK ? volume_scale + 1 : volume_scale);
}

static int __fastcall hy_channel_pump(oo_channel *ch, void *edx)
{
    (void)edx;
    COUNT(P_CHANNEL_PUMP);
    return oo_channel_pump(ch);
}

static int __fastcall hy_channel_update_status(oo_channel *ch, void *edx)
{
    (void)edx;
    COUNT(P_CHANNEL_UPDATE_STATUS);
    return oo_channel_update_status(ch);
}

static void __fastcall hy_channel_clear_block(oo_channel *ch, void *edx)
{
    (void)edx;
    COUNT(P_CHANNEL_CLEAR_BLOCK);
    oo_channel_clear_block(ch);
}

static void __fastcall hy_channel_synth_block(oo_channel *ch, void *edx, oo_synth *s, int32_t *count)
{
    (void)edx;
    COUNT(P_CHANNEL_SYNTH_BLOCK);
    oo_channel_synth_block(ch, s, count);
}

static void __fastcall hy_channel_after_block(oo_channel *ch, void *edx, oo_synth *s)
{
    (void)edx;
    COUNT(P_CHANNEL_AFTER_BLOCK);
    oo_channel_after_block(ch, s);
}

static void __fastcall hy_channel_select_mode(oo_channel *ch, void *edx, oo_synth *s)
{
    (void)edx;
    COUNT(P_CHANNEL_SELECT_MODE);
    oo_channel_select_mode(ch, s);
}

static void __fastcall queue_events_impl(oo_channel *ch, void *edx, oo_synth *s)
{
    (void)edx;
    COUNT(P_CHANNEL_QUEUE_EVENTS);
    oo_channel_queue_events(ch, s);
}

/* The original 0x23406F70 leaves ecx unchanged, and two of its original
 * callers rely on that (tools/ida/reg_assumptions.py): they call 0x23407030
 * next without reloading ecx. Both are C now, but keep the guarantee so the
 * original callers still work when bisecting with OO_HYBRID_DISABLE. */
static __declspec(naked) void hy_channel_queue_events(void)
{
    __asm {
        push ecx                 ; keep the channel for the caller
        push dword ptr [esp+8]   ; synth (caller's first stack argument)
        call queue_events_impl   ; __fastcall: ecx = channel, pops its stack argument
        pop ecx
        ret 4
    }
}

static void __fastcall hy_synth_advance(oo_synth *s, void *edx, int32_t n)
{
    (void)edx;
    COUNT(P_SYNTH_ADVANCE);
    oo_synth_advance(s, n);
}

/* __cdecl in the original. It tests only the low byte of `flush`. */
static int32_t __cdecl hy_resample(oo_decimator *dec, oo_interpolator *itp, const int16_t *src, int16_t *dst,
                                   int32_t n, uint32_t flush)
{
    int32_t r;
    COUNT(P_RESAMPLE);
    r = oo_resample(dec, itp, src, dst, n, (uint8_t)flush);
    /* self-test: the natural voices are resampled here (flush set) */
    if (g_selftest == P_RESAMPLE && r > 0) dst[0] ^= 1;
    return r;
}

static void __fastcall interp_clear_impl(oo_interpolator *itp)
{
    COUNT(P_INTERP_CLEAR);
    oo_interp_clear(itp);
}

/* The original 0x23415CA0 leaves ecx unchanged, and the resampler set-up
 * 0x234162E0 (original code, run for every utterance) relies on that: it
 * calls 0x23415D10 next without reloading ecx (tools/ida/reg_assumptions.py). */
static __declspec(naked) void hy_interp_clear(void)
{
    __asm {
        push ecx                 ; keep the interpolator for the caller
        call interp_clear_impl   ; __fastcall: ecx = interpolator
        pop ecx
        ret
    }
}

static void __fastcall hy_decim_clear(oo_decimator *dec, void *edx)
{
    (void)edx;
    COUNT(P_DECIM_CLEAR);
    oo_decim_clear(dec);
}

static void __fastcall hy_sfx_clear(oo_sfx_source *sfx, void *edx)
{
    (void)edx;
    COUNT(P_SFX_CLEAR);
    oo_sfx_clear(sfx);
}

/* The original returns its answer in al, with the high byte of the last
 * 16-bit field it read (synth +0x61B94, unit_params[OO_UP_JOIN]) in ah. 0x2340EFB0 passes all of eax
 * on as a char argument, so return the same eax. */
static uint32_t __fastcall hy_units_join_long(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_UNITS_JOIN_LONG);
    return ((uint32_t)(uint16_t)s->unit_params[OO_UP_JOIN] & 0xFF00u) | oo_units_join_long(s);
}

static int32_t __fastcall hy_units_gain(oo_synth *s, void *edx, int32_t pos, const int16_t *block, int32_t level,
                                        int32_t n)
{
    (void)edx;
    COUNT(P_UNITS_GAIN);
    return oo_units_gain(s, pos, block, level, n);
}

static int32_t __fastcall hy_units_data_offset(oo_synth *s, void *edx, int32_t rel)
{
    (void)edx;
    COUNT(P_UNITS_DATA_OFFSET);
    return oo_units_data_offset(s, rel);
}

static oo_g722 *__fastcall hy_g722_reset(oo_g722 *st, void *edx)
{
    (void)edx;
    COUNT(P_G722_RESET);
    return oo_g722_reset(st);
}

static int32_t __fastcall hy_units_choose(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_UNITS_CHOOSE);
    return oo_units_choose(s);
}

static int32_t __fastcall hy_units_params(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_UNITS_PARAMS);
    return oo_units_params(s);
}

static int32_t __fastcall hy_units_level(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_UNITS_LEVEL);
    return oo_units_level(s);
}

static int32_t __fastcall hy_pitch_at(oo_pitch *p, void *edx, int32_t t_ms, const oo_contour *c, int32_t time_left,
                                      int32_t f61AA8, const int32_t *params)
{
    (void)edx;
    COUNT(P_PITCH_AT);
    return oo_pitch_at(p, t_ms, c, time_left, f61AA8, params);
}

static int32_t __fastcall hy_formant_synth(oo_synth *s, void *edx, void *unit_synth, int16_t *params, uint32_t flags,
                                           int16_t *block, int32_t *count)
{
    (void)edx;
    COUNT(P_FORMANT_SYNTH);
    return oo_formant_synth(s, unit_synth, params, flags, block, count);
}

static void __fastcall hy_biquad_run_d(oo_biquad *f, void *edx, const double *in, double *out, int32_t n)
{
    (void)edx;
    COUNT(P_BIQUAD_RUN_D);
    oo_biquad_run_d(f, in, out, n);
}

static void __fastcall hy_biquad_run_d_noB2(oo_biquad *f, void *edx, const double *in, double *out, int32_t n)
{
    (void)edx;
    COUNT(P_BIQUAD_RUN_D_NOB2);
    oo_biquad_run_d_noB2(f, in, out, n);
}

static void __fastcall hy_biquad_add_d(oo_biquad *f, void *edx, const double *in, double *out, int32_t n)
{
    (void)edx;
    COUNT(P_BIQUAD_ADD_D);
    oo_biquad_add_d(f, in, out, n);
}

static void __fastcall hy_biquad_add_d_noB2(oo_biquad *f, void *edx, const double *in, double *out, int32_t n)
{
    (void)edx;
    COUNT(P_BIQUAD_ADD_D_NOB2);
    oo_biquad_add_d_noB2(f, in, out, n);
}

static void __fastcall hy_biquad_run_first(oo_biquad *f, void *edx, const double *in, double *out, int32_t n)
{
    (void)edx;
    COUNT(P_BIQUAD_RUN_FIRST);
    oo_biquad_run_first(f, in, out, n);
}

static void __fastcall hy_biquad_run_d16(oo_biquad *f, void *edx, const double *in, int16_t *out, int32_t n)
{
    (void)edx;
    COUNT(P_BIQUAD_RUN_D16);
    oo_biquad_run_d16(f, in, out, n);
}

static void __fastcall hy_biquad_preset(oo_biquad *f, void *edx, double x)
{
    (void)edx;
    COUNT(P_BIQUAD_PRESET);
    oo_biquad_preset(f, x);
}

static int32_t __cdecl hy_freq_warp(int32_t f)
{
    COUNT(P_FREQ_WARP);
    return oo_freq_warp(f);
}

static int32_t __cdecl hy_freq_unwarp(int32_t f)
{
    COUNT(P_FREQ_UNWARP);
    return oo_freq_unwarp(f);
}

static int32_t __cdecl hy_argmin_abs(const int16_t *x, int32_t n)
{
    COUNT(P_ARGMIN_ABS);
    return oo_argmin_abs(x, n);
}

/* __stdcall; ecx is loaded by the caller but not used. */
static void __stdcall hy_level_correct(int16_t *p, uint32_t warped)
{
    COUNT(P_LEVEL_CORRECT);
    oo_level_correct(p, (uint8_t)warped);
}

/* The flags of these two are tested as bytes. */
static void __fastcall hy_fs_set_params(oo_fsynth *s, void *edx, const oo_source *src, const int16_t *params,
                                        uint32_t warp, uint32_t flags)
{
    (void)edx;
    COUNT(P_FS_SET_PARAMS);
    oo_fs_set_params(s, src, params, (uint8_t)warp, (uint8_t)flags);
}

static void __fastcall hy_fs_changes(oo_fsynth *s, void *edx, uint32_t all, uint32_t all_pitch, uint8_t *changed)
{
    (void)edx;
    COUNT(P_FS_CHANGES);
    oo_fs_changes(s, (uint8_t)all, (uint8_t)all_pitch, changed);
}

static void __fastcall hy_fs_smooth_one(oo_fsynth *s, void *edx, int32_t k, int32_t scale)
{
    (void)edx;
    COUNT(P_FS_SMOOTH_ONE);
    oo_fs_smooth_one(s, k, scale);
}

static void __fastcall hy_fs_smooth(oo_fsynth *s, void *edx)
{
    (void)edx;
    COUNT(P_FS_SMOOTH);
    oo_fs_smooth(s);
}

static void __fastcall hy_fs_clear_filters(oo_fsynth *s, void *edx)
{
    (void)edx;
    COUNT(P_FS_CLEAR_FILTERS);
    oo_fs_clear_filters(s);
}

static void __fastcall hy_fs_noise(oo_fsynth *s, void *edx, double *out, int32_t n)
{
    (void)edx;
    COUNT(P_FS_NOISE);
    oo_fs_noise(s, out, n);
}

/* The callers of these two use ecx (the object) again afterwards. */
static void __fastcall band_mix_impl(oo_fsynth *s, void *edx, int32_t b, const double *voiced, const double *noise)
{
    (void)edx;
    COUNT(P_FS_BAND_MIX);
    oo_fs_band_mix(s, b, voiced, noise);
}

static __declspec(naked) void hy_fs_band_mix(void)
{
    __asm {
        push ecx                 ; keep the object for the caller
        push dword ptr [esp+16]  ; noise
        push dword ptr [esp+16]  ; voiced
        push dword ptr [esp+16]  ; b
        call band_mix_impl       ; __fastcall: ecx = object, pops its three stack arguments
        pop ecx
        ret 12
    }
}

static void __fastcall band_level_impl(oo_fsynth *s, void *edx, int32_t b, double *buf)
{
    (void)edx;
    COUNT(P_FS_BAND_LEVEL);
    oo_fs_band_level(s, b, buf);
}

static __declspec(naked) void hy_fs_band_level(void)
{
    __asm {
        push ecx                 ; keep the object for the caller
        push dword ptr [esp+12]  ; buf
        push dword ptr [esp+12]  ; b
        call band_level_impl     ; __fastcall: ecx = object, pops its two stack arguments
        pop ecx
        ret 8
    }
}

static void __fastcall hy_fs_pulse_reset(oo_fsynth *s, void *edx, double num, double den)
{
    (void)edx;
    COUNT(P_FS_PULSE_RESET);
    oo_fs_pulse_reset(s, num, den);
}

/* The second argument is not used. */
static uint32_t __fastcall hy_fs_pulse(oo_fsynth *s, void *edx, double *out, int32_t unused, double pitch,
                                       double speed, int32_t *count)
{
    (void)edx;
    (void)unused;
    COUNT(P_FS_PULSE);
    return oo_fs_pulse(s, out, pitch, speed, count);
}

static int32_t __fastcall hy_fs_pulse_chunks(oo_fsynth *s, void *edx, double *out, int32_t *vals, int32_t unused)
{
    (void)edx;
    (void)unused;
    COUNT(P_FS_PULSE_CHUNKS);
    return oo_fs_pulse_chunks(s, out, vals);
}

/* The period argument only goes on to 0x2341D680, which does not use it. */
static int32_t __fastcall hy_fs_source(oo_fsynth *s, void *edx, double *out, int32_t *vals, int32_t period)
{
    (void)edx;
    (void)period;
    COUNT(P_FS_SOURCE);
    return oo_fs_source(s, out, vals);
}

static void __fastcall hy_fs_cascade(oo_fsynth *s, void *edx)
{
    (void)edx;
    COUNT(P_FS_CASCADE);
    oo_fs_cascade(s);
}

static void __fastcall hy_fs_parallel(oo_fsynth *s, void *edx)
{
    (void)edx;
    COUNT(P_FS_PARALLEL);
    oo_fs_parallel(s);
}

/* The flag is tested as a byte. */
static void __fastcall hy_fs_reset(oo_fsynth *s, void *edx, uint32_t cascade)
{
    (void)edx;
    COUNT(P_FS_RESET);
    oo_fs_reset(s, (uint8_t)cascade);
}

static oo_fsynth *__fastcall hy_fs_construct(oo_fsynth *s, void *edx, int32_t rate)
{
    (void)edx;
    COUNT(P_FS_CONSTRUCT);
    return oo_fs_construct(s, rate);
}

/* The destructors: __thiscall, called as __fastcall with an unused edx. */
#define HY_THIS(name, P, type, fn)                     \
    static void __fastcall name(type *self, void *edx) \
    {                                                  \
        (void)edx;                                     \
        COUNT(P);                                      \
        fn(self);                                      \
    }
HY_THIS(hy_channel_destroy, P_CHANNEL_DESTROY, oo_channel, oo_channel_destroy)
HY_THIS(hy_channel_aux_destroy, P_CHANNEL_AUX_DESTROY, oo_channel_aux, oo_channel_aux_destroy)
HY_THIS(hy_voice_release, P_VOICE_RELEASE, oo_voice_entry, oo_voice_entry_release)
HY_THIS(hy_cached_file_release, P_CACHED_FILE_RELEASE, oo_cached_file, oo_cached_file_release)
HY_THIS(hy_file_unmap, P_FILE_UNMAP, oo_file_view, oo_file_unmap)
HY_THIS(hy_texts_destroy, P_TEXTS_DESTROY, oo_symbol, oo_symbol_destroy)
HY_THIS(hy_grammar_destroy, P_GRAMMAR_DESTROY, oo_symbol, oo_symbol_destroy)
HY_THIS(hy_phoneme_destroy, P_PHONEME_DESTROY, oo_symbol, oo_symbol_destroy)
HY_THIS(hy_prosody_destroy, P_PROSODY_DESTROY, oo_symbol, oo_symbol_destroy)
HY_THIS(hy_text_queue_destroy, P_TEXT_QUEUE_DESTROY, oo_text_queue, oo_text_queue_destroy)
HY_THIS(hy_effects_destroy, P_EFFECTS_DESTROY, oo_effects, oo_effects_destroy)
HY_THIS(hy_sfx_destroy, P_SFX_DESTROY, oo_sfx_source, oo_sfx_destroy)
HY_THIS(hy_synth_destroy, P_SYNTH_DESTROY, oo_synth, oo_synth_destroy)
HY_THIS(hy_synth_clear_positions, P_SYNTH_CLEAR_POSITIONS, oo_synth, oo_synth_clear_positions)
HY_THIS(hy_synth_part_destroy, P_SYNTH_PART_DESTROY, oo_synth_part, oo_synth_part_destroy)
HY_THIS(hy_unit_cache_destroy, P_UNIT_CACHE_DESTROY, oo_unit_cache, oo_unit_cache_destroy)
HY_THIS(hy_decoder_destroy, P_DECODER_DESTROY, oo_decoder, oo_decoder_destroy)
HY_THIS(hy_decoder_free, P_DECODER_FREE, oo_decoder, oo_decoder_free)
HY_THIS(hy_dec_aux_destroy, P_DEC_AUX_DESTROY, oo_dec_aux, oo_dec_aux_destroy)
HY_THIS(hy_dec_store_destroy, P_DEC_STORE_DESTROY, oo_dec_store, oo_dec_store_destroy)
HY_THIS(hy_dec_entry_destroy, P_DEC_ENTRY_DESTROY, oo_dec_entry, oo_dec_entry_destroy)
HY_THIS(hy_list_destroy, P_LIST_DESTROY, oo_list, oo_list_destroy)
HY_THIS(hy_buffer_release, P_BUFFER_RELEASE, oo_buffer, oo_buffer_release)
HY_THIS(hy_interp_destroy, P_INTERP_DESTROY, oo_interpolator, oo_interp_destroy)
HY_THIS(hy_interp_free, P_INTERP_FREE, oo_interpolator, oo_interp_free)
HY_THIS(hy_decim_destroy, P_DECIM_DESTROY, oo_decimator, oo_decim_destroy)

/* The constructors return the object; their callers read it. */
static oo_interpolator *__fastcall hy_interp_init(oo_interpolator *itp, void *edx, int32_t taps)
{
    (void)edx;
    COUNT(P_INTERP_INIT);
    return oo_interp_init(itp, taps);
}

static oo_decimator *__fastcall hy_decim_init(oo_decimator *dec, void *edx, int32_t taps)
{
    (void)edx;
    COUNT(P_DECIM_INIT);
    return oo_decim_init(dec, taps);
}

static oo_buffer *__fastcall hy_buffer_init(oo_buffer *b, void *edx, int32_t count, int32_t elem)
{
    (void)edx;
    COUNT(P_BUFFER_INIT);
    return oo_buffer_init(b, count, elem);
}

static void *__fastcall hy_buffer_reserve(oo_buffer *b, void *edx, int32_t count)
{
    (void)edx;
    COUNT(P_BUFFER_RESERVE);
    return oo_buffer_reserve(b, count);
}

static oo_synth *__fastcall hy_synth_init(oo_synth *s, void *edx, oo_channel_aux *aux, int32_t *voice_slot,
                                          oo_sfx_source *sfx, int32_t rate)
{
    (void)edx;
    COUNT(P_SYNTH_INIT);
    return oo_synth_init(s, aux, voice_slot, sfx, rate);
}

static oo_channel *__fastcall hy_channel_init(oo_channel *ch, void *edx, int32_t index, int32_t rate)
{
    (void)edx;
    COUNT(P_CHANNEL_INIT);
    return oo_channel_init(ch, index, rate);
}

static int32_t __fastcall hy_channel_clear_output(oo_channel *ch, void *edx)
{
    (void)edx;
    COUNT(P_CHANNEL_CLEAR_OUTPUT);
    return oo_channel_clear_output(ch);
}

HY_THIS(hy_synth_reload_params, P_SYNTH_RELOAD_PARAMS, oo_synth, oo_synth_reload_params)

static int32_t __fastcall hy_channel_set_method(oo_channel *ch, void *edx, int32_t method, oo_audio_fn callback)
{
    (void)edx;
    COUNT(P_CHANNEL_SET_METHOD);
    return oo_channel_set_method(ch, method, callback);
}

/* The original returns ReleaseSemaphore's result; no caller reads it. */
static int32_t __fastcall hy_channel_unlock(oo_channel *ch, void *edx)
{
    (void)edx;
    COUNT(P_CHANNEL_UNLOCK);
    oo_channel_unlock(ch);
    return 1;
}

static oo_synth_slot *__fastcall hy_synth_slot_init(oo_synth_slot *r, void *edx)
{
    (void)edx;
    COUNT(P_SYNTH_SLOT_INIT);
    return oo_synth_slot_init(r);
}

static oo_tracks *__fastcall hy_tracks_init(oo_tracks *t, void *edx)
{
    (void)edx;
    COUNT(P_TRACKS_INIT);
    return oo_tracks_init(t);
}

static oo_list *__fastcall hy_list_init(oo_list *l, void *edx, uint32_t count, int32_t n, int32_t size)
{
    (void)edx;
    COUNT(P_LIST_INIT);
    return oo_list_init(l, count, n, size);
}

HY_THIS(hy_list_reset, P_LIST_RESET, oo_list, oo_list_reset)

/* __stdcall: the original's `this` (in ecx) is not used. */
static void __stdcall hy_params_defaults(int32_t *params)
{
    COUNT(P_PARAMS_DEFAULTS);
    oo_params_defaults(params);
}

static void __fastcall hy_params_copy(oo_channel_aux *aux, void *edx, int32_t *params)
{
    (void)edx;
    COUNT(P_PARAMS_COPY);
    oo_params_copy(aux, params);
}

static int32_t __fastcall hy_synth_part_reset(oo_synth_part *p, void *edx)
{
    (void)edx;
    COUNT(P_SYNTH_PART_RESET);
    return oo_synth_part_reset(p);
}

/* 0x23412E00 calls 0x23412D50 right after this, with the synthesiser still
 * in ecx. */
static int32_t __fastcall synth_reset_impl(oo_synth *s)
{
    COUNT(P_SYNTH_RESET);
    return oo_synth_reset(s);
}
static __declspec(naked) void hy_synth_reset(void)
{
    __asm {
        push ecx                 ; keep the synthesiser for the caller
        call synth_reset_impl    ; __fastcall: ecx = synthesiser
        pop ecx
        ret
    }
}

static oo_synth *__fastcall hy_synth_reset_positions(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_SYNTH_RESET_POSITIONS);
    return oo_synth_reset_positions(s);
}

/* The flags are tested as bytes. */
static void __fastcall hy_synth_set_voice(oo_synth *s, void *edx, int32_t language, int32_t voice, uint32_t set_pitch,
                                          uint32_t set_scale)
{
    (void)edx;
    COUNT(P_SYNTH_SET_VOICE);
    oo_synth_set_voice(s, language, voice, (uint8_t)set_pitch, (uint8_t)set_scale);
}

static oo_effects *__fastcall hy_effects_init(oo_effects *e, void *edx)
{
    (void)edx;
    COUNT(P_EFFECTS_INIT);
    return oo_effects_init(e);
}

static int16_t __fastcall hy_effects_setup(oo_effects *e, void *edx)
{
    (void)edx;
    COUNT(P_EFFECTS_SETUP);
    return oo_effects_setup(e);
}

HY_THIS(hy_effects_unload, P_EFFECTS_UNLOAD, oo_effects, oo_effects_unload)

static void __cdecl hy_resample_setup(oo_decimator *dec, oo_interpolator *itp, int32_t rate_in, int32_t rate_out)
{
    COUNT(P_RESAMPLE_SETUP);
    oo_resample_setup(dec, itp, rate_in, rate_out);
}

static void __cdecl hy_voice_release_locked(oo_voice_entry *v)
{
    COUNT(P_VOICE_RELEASE_LOCKED);
    oo_voice_entry_release_locked(v);
}

static int32_t __cdecl hy_cached_file_find(const oo_cached_file *table, int32_t id)
{
    COUNT(P_CACHED_FILE_FIND);
    return oo_cached_file_find(table, id);
}

static void __fastcall hy_fs_destruct(oo_fsynth *s, void *edx)
{
    (void)edx;
    COUNT(P_FS_DESTRUCT);
    oo_fs_destruct(s);
}

static const int16_t *__cdecl hy_window_build(int32_t size)
{
    COUNT(P_WINDOW_BUILD);
    return oo_window_build(size);
}

static void __cdecl hy_window_release(void)
{
    COUNT(P_WINDOW_RELEASE);
    oo_window_release();
}

static void __fastcall hy_biquad_set_gain_at(oo_biquad *f, void *edx, double target, int freq)
{
    (void)edx;
    COUNT(P_BIQUAD_SET_GAIN_AT);
    oo_biquad_set_gain_at(f, target, freq);
}

static int32_t __cdecl hy_mul_q14(int32_t a, int32_t b)
{
    COUNT(P_MUL_Q14);
    return oo_mul_q14(a, b);
}

static void __cdecl hy_fade_linear(int16_t *x, int32_t n, int32_t in, int32_t out)
{
    COUNT(P_FADE_LINEAR);
    oo_fade_linear(x, n, in, out);
}

static void __cdecl hy_overlap_add(int16_t *x, int16_t *saved, int32_t n, int32_t prev, int32_t keep)
{
    COUNT(P_OVERLAP_ADD);
    oo_overlap_add(x, saved, n, prev, keep);
}

/* Choosing and loading voices (src/engine/voicedata.c, voicefile.c). */
static int32_t __cdecl hy_voice_lookup(int32_t language, int32_t voice, int32_t current, oo_voice_list *list)
{
    COUNT(P_VOICE_LOOKUP);
    return oo_voice_lookup(language, voice, current, list);
}

static int32_t __fastcall hy_voice_list_find(const oo_voice_list *list, void *edx, int32_t language, int32_t nth)
{
    (void)edx;
    COUNT(P_VOICE_LIST_FIND);
    return oo_voice_list_find(list, language, nth);
}

static int32_t __cdecl hy_voice_select(int32_t current, int32_t index, oo_voice_list *list)
{
    COUNT(P_VOICE_SELECT);
    return oo_voice_select(current, index, list);
}

static uint32_t __fastcall hy_cached_file_open(oo_cached_file *f, void *edx, const uint16_t *path, int32_t id,
                                               uint32_t map)
{
    (void)edx;
    COUNT(P_CACHED_FILE_OPEN);
    return oo_cached_file_open(f, path, id, (uint8_t)map);
}

static void __cdecl hy_language_folders_init(void)
{
    COUNT(P_LANGUAGE_FOLDERS_INIT);
    oo_language_folders_init();
}

static oo_voice_header *__fastcall hy_voice_header_init(oo_voice_header *h, void *edx)
{
    (void)edx;
    COUNT(P_VOICE_HEADER_INIT);
    return oo_voice_header_init(h);
}

static oo_voice_header *__fastcall hy_voice_header_defaults(oo_voice_header *h, void *edx)
{
    (void)edx;
    COUNT(P_VOICE_HEADER_DEFAULTS);
    return oo_voice_header_defaults(h);
}

HY_THIS(hy_voice_header_reset, P_VOICE_HEADER_RESET, oo_voice_header, oo_voice_header_reset)

static uint32_t __fastcall hy_voice_header_parse(oo_voice_header *h, void *edx, const uint8_t *unit,
                                                 uint32_t no_checksum)
{
    (void)edx;
    COUNT(P_VOICE_HEADER_PARSE);
    return oo_voice_header_parse(h, unit, (uint8_t)no_checksum);
}

static uint32_t __cdecl hy_file_header_check(const oo_file_header *h, const uint16_t *format)
{
    COUNT(P_FILE_HEADER_CHECK);
    return oo_file_header_check(h, format);
}

/* The text classes (src/text/symbols.c): the resets are their virtual
 * method 2, which original code calls through the method tables. */
HY_THIS(hy_symbol_refresh, P_SYMBOL_REFRESH, oo_symbol, oo_symbol_refresh)
HY_THIS(hy_text_queue_reset, P_TEXT_QUEUE_RESET, oo_text_queue, oo_text_queue_reset)
HY_THIS(hy_isymbol_reset, P_ISYMBOL_RESET, oo_symbol, oo_isymbol_reset)
HY_THIS(hy_texts_reset, P_TEXTS_RESET, oo_symbol, oo_texts_reset)
HY_THIS(hy_grammar_reset, P_GRAMMAR_RESET, oo_symbol, oo_grammar_reset)
HY_THIS(hy_phoneme_reset, P_PHONEME_RESET, oo_symbol, oo_phoneme_reset)

static oo_sym *__cdecl hy_sym_boundary(oo_sym *s)
{
    COUNT(P_SYM_BOUNDARY);
    return oo_sym_boundary(s);
}

static oo_sym *__cdecl hy_sym_blank(oo_sym *s, const uint16_t *tmpl)
{
    COUNT(P_SYM_BLANK);
    return oo_sym_blank(s, tmpl);
}

/* The list's queue operations (src/common/buffer.c) and the rule
 * interpreter's helpers (src/text/rules.c). */
HY_THIS(hy_buffer_free, P_BUFFER_FREE, oo_buffer, oo_buffer_free)

static uint32_t __fastcall hy_list_peek(oo_list *l, void *edx, void *out)
{
    (void)edx;
    COUNT(P_LIST_PEEK);
    return oo_list_peek(l, out);
}

static uint32_t __fastcall hy_list_advance(oo_list *l, void *edx)
{
    (void)edx;
    COUNT(P_LIST_ADVANCE);
    return oo_list_advance(l);
}

static uint32_t __fastcall hy_list_get(oo_list *l, void *edx, void *out)
{
    (void)edx;
    COUNT(P_LIST_GET);
    return oo_list_get(l, out);
}

static void __fastcall hy_list_push(oo_list *l, void *edx, const void *in)
{
    (void)edx;
    COUNT(P_LIST_PUSH);
    oo_list_push(l, in);
}

static int32_t __cdecl hy_key_search(const uint16_t *keys, uint32_t key, int32_t n)
{
    COUNT(P_KEY_SEARCH);
    return oo_key_search(keys, (uint16_t)key, n);
}

static const uint16_t *__cdecl hy_wcs_last(const uint16_t *s)
{
    COUNT(P_WCS_LAST);
    return oo_wcs_last(s);
}

static const uint16_t *__cdecl hy_wcs_after(const uint16_t *s)
{
    COUNT(P_WCS_AFTER);
    return oo_wcs_after(s);
}

static int32_t __cdecl hy_sym_match(const oo_sym *sym, const uint16_t *str, int32_t step)
{
    COUNT(P_SYM_MATCH);
    return oo_sym_match(sym, str, step);
}

static oo_rule_parts *__cdecl hy_rule_split(const uint16_t *rule, oo_rule_parts *p)
{
    COUNT(P_RULE_SPLIT);
    return oo_rule_split(rule, p);
}

static uint32_t __cdecl hy_is_clause_end(uint32_t c)
{
    COUNT(P_IS_CLAUSE_END);
    return oo_is_clause_end((uint16_t)c);
}

static int32_t __fastcall hy_voice_list_find_key(const oo_voice_list *list, void *edx, uint32_t key)
{
    (void)edx;
    COUNT(P_VOICE_LIST_FIND_KEY);
    return oo_voice_list_find_key(list, key);
}

/* The text classes' virtual methods (src/text/classes.c), which the
 * original calls through the method tables. */
static uint32_t __fastcall hy_symbol_at_flagless(oo_symbol *s, void *edx)
{
    (void)edx;
    COUNT(P_SYMBOL_AT_FLAGLESS);
    return (uint32_t)oo_symbol_at_flagless(s);
}

#define HY_MATCH(name, P, fn)                                                                   \
    static int32_t __fastcall name(oo_symbol *s, void *edx, oo_sym **c, uint32_t code, int32_t step) \
    {                                                                                           \
        (void)edx;                                                                              \
        COUNT(P);                                                                               \
        return fn(s, c, code, step);                                                            \
    }
HY_MATCH(hy_texts_match, P_TEXTS_MATCH, oo_texts_match)
HY_MATCH(hy_grammar_match, P_GRAMMAR_MATCH, oo_grammar_match)
HY_MATCH(hy_phoneme_match, P_PHONEME_MATCH, oo_phoneme_match)
HY_MATCH(hy_prosody_match, P_PROSODY_MATCH, oo_prosody_match)

#define HY_BYTE1(name, P, fn)                                                \
    static uint32_t __fastcall name(oo_symbol *s, void *edx, int32_t a)      \
    {                                                                        \
        (void)edx;                                                           \
        COUNT(P);                                                            \
        return fn(s, a);                                                     \
    }
HY_BYTE1(hy_texts_skim, P_TEXTS_SKIM, oo_texts_skim)
HY_BYTE1(hy_isymbol_skim, P_ISYMBOL_SKIM, oo_isymbol_skim)
HY_BYTE1(hy_texts_room, P_TEXTS_ROOM, oo_texts_room)
HY_BYTE1(hy_phoneme_room, P_PHONEME_ROOM, oo_phoneme_room)
HY_BYTE1(hy_isymbol_room, P_ISYMBOL_ROOM, oo_isymbol_room)

static void __fastcall hy_isymbol_terminate(oo_symbol *s, void *edx, int32_t f0E, int32_t f10)
{
    (void)edx;
    COUNT(P_ISYMBOL_TERMINATE);
    oo_isymbol_terminate(s, f0E, f10);
}

static int32_t __fastcall hy_isymbol_add_chars(oo_symbol *s, void *edx, const uint8_t *chars, uint32_t key, int32_t f0C,
                                               int32_t f0E, int32_t f10, uint32_t count)
{
    (void)edx;
    COUNT(P_ISYMBOL_ADD_CHARS);
    return oo_isymbol_add_chars(s, chars, key, f0C, f0E, f10, count);
}

#define HY_TAKE(name, P, fn)                                                  \
    static void __fastcall name(oo_symbol *s, void *edx, oo_symbol *from)     \
    {                                                                         \
        (void)edx;                                                            \
        COUNT(P);                                                             \
        fn(s, from);                                                          \
    }
HY_TAKE(hy_isymbol_take, P_ISYMBOL_TAKE, oo_isymbol_take)
HY_TAKE(hy_grammar_take, P_GRAMMAR_TAKE, oo_grammar_take)
HY_TAKE(hy_phoneme_take, P_PHONEME_TAKE, oo_phoneme_take)

static void __fastcall hy_symbol_copy(oo_symbol *s, void *edx, oo_symbol *from, int32_t n)
{
    (void)edx;
    COUNT(P_SYMBOL_COPY);
    oo_symbol_copy(s, from, n);
}

static void __cdecl hy_sym_from_char(oo_sym *s, uint32_t c, const oo_char_table *t)
{
    COUNT(P_SYM_FROM_CHAR);
    oo_sym_from_char(s, (uint16_t)c, t);
}

static int32_t __cdecl hy_char_search(uint32_t c, const uint8_t *entries, uint32_t count)
{
    COUNT(P_CHAR_SEARCH);
    return oo_char_search((uint16_t)c, entries, count);
}

/* The rule interpreter, the text stages and the queue's pump
 * (src/text/rules.c, src/text/queue.c) and the parameters they change. */
static uint32_t __fastcall hy_params_set(const oo_channel_aux *aux, void *edx, int32_t *params, int32_t k, int32_t v)
{
    (void)edx;
    COUNT(P_PARAMS_SET);
    return oo_params_set(aux, params, k, v);
}

static uint32_t __cdecl hy_params_apply_list(oo_list *list, const oo_channel_aux *aux, int32_t *params, uint32_t all)
{
    COUNT(P_PARAMS_APPLY_LIST);
    return oo_params_apply_list(list, aux, params, (uint8_t)all);
}

static void __fastcall hy_rules_param_changes(oo_symbol *src, void *edx, const oo_symbol *dst)
{
    (void)edx;
    COUNT(P_RULES_PARAM_CHANGES);
    oo_rules_param_changes(src, dst);
}

static void __fastcall hy_rules_runs(oo_symbol *s, void *edx, const oo_sym *syms, uint32_t mask, uint32_t count)
{
    (void)edx;
    COUNT(P_RULES_RUNS);
    oo_rules_runs(s, syms, mask, count);
}

static uint32_t __fastcall hy_rules_try(oo_symbol *src, void *edx, oo_symbol *dst, oo_rule_parts *p, int32_t off,
                                        int32_t flags)
{
    (void)edx;
    COUNT(P_RULES_TRY);
    return (uint16_t)oo_rules_try(src, dst, p, off, flags);
}

static void __fastcall hy_rules_apply(oo_symbol *dst, void *edx, oo_symbol *src, const oo_rule_parts *p, int32_t off)
{
    (void)edx;
    COUNT(P_RULES_APPLY);
    oo_rules_apply(dst, src, p, off);
}

static uint32_t __fastcall hy_rules_run(oo_symbol *src, void *edx, oo_symbol *dst, uint32_t count, int32_t flags)
{
    (void)edx;
    COUNT(P_RULES_RUN);
    return (uint16_t)oo_rules_run(src, dst, count, flags);
}

static void __fastcall hy_rules_stage(oo_symbol *src, void *edx, oo_symbol *dst, int32_t flags)
{
    (void)edx;
    COUNT(P_RULES_STAGE);
    oo_rules_stage(src, dst, flags);
}

static void __fastcall hy_rules_stage_input(oo_symbol *src, void *edx, oo_symbol *dst, uint32_t count, int32_t flags)
{
    (void)edx;
    COUNT(P_RULES_STAGE_INPUT);
    oo_rules_stage_input(src, dst, count, flags);
}

static void __fastcall hy_rules_words(oo_symbol *src, void *edx, oo_symbol *dst, int32_t flags)
{
    (void)edx;
    COUNT(P_RULES_WORDS);
    oo_rules_words(src, dst, flags);
}

static void __fastcall hy_rules_word_classes(oo_symbol *s, void *edx, oo_symbol *words)
{
    (void)edx;
    COUNT(P_RULES_WORD_CLASSES);
    oo_rules_word_classes(s, words);
}

static void __fastcall hy_rules_marks(oo_symbol *src, void *edx, oo_symbol *dst)
{
    (void)edx;
    COUNT(P_RULES_MARKS);
    oo_rules_marks(src, dst);
}

static void __cdecl hy_rules_stress(oo_sym *p, const oo_sym *q, uint32_t n, int32_t m)
{
    COUNT(P_RULES_STRESS);
    oo_rules_stress(p, q, n, m);
}

static void __fastcall hy_rules_stress_from(oo_symbol *s, void *edx, const oo_symbol *prosody)
{
    (void)edx;
    COUNT(P_RULES_STRESS_FROM);
    oo_rules_stress_from(s, prosody);
}

static int32_t __fastcall hy_text_scan_input(oo_symbol *s, void *edx, uint8_t *done)
{
    (void)edx;
    COUNT(P_TEXT_SCAN_INPUT);
    return oo_text_scan_input(s, done);
}

static void __fastcall hy_text_pipeline(oo_text_queue *q, void *edx, int32_t n)
{
    (void)edx;
    COUNT(P_TEXT_PIPELINE);
    oo_text_pipeline(q, n);
}

static void __fastcall hy_text_queue_output(oo_text_queue *q, void *edx, oo_list *units)
{
    (void)edx;
    COUNT(P_TEXT_QUEUE_OUTPUT);
    oo_text_queue_output(q, units);
}

static int32_t __fastcall hy_text_queue_pump(oo_text_queue *q, void *edx, oo_list *units)
{
    (void)edx;
    COUNT(P_TEXT_QUEUE_PUMP);
    return oo_text_queue_pump(q, units);
}

/* The text input, the queue's helpers for the text API and the parameter
 * changes that come with the text (src/text/input.c, src/text/queue.c). */
static uint32_t __fastcall hy_texts_add_text(oo_symbol *s, void *edx, const uint16_t *text, int32_t n,
                                             const oo_tts_param *p, uint32_t count)
{
    (void)edx;
    COUNT(P_TEXTS_ADD_TEXT);
    return oo_texts_add_text(s, text, n, p, count);
}

static void __fastcall hy_symbol_add_newline(oo_symbol *s, void *edx)
{
    (void)edx;
    COUNT(P_SYMBOL_ADD_NEWLINE);
    oo_symbol_add_newline(s);
}

static void __fastcall hy_symbol_load_params(oo_symbol *s, void *edx)
{
    (void)edx;
    COUNT(P_SYMBOL_LOAD_PARAMS);
    oo_symbol_load_params(s);
}

static void __fastcall hy_symbol_queue_change(oo_symbol *s, void *edx, const int32_t *change)
{
    (void)edx;
    COUNT(P_SYMBOL_QUEUE_CHANGE);
    oo_symbol_queue_change(s, change);
}

static uint16_t *__cdecl hy_syms_to_text(uint16_t *out, const oo_sym *s, uint32_t n)
{
    COUNT(P_SYMS_TO_TEXT);
    return oo_syms_to_text(out, s, n);
}

static uint32_t __cdecl hy_param_mask(const oo_tts_param *p)
{
    COUNT(P_PARAM_MASK);
    return oo_param_mask(p);
}

static uint32_t __cdecl hy_voice_key_find(int32_t language, int32_t voice, uint32_t *key)
{
    COUNT(P_VOICE_KEY_FIND);
    return oo_voice_key_find(language, voice, key);
}

/* A method of the one language table: `this` is always it. */
static int32_t __fastcall hy_language_index(const void *table, void *edx, int32_t id)
{
    (void)table;
    (void)edx;
    COUNT(P_LANGUAGE_INDEX);
    return oo_language_index(id);
}

static void __fastcall hy_text_queue_clear(oo_text_queue *q, void *edx)
{
    (void)edx;
    COUNT(P_TEXT_QUEUE_CLEAR);
    oo_text_queue_clear(q);
}

static uint32_t __fastcall hy_text_queue_input(oo_text_queue *q, void *edx, const uint16_t *text, int32_t n,
                                               const oo_tts_param *p, uint32_t count)
{
    (void)edx;
    COUNT(P_TEXT_QUEUE_INPUT);
    return oo_text_queue_input(q, text, n, p, count);
}

static void __fastcall hy_text_queue_load_params(oo_text_queue *q, void *edx)
{
    (void)edx;
    COUNT(P_TEXT_QUEUE_LOAD_PARAMS);
    oo_text_queue_load_params(q);
}

static uint32_t __fastcall hy_text_queue_changes(oo_text_queue *q, void *edx, const oo_tts_param *p, uint32_t count)
{
    (void)edx;
    COUNT(P_TEXT_QUEUE_CHANGES);
    return oo_text_queue_changes(q, p, count);
}

static uint32_t __fastcall hy_text_queue_append(oo_text_queue *q, void *edx, oo_symbol *in)
{
    (void)edx;
    COUNT(P_TEXT_QUEUE_APPEND);
    return oo_text_queue_append(q, in);
}

static void __fastcall hy_text_queue_counts(const oo_text_queue *q, void *edx, int32_t *a, int32_t *b, int32_t *c)
{
    (void)edx;
    COUNT(P_TEXT_QUEUE_COUNTS);
    oo_text_queue_counts(q, a, b, c);
}

static void __fastcall hy_text_queue_strings(const oo_text_queue *q, void *edx, uint16_t *a, uint16_t *b, uint16_t *c)
{
    (void)edx;
    COUNT(P_TEXT_QUEUE_STRINGS);
    oo_text_queue_strings(q, a, b, c);
}

static void __fastcall hy_params_apply_array(oo_channel_aux *aux, void *edx, const oo_tts_param *p, uint32_t n)
{
    (void)edx;
    COUNT(P_PARAMS_APPLY_ARRAY);
    oo_params_apply_array(aux, p, n);
}

static uint32_t __fastcall hy_synth_queue_changes(oo_synth *s, void *edx, const oo_tts_param *p, uint32_t count)
{
    (void)edx;
    COUNT(P_SYNTH_QUEUE_CHANGES);
    return oo_synth_queue_changes(s, p, count);
}

/* The channel's lock and the text API's exports (src/engine/api.c). */
static uint32_t __fastcall hy_channel_lock(oo_channel *ch, void *edx, uint32_t ms)
{
    (void)edx;
    COUNT(P_CHANNEL_LOCK);
    return oo_channel_lock(ch, ms);
}

static int32_t __stdcall hy_tts_ttp(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n,
                                    const uint16_t *text, uint16_t **grammar, uint16_t **phonemes, uint16_t **prosody)
{
    COUNT(P_TTS_TTP);
    return oo_tts_ttp(number, n_params, params, n, text, grammar, phonemes, prosody);
}

static int32_t __stdcall hy_tts_append_in_context(uint32_t number, uint32_t n_params, const oo_tts_param *params,
                                                  uint32_t n, const uint16_t *text, uint32_t context, uint32_t end)
{
    COUNT(P_TTS_APPEND_IN_CONTEXT);
    return oo_tts_append_in_context(number, n_params, params, n, text, context, end);
}

static int32_t __stdcall hy_tts_speak_append(uint32_t number)
{
    COUNT(P_TTS_SPEAK_APPEND);
    return oo_tts_speak_append(number);
}

static int32_t __stdcall hy_tts_speak(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n,
                                      const uint16_t *text)
{
    COUNT(P_TTS_SPEAK);
    return oo_tts_speak(number, n_params, params, n, text);
}

/* The channel's small methods and the other exports (src/engine/api.c). */
static void __fastcall hy_channel_get_method(const oo_channel *ch, void *edx, int32_t *method)
{
    (void)edx;
    COUNT(P_CHANNEL_GET_METHOD);
    oo_channel_get_method(ch, method);
}

static void __fastcall hy_channel_get_format(const oo_channel *ch, void *edx, oo_wave_format *f)
{
    (void)edx;
    COUNT(P_CHANNEL_GET_FORMAT);
    oo_channel_get_format(ch, f);
}

static int32_t __fastcall hy_channel_check_format(const oo_channel *ch, void *edx, const oo_wave_format *f)
{
    (void)edx;
    COUNT(P_CHANNEL_CHECK_FORMAT);
    return oo_channel_check_format(ch, f);
}

static int32_t __fastcall hy_channel_set_status(oo_channel *ch, void *edx, const int32_t *status)
{
    (void)edx;
    COUNT(P_CHANNEL_SET_STATUS);
    return oo_channel_set_status(ch, status);
}

static int32_t __fastcall hy_channel_inject(oo_channel *ch, void *edx, uint32_t n, const oo_tts_param *p)
{
    (void)edx;
    COUNT(P_CHANNEL_INJECT);
    return oo_channel_inject(ch, n, p);
}

static uint32_t __fastcall hy_params_clamp(const oo_channel_aux *aux, void *edx, int32_t k, int32_t *value)
{
    (void)edx;
    COUNT(P_PARAMS_CLAMP);
    return oo_params_clamp(aux, k, value);
}

/* Methods of the one language table and the one voice list. */
static int32_t __fastcall hy_language_id(const void *table, void *edx, int32_t k)
{
    (void)table;
    (void)edx;
    COUNT(P_LANGUAGE_ID);
    return oo_language_id(k);
}

static int32_t __fastcall hy_voice_list_recent(const oo_voice_list *list, void *edx)
{
    (void)edx;
    COUNT(P_VOICE_LIST_RECENT);
    return oo_voice_list_recent(list);
}

static int32_t __cdecl hy_voice_take_recent(uint32_t *key, oo_voice_list *list)
{
    COUNT(P_VOICE_TAKE_RECENT);
    return oo_voice_take_recent(key, list);
}

static int32_t __stdcall hy_tts_append(uint32_t number, uint32_t n_params, const oo_tts_param *params, uint32_t n,
                                       const uint16_t *text)
{
    COUNT(P_TTS_APPEND);
    return oo_tts_append(number, n_params, params, n, text);
}

static int32_t __stdcall hy_tts_mute(uint32_t number)
{
    COUNT(P_TTS_MUTE);
    return oo_tts_mute(number);
}

static int32_t __stdcall hy_tts_get_params(uint32_t number, int32_t *params)
{
    COUNT(P_TTS_GET_PARAMS);
    return oo_tts_get_params(number, params);
}

static int32_t __stdcall hy_tts_desc_params(uint32_t number, int32_t *count, const oo_param_desc **descs)
{
    COUNT(P_TTS_DESC_PARAMS);
    return oo_tts_desc_params(number, count, descs);
}

static int32_t __stdcall hy_tts_get_voice_data_ptr(uint32_t number, const void **data)
{
    COUNT(P_TTS_GET_VOICE_DATA_PTR);
    return oo_tts_get_voice_data_ptr(number, data);
}

static int32_t __stdcall hy_tts_set_audio_method(uint32_t number, int32_t method, oo_audio_fn callback)
{
    COUNT(P_TTS_SET_AUDIO_METHOD);
    return oo_tts_set_audio_method(number, method, callback);
}

static int32_t __stdcall hy_tts_get_audio_method(uint32_t number, int32_t *method)
{
    COUNT(P_TTS_GET_AUDIO_METHOD);
    return oo_tts_get_audio_method(number, method);
}

static int32_t __stdcall hy_tts_get_wave_format(uint32_t number, oo_wave_format *format)
{
    COUNT(P_TTS_GET_WAVE_FORMAT);
    return oo_tts_get_wave_format(number, format);
}

static int32_t __stdcall hy_tts_set_wave_format(uint32_t number, const oo_wave_format *format)
{
    COUNT(P_TTS_SET_WAVE_FORMAT);
    return oo_tts_set_wave_format(number, format);
}

static int32_t __stdcall hy_tts_set_status(uint32_t number, const int32_t *status)
{
    COUNT(P_TTS_SET_STATUS);
    return oo_tts_set_status(number, status);
}

static int32_t __stdcall hy_tts_get_install_desc(const void **desc)
{
    COUNT(P_TTS_GET_INSTALL_DESC);
    return oo_tts_get_install_desc(desc);
}

static int32_t __stdcall hy_tts_get_param_value(uint32_t number, int32_t k, int32_t value, int32_t *out)
{
    COUNT(P_TTS_GET_PARAM_VALUE);
    return oo_tts_get_param_value(number, k, value, out);
}

static int32_t __stdcall hy_tts_inject_params(uint32_t number, uint32_t n_params, const oo_tts_param *params)
{
    COUNT(P_TTS_INJECT_PARAMS);
    return oo_tts_inject_params(number, n_params, params);
}

static int32_t __stdcall hy_tts_read_status(uint32_t number, int32_t *status)
{
    COUNT(P_TTS_READ_STATUS);
    return oo_tts_read_status(number, status);
}

static int32_t __stdcall hy_tts_get_voices(uint32_t number, int32_t language, int32_t *count, oo_voice_info **infos)
{
    COUNT(P_TTS_GET_VOICES);
    return oo_tts_get_voices(number, language, count, infos);
}

static int32_t __stdcall hy_tts_get_charset(uint32_t number, int32_t *count, uint16_t **chars, uint32_t which)
{
    COUNT(P_TTS_GET_CHARSET);
    return oo_tts_get_charset(number, count, chars, which);
}

/* The SDK's single-channel API, TTS_xxx (src/engine/api.c). */
static int32_t __stdcall hy_sdk_open(void)
{
    COUNT(P_SDK_OPEN);
    return oo_sdk_open();
}
static int32_t __stdcall hy_sdk_close(void)
{
    COUNT(P_SDK_CLOSE);
    return oo_sdk_close();
}
static int32_t __stdcall hy_sdk_version(void)
{
    COUNT(P_SDK_VERSION);
    return oo_sdk_version();
}
static int32_t __stdcall hy_sdk_config(void)
{
    COUNT(P_SDK_CONFIG);
    return oo_sdk_config();
}
static int32_t __stdcall hy_sdk_dialog(int32_t a1, int32_t a2, uint32_t pages, int32_t a4, int32_t a5)
{
    COUNT(P_SDK_DIALOG);
    return oo_sdk_dialog(a1, a2, pages, a4, a5);
}
static int32_t __stdcall hy_sdk_desc_params(int32_t *count, const oo_param_desc **descs)
{
    COUNT(P_SDK_DESC_PARAMS);
    return oo_sdk_desc_params(count, descs);
}
static int32_t __stdcall hy_sdk_get_params(int32_t *params)
{
    COUNT(P_SDK_GET_PARAMS);
    return oo_sdk_get_params(params);
}
static int32_t __stdcall hy_sdk_get_param_value(int32_t k, int32_t value, int32_t *out)
{
    COUNT(P_SDK_GET_PARAM_VALUE);
    return oo_sdk_get_param_value(k, value, out);
}
static int32_t __stdcall hy_sdk_get_charset(int32_t *count, uint16_t **chars, uint32_t which)
{
    COUNT(P_SDK_GET_CHARSET);
    return oo_sdk_get_charset(count, chars, which);
}
static int32_t __stdcall hy_sdk_mute(uint32_t unused)
{
    COUNT(P_SDK_MUTE);
    return oo_sdk_mute(unused);
}
static int32_t __stdcall hy_sdk_read_status(int32_t *status)
{
    COUNT(P_SDK_READ_STATUS);
    return oo_sdk_read_status(status);
}
static int32_t __stdcall hy_sdk_ttp(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text,
                                    uint16_t **grammar, uint16_t **phonemes, uint16_t **prosody)
{
    COUNT(P_SDK_TTP);
    return oo_sdk_ttp(n_params, params, n, text, grammar, phonemes, prosody);
}
static int32_t __stdcall hy_sdk_pts(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                                    const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody)
{
    COUNT(P_SDK_PTS);
    return oo_sdk_pts(n_params, params, n_phonemes, phonemes, n_prosody, prosody);
}
static int32_t __stdcall hy_sdk_get_pros(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                                         const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody,
                                         uint32_t **durations, uint16_t **pitches)
{
    COUNT(P_SDK_GET_PROS);
    return oo_sdk_get_pros(n_params, params, n_phonemes, phonemes, n_prosody, prosody, durations, pitches);
}
static int32_t __stdcall hy_sdk_get_units(uint32_t n_params, const oo_tts_param *params, uint32_t n_phonemes,
                                          const uint16_t *phonemes, uint32_t n_prosody, const uint16_t *prosody,
                                          oo_position **units)
{
    COUNT(P_SDK_GET_UNITS);
    return oo_sdk_get_units(n_params, params, n_phonemes, phonemes, n_prosody, prosody, units);
}
static int32_t __stdcall hy_sdk_append(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text)
{
    COUNT(P_SDK_APPEND);
    return oo_sdk_append(n_params, params, n, text);
}
static int32_t __stdcall hy_sdk_append_in_context(uint32_t n_params, const oo_tts_param *params, uint32_t n,
                                                  const uint16_t *text, uint32_t context, uint32_t end)
{
    COUNT(P_SDK_APPEND_IN_CONTEXT);
    return oo_sdk_append_in_context(n_params, params, n, text, context, end);
}
static int32_t __stdcall hy_sdk_speak_append(void)
{
    COUNT(P_SDK_SPEAK_APPEND);
    return oo_sdk_speak_append();
}
static int32_t __stdcall hy_sdk_speak(uint32_t n_params, const oo_tts_param *params, uint32_t n, const uint16_t *text)
{
    COUNT(P_SDK_SPEAK);
    return oo_sdk_speak(n_params, params, n, text);
}
static int32_t __stdcall hy_sdk_inject_params(uint32_t n_params, const oo_tts_param *params)
{
    COUNT(P_SDK_INJECT_PARAMS);
    return oo_sdk_inject_params(n_params, params);
}
static int32_t __stdcall hy_sdk_get_voice_data_ptr(const void **data)
{
    COUNT(P_SDK_GET_VOICE_DATA_PTR);
    return oo_sdk_get_voice_data_ptr(data);
}
static int32_t __stdcall hy_sdk_get_wave_format(oo_wave_format *format)
{
    COUNT(P_SDK_GET_WAVE_FORMAT);
    return oo_sdk_get_wave_format(format);
}
static int32_t __stdcall hy_sdk_set_wave_format(const oo_wave_format *format)
{
    COUNT(P_SDK_SET_WAVE_FORMAT);
    return oo_sdk_set_wave_format(format);
}
static int32_t __stdcall hy_sdk_get_audio_method(int32_t *method)
{
    COUNT(P_SDK_GET_AUDIO_METHOD);
    return oo_sdk_get_audio_method(method);
}
static int32_t __stdcall hy_sdk_set_status(const int32_t *status)
{
    COUNT(P_SDK_SET_STATUS);
    return oo_sdk_set_status(status);
}
static int32_t __stdcall hy_sdk_get_langs(void *count, void *langs)
{
    COUNT(P_SDK_GET_LANGS);
    return oo_sdk_get_langs(count, langs);
}
static int32_t __stdcall hy_sdk_get_voices(int32_t language, uint32_t *count, oo_sdk_voice_info **infos)
{
    COUNT(P_SDK_GET_VOICES);
    return oo_sdk_get_voices(language, count, infos);
}
static int32_t __stdcall hy_sdk_get_voices_ex(int32_t language, int32_t *count, oo_voice_info **infos)
{
    COUNT(P_SDK_GET_VOICES_EX);
    return oo_sdk_get_voices_ex(language, count, infos);
}
static uint32_t __stdcall hy_sdk_audio_callback(uint32_t channel, int16_t *pcm, uint32_t n, oo_mark *marks,
                                                uint32_t nmarks)
{
    COUNT(P_SDK_AUDIO_CALLBACK);
    return oo_sdk_audio_callback(channel, pcm, n, marks, nmarks);
}
static int32_t __stdcall hy_sdk_set_audio_method(int32_t method, oo_sdk_audio_fn callback)
{
    COUNT(P_SDK_SET_AUDIO_METHOD);
    return oo_sdk_set_audio_method(method, callback);
}

/* Closing (src/engine/api.c). */
static int32_t __stdcall hy_tts_close(uint32_t number)
{
    COUNT(P_TTS_CLOSE);
    return oo_tts_close(number);
}
static int32_t __stdcall hy_tts_close_down(void)
{
    COUNT(P_TTS_CLOSE_DOWN);
    return oo_tts_close_down();
}
static int32_t __cdecl hy_engine_stop(void)
{
    COUNT(P_ENGINE_STOP);
    return oo_engine_stop();
}

/* The version, the languages and the configuration program. */
static int32_t __stdcall hy_tts_version(oo_version_info *info)
{
    COUNT(P_TTS_VERSION);
    return oo_tts_version(info);
}
static int32_t __stdcall hy_tts_get_langs(int32_t *count, const void **langs)
{
    COUNT(P_TTS_GET_LANGS);
    return oo_tts_get_langs(count, langs);
}
static int32_t __stdcall hy_tts_config(void)
{
    COUNT(P_TTS_CONFIG);
    return oo_tts_config();
}
static int32_t __stdcall hy_tts_dialog(int32_t a1, int32_t a2, uint32_t pages, int32_t a4, int32_t a5)
{
    COUNT(P_TTS_DIALOG);
    return oo_tts_dialog(a1, a2, pages, a4, a5);
}

/* Start-up and opening. */
static int32_t __stdcall hy_tts_startup(void)
{
    COUNT(P_TTS_STARTUP);
    return oo_tts_startup();
}
static int32_t __stdcall hy_tts_open(uint32_t *number, int32_t method, oo_audio_fn callback)
{
    COUNT(P_TTS_OPEN);
    return oo_tts_open(number, method, callback);
}

/* Phonemes to speech, and its characters as symbols (also from TTSGetUnits
 * and TTSGetPros). */
static void __cdecl hy_syms_from_chars(const oo_char_table *t, oo_sym *out, const uint16_t *chars, uint32_t n)
{
    COUNT(P_SYMS_FROM_CHARS);
    oo_syms_from_chars(t, out, chars, n);
}
/* An utterance's start (from the original pump, and from TTSGetUnits and
 * TTSGetPros in C): the next utterance, its halves, its levels, and the
 * pitch's sentence state. */
static uint8_t __fastcall hy_synth_next_utterance(oo_synth *s, void *edx, oo_unit_queue *units)
{
    (void)edx;
    COUNT(P_SYNTH_NEXT_UTTERANCE);
    return oo_synth_next_utterance(s, units);
}
static void __fastcall hy_synth_split_positions(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_SYNTH_SPLIT_POSITIONS);
    oo_synth_split_positions(s);
}
static void __fastcall hy_synth_levels(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_SYNTH_LEVELS);
    oo_synth_levels(s);
}
static void __fastcall hy_pitch_reset(oo_pitch *p, void *edx)
{
    (void)edx;
    COUNT(P_PITCH_RESET);
    oo_pitch_reset(p);
}
static int32_t __fastcall hy_pitch_question(oo_pitch *p, void *edx, uint8_t marked, const oo_sym *last)
{
    (void)edx;
    COUNT(P_PITCH_QUESTION);
    return oo_pitch_question(p, marked, last);
}
static int32_t __fastcall hy_pitch_ending(oo_pitch *p, void *edx, const oo_sym *last)
{
    (void)edx;
    COUNT(P_PITCH_ENDING);
    return oo_pitch_ending(p, last);
}
static oo_sym *__cdecl hy_sym_newline(oo_sym *sym, int16_t kind)
{
    COUNT(P_SYM_NEWLINE);
    return oo_sym_newline(sym, kind);
}
static void __fastcall hy_synth_choose_segments(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_SYNTH_CHOOSE_SEGMENTS);
    oo_synth_choose_segments(s);
}
/* also from oo_synth_select_units (0x2340E110) */
static int16_t __cdecl hy_lunt_find(const oo_voice_header *v, oo_position *p, int16_t found[2])
{
    COUNT(P_LUNT_FIND);
    return oo_lunt_find(v, p, found);
}

/* The cursor and the tracks. */
static void __fastcall hy_synth_start(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_SYNTH_START);
    oo_synth_start(s);
}
static uint8_t __fastcall hy_synth_step(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_SYNTH_STEP);
    return oo_synth_step(s);
}
/* the original passes &v->spkr_count0 */
static void __fastcall hy_tracks_shift(oo_tracks *t, void *edx, int32_t unit, const int16_t *spkr, int32_t end)
{
    (void)edx;
    COUNT(P_TRACKS_SHIFT);
    oo_tracks_shift(t, unit, (const oo_voice_header *)(const void *)((const uint8_t *)spkr -
                                                                   offsetof(oo_voice_header, spkr_count0)),
                    end);
}
static uint8_t __fastcall hy_tracks_shift_end(oo_tracks *t, void *edx)
{
    (void)edx;
    COUNT(P_TRACKS_SHIFT_END);
    return oo_tracks_shift_end(t);
}
static void __fastcall hy_tracks_plan(oo_tracks *t, void *edx, int32_t period_us, int32_t speed)
{
    (void)edx;
    COUNT(P_TRACKS_PLAN);
    oo_tracks_plan(t, period_us, speed);
}
/* also from 0x23412010, still the original's */
static int32_t __cdecl hy_ms_at_speed(int32_t ms, int32_t speed)
{
    COUNT(P_MS_AT_SPEED);
    return oo_ms_at_speed(ms, speed);
}

/* The words: their units' durations and their contours. */
static int32_t __cdecl hy_unit_duration(int32_t stress, int32_t f08, int32_t f04, uint8_t *lengthen,
                                        const oo_synth_slot *slot, int32_t count, const int16_t *unit,
                                        const int16_t *pct)
{
    COUNT(P_UNIT_DURATION);
    return oo_unit_duration(stress, f08, f04, lengthen, slot, count, unit, pct);
}
static void __fastcall hy_word_fit(oo_synth_part *w, void *edx, int32_t total, int32_t stretch, int32_t limit)
{
    (void)edx;
    COUNT(P_WORD_FIT);
    oo_word_fit(w, total, stretch, limit);
}
static void __fastcall hy_word_contour(oo_synth_part *w, void *edx, const oo_pitch_info *tunes, const oo_pitch *pt,
                                       const int16_t *rec)
{
    (void)edx;
    COUNT(P_WORD_CONTOUR);
    oo_word_contour(w, tunes, pt, rec);
}
static void __fastcall hy_word_at_speed(oo_synth_part *w, void *edx, int32_t speed)
{
    (void)edx;
    COUNT(P_WORD_AT_SPEED);
    oo_word_at_speed(w, speed);
}
static void __fastcall hy_word_follow(oo_synth_part *w, void *edx, const oo_synth_part *prev)
{
    (void)edx;
    COUNT(P_WORD_FOLLOW);
    oo_word_follow(w, prev);
}
static void __fastcall hy_pitch_tune(oo_pitch *p, void *edx, const oo_pitch_info *tunes, oo_synth_part *w)
{
    (void)edx;
    COUNT(P_PITCH_TUNE);
    oo_pitch_tune(p, tunes, w);
}
static void __fastcall hy_pitch_range(oo_pitch *p, void *edx, int32_t total)
{
    (void)edx;
    COUNT(P_PITCH_RANGE);
    oo_pitch_range(p, total);
}

/* The utterance's words into positions. */
static uint8_t __fastcall hy_sfx_queue(oo_sfx_source *sfx, void *edx, int16_t n)
{
    (void)edx;
    COUNT(P_SFX_QUEUE);
    return oo_sfx_queue(sfx, n);
}
static uint8_t __fastcall hy_slot_events(oo_synth *s, void *edx, oo_synth_slot *slot, void *unit_synth)
{
    (void)edx;
    COUNT(P_SLOT_EVENTS);
    return oo_synth_slot_events(s, slot, unit_synth);
}
static void __fastcall hy_synth_pause(oo_synth *s, void *edx, oo_position *p, int32_t ms)
{
    (void)edx;
    COUNT(P_SYNTH_PAUSE);
    oo_synth_pause(s, p, ms);
}
static uint8_t __fastcall hy_pause_for_ending(oo_synth *s, void *edx, oo_position *p, int32_t ms)
{
    (void)edx;
    COUNT(P_PAUSE_FOR_ENDING);
    return oo_synth_pause_for_ending(s, p, ms);
}
static int16_t __fastcall hy_skip_slots(oo_synth *s, void *edx, void *unit_synth)
{
    (void)edx;
    COUNT(P_SKIP_SLOTS);
    return oo_synth_skip_slots(s, unit_synth);
}
static void __fastcall hy_read_word(oo_synth *s, void *edx, void *unit_synth)
{
    (void)edx;
    COUNT(P_READ_WORD);
    oo_synth_read_word(s, unit_synth);
}
static void __fastcall hy_build_positions(oo_synth *s, void *edx, void *unit_synth)
{
    (void)edx;
    COUNT(P_BUILD_POSITIONS);
    oo_synth_build_positions(s, unit_synth);
}

/* The unit search's tree. */
static int32_t __fastcall hy_tree_init(oo_tree *t, void *edx)
{
    (void)edx;
    COUNT(P_TREE_INIT);
    return oo_tree_init(t);
}
static void __fastcall hy_tree_free(oo_tree *t, void *edx)
{
    (void)edx;
    COUNT(P_TREE_FREE);
    oo_tree_free(t);
}
static int32_t __cdecl hy_tree_link_after(int32_t after)
{
    COUNT(P_TREE_LINK_AFTER);
    return oo_tree_link_after(after);
}
static void __cdecl hy_tree_link_remove(int32_t i)
{
    COUNT(P_TREE_LINK_REMOVE);
    oo_tree_link_remove(i);
}
static int32_t __cdecl hy_tree_add_child(int32_t parent)
{
    COUNT(P_TREE_ADD_CHILD);
    return oo_tree_add_child(parent);
}
static void __cdecl hy_tree_delete(int32_t node)
{
    COUNT(P_TREE_DELETE);
    oo_tree_delete(node);
}
static int32_t __cdecl hy_tree_prune(int32_t node)
{
    COUNT(P_TREE_PRUNE);
    return oo_tree_prune(node);
}

/* The unit search, and its root. */
static int32_t __cdecl hy_search_start(oo_search *s)
{
    COUNT(P_SEARCH_START);
    return oo_search_start(s);
}
static int32_t __cdecl hy_search_end(oo_search *s)
{
    COUNT(P_SEARCH_END);
    return oo_search_end(s);
}
static int32_t __cdecl hy_search_add(oo_search *s, const oo_voice_header *v, int32_t entry, oo_position *positions,
                                     int32_t k, int32_t last)
{
    COUNT(P_SEARCH_ADD);
    return oo_search_add(s, v, entry, positions, k, last);
}
static int32_t __cdecl hy_search_no_rule(oo_search *s, oo_position *p)
{
    COUNT(P_SEARCH_NO_RULE);
    return oo_search_no_rule(s, p);
}
static int32_t __cdecl hy_search_keep(oo_search *s, uint32_t keep)
{
    COUNT(P_SEARCH_KEEP);
    return oo_search_keep(s, keep);
}
static int32_t __cdecl hy_search_path(int32_t node)
{
    COUNT(P_SEARCH_PATH);
    return oo_search_path(node);
}
static void __cdecl hy_search_apply(const oo_voice_header *v, int32_t path, oo_position *p)
{
    COUNT(P_SEARCH_APPLY);
    oo_search_apply(v, path, p);
}
static int32_t __cdecl hy_search_free_list(int32_t link)
{
    COUNT(P_SEARCH_FREE_LIST);
    return oo_search_free_list(link);
}
static int32_t __fastcall hy_synth_select_units(oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_SYNTH_SELECT_UNITS);
    return oo_synth_select_units(s);
}

/* The installed languages, from the engine thread's start and the voice
 * list's end. */
static int32_t __cdecl hy_language_list_build(oo_language_list *list)
{
    COUNT(P_LANGUAGE_LIST_BUILD);
    return oo_language_list_build(list);
}
static void __fastcall hy_language_list_release(oo_language_list *list, void *edx)
{
    (void)edx;
    COUNT(P_LANGUAGE_LIST_RELEASE);
    oo_language_list_release(list);
}

/* The voice lists' files, from the original's voice list (0x23427610). */
static uint8_t __cdecl hy_voice_list_read(int32_t which, oo_voice_list *list)
{
    COUNT(P_VOICE_LIST_READ);
    return oo_voice_list_read(which, list);
}
static uint8_t __cdecl hy_voice_list_write(int32_t which, const oo_voice_list *list)
{
    COUNT(P_VOICE_LIST_WRITE);
    return oo_voice_list_write(which, list);
}

/* The voice list's own functions (__thiscall), its scan, build and end. */
static oo_voice_list *__fastcall hy_vl_init(oo_voice_list *l, void *edx)
{
    (void)edx;
    COUNT(P_VL_INIT);
    return oo_voice_list_init(l);
}
static int32_t __fastcall hy_vl_append(oo_voice_list *l, void *edx, const oo_voice_entry *e, uint8_t new_key)
{
    (void)edx;
    COUNT(P_VL_APPEND);
    return oo_voice_list_append(l, e, new_key);
}
static void __fastcall hy_vl_copy_objects(oo_voice_list *l, void *edx, int32_t k, const oo_voice_entry *src)
{
    (void)edx;
    COUNT(P_VL_COPY_OBJECTS);
    oo_voice_list_copy_objects(l, k, src);
}
static uint8_t __fastcall hy_vl_release_entry(oo_voice_list *l, void *edx, int32_t k)
{
    (void)edx;
    COUNT(P_VL_RELEASE_ENTRY);
    return oo_voice_list_release_entry(l, k);
}
static uint8_t __fastcall hy_vl_same(const oo_voice_list *l, void *edx, const oo_voice_list *other)
{
    (void)edx;
    COUNT(P_VL_SAME);
    return oo_voice_list_same(l, other);
}
static int32_t __fastcall hy_vl_find_name(const oo_voice_list *l, void *edx, const uint16_t *name, int32_t lang)
{
    (void)edx;
    COUNT(P_VL_FIND_NAME);
    return oo_voice_list_find_name(l, name, lang);
}
static int32_t __fastcall hy_vl_clear(oo_voice_list *l, void *edx)
{
    (void)edx;
    COUNT(P_VL_CLEAR);
    return oo_voice_list_clear(l);
}
static uint8_t __fastcall hy_vl_remove(oo_voice_list *l, void *edx, int32_t k)
{
    (void)edx;
    COUNT(P_VL_REMOVE);
    return oo_voice_list_remove(l, k);
}
static uint8_t __fastcall hy_vl_copy(oo_voice_list *l, void *edx, const oo_voice_list *src, uint8_t new_keys)
{
    (void)edx;
    COUNT(P_VL_COPY);
    return oo_voice_list_copy(l, src, new_keys);
}
static void __fastcall hy_vl_sort(oo_voice_list *l, void *edx)
{
    (void)edx;
    COUNT(P_VL_SORT);
    oo_voice_list_sort(l);
}
static int32_t __fastcall hy_vl_release(oo_voice_list *l, void *edx)
{
    (void)edx;
    COUNT(P_VL_RELEASE);
    return oo_voice_list_release(l);
}
static int32_t __cdecl hy_vl_scan(oo_voice_list *found, const oo_language_list *langs)
{
    COUNT(P_VL_SCAN);
    return oo_voice_list_scan(found, langs);
}
static uint8_t __cdecl hy_vl_build(oo_voice_list *list, const oo_language_list *langs)
{
    COUNT(P_VL_BUILD);
    return oo_voice_list_build(list, langs);
}
static void __cdecl hy_vl_end(oo_voice_list *list)
{
    COUNT(P_VL_END);
    oo_voice_list_end(list);
}
static void __cdecl hy_cached_files_release_all(oo_cached_file *table)
{
    COUNT(P_CACHED_FILES_RELEASE_ALL);
    oo_cached_files_release_all(table);
}
static void __cdecl hy_settings_load(oo_settings *s, uint8_t from_store)
{
    COUNT(P_SETTINGS_LOAD);
    oo_settings_load(s, from_store);
}
static void __fastcall hy_analysis_block(oo_synth *s, void *edx, void *u, int16_t *block, int32_t *count, int32_t rate)
{
    (void)edx;
    COUNT(P_ANALYSIS_BLOCK);
    oo_analysis_block(s, u, block, count, rate);
}
static void __fastcall hy_analysis_handover(oo_synth *s, void *edx, void *u, int16_t *block, int32_t *count,
                                            int32_t rate)
{
    (void)edx;
    COUNT(P_ANALYSIS_HANDOVER);
    oo_analysis_handover(s, u, block, count, rate);
}
static void __fastcall hy_decoder_setup(oo_decoder *d, void *edx, int32_t encoding, int32_t a3, int32_t a4, int32_t a5,
                                        int32_t rate)
{
    (void)edx;
    COUNT(P_DECODER_SETUP);
    oo_decoder_setup(d, encoding, a3, a4, a5, rate);
}
/* The whole unit decoder: the original's parametric block modes (2 to 4)
 * still call it. */
static void __fastcall hy_unit_decode(oo_decoder *d, void *edx, int32_t encoding, const uint8_t *src, int16_t *dst,
                                      int32_t n, int32_t n2, int32_t level, int32_t a8, int32_t a9, double a10)
{
    (void)edx;
    COUNT(P_UNIT_DECODE);
    oo_unit_decode(d, encoding, src, dst, n, n2, level, a8, a9, a10);
}
static void __fastcall hy_parametric_block(oo_synth *s, void *edx, void *u, int16_t *block, int32_t *count,
                                           int32_t rate)
{
    (void)edx;
    COUNT(P_PARAMETRIC_BLOCK);
    oo_parametric_block(s, u, block, count, rate);
}
static void __fastcall hy_parametric_handover(oo_synth *s, void *edx, int16_t *block, int32_t *count, int32_t rate)
{
    (void)edx;
    COUNT(P_PARAMETRIC_HANDOVER);
    oo_parametric_handover(s, block, count, rate);
}
static int32_t __cdecl hy_device_load(void)
{
    COUNT(P_DEVICE_LOAD);
    return oo_device_load();
}
static void __cdecl hy_device_unload(void)
{
    COUNT(P_DEVICE_UNLOAD);
    oo_device_unload();
}
static int32_t __cdecl hy_device_open(void)
{
    COUNT(P_DEVICE_OPEN);
    return oo_device_open();
}
static void __cdecl hy_device_close(void)
{
    COUNT(P_DEVICE_CLOSE);
    oo_device_close();
}
static void __cdecl hy_device_reset(void)
{
    COUNT(P_DEVICE_RESET);
    oo_device_reset();
}
static int32_t __cdecl hy_mixer_query(int32_t channel, uint8_t *state)
{
    COUNT(P_MIXER_QUERY);
    return oo_mixer_query(channel, state);
}
static int32_t __cdecl hy_mixer_stop(int32_t channel)
{
    COUNT(P_MIXER_STOP);
    return oo_mixer_stop(channel);
}
static int32_t __cdecl hy_language_code(uint32_t lcid)
{
    COUNT(P_LANGUAGE_CODE);
    return oo_language_code(lcid);
}
static int32_t __cdecl hy_user_language_code(void)
{
    COUNT(P_USER_LANGUAGE_CODE);
    return oo_user_language_code();
}
static int32_t __cdecl hy_activation_language(int32_t code)
{
    COUNT(P_ACTIVATION_LANGUAGE);
    return oo_activation_language(code);
}
static uint16_t *__cdecl hy_prompts_path(uint16_t *path, int32_t number)
{
    COUNT(P_PROMPTS_PATH);
    oo_prompts_path(path, number);
    return path; /* lstrcatW's result; nobody reads it */
}
static int32_t __cdecl hy_prompts_read(const uint16_t *path, const uint16_t *section)
{
    COUNT(P_PROMPTS_READ);
    return oo_prompts_read(path, section);
}
static int32_t __cdecl hy_prompts_load(int32_t number)
{
    COUNT(P_PROMPTS_LOAD);
    return oo_prompts_load(number);
}
static void __fastcall hy_install_desc_init(oo_install_desc *d, void *edx, void *module)
{
    (void)edx;
    COUNT(P_INSTALL_DESC_INIT);
    oo_install_desc_init(d, module);
}
static void __fastcall hy_install_product(oo_install_desc *d, void *edx)
{
    (void)edx;
    COUNT(P_INSTALL_PRODUCT);
    oo_install_product(d);
}
static int32_t __fastcall hy_synth_has_work(const oo_synth *s, void *edx)
{
    (void)edx;
    COUNT(P_SYNTH_HAS_WORK);
    return oo_synth_has_work(s);
}
static int32_t __fastcall hy_history_push_int(oo_history *h, void *edx, int32_t v)
{
    (void)edx;
    COUNT(P_HISTORY_PUSH_INT);
    return oo_history_push_int(h, v);
}
/* the 15 parameters are passed by value: 30 bytes in a 32-byte slot on the stack */
typedef struct hy_params32 {
    int16_t w[16];
} hy_params32;
SIZE(hy_params32, 32);
static int16_t *__fastcall hy_history_push_params(oo_history *h, void *edx, int16_t *out, hy_params32 in)
{
    (void)edx;
    COUNT(P_HISTORY_PUSH_PARAMS);
    return oo_history_push_params(h, out, in.w);
}
static int32_t __cdecl hy_engine_start(void)
{
    COUNT(P_ENGINE_START);
    return oo_engine_start();
}
static void __cdecl hy_engine_tick(uint32_t first, uint32_t limit, uint32_t *ms)
{
    COUNT(P_ENGINE_TICK);
    oo_engine_tick(first, limit, ms);
}
static void __fastcall hy_channel_reset(oo_channel *ch, void *edx)
{
    (void)edx;
    COUNT(P_CHANNEL_RESET);
    oo_channel_reset(ch);
}
static DWORD WINAPI hy_original_thread(LPVOID unused)
{
    (void)unused;
    COUNT(P_ENGINE_THREAD);
    return oo_engine_thread();
}
static void __cdecl hy_settings_folders(HMODULE module, int32_t mode)
{
    (void)module; /* the platform's folder is this module's: hInstance (A3s.dll 0x2346E504) */
    COUNT(P_SETTINGS_FOLDERS);
    oo_settings_folders(mode);
}

/* Units and prosody. */
static int32_t __stdcall hy_tts_get_units(uint32_t number, uint32_t n_params, const oo_tts_param *params,
                                          uint32_t n_phonemes, const uint16_t *phonemes, uint32_t n_prosody,
                                          const uint16_t *prosody, oo_position **units)
{
    COUNT(P_TTS_GET_UNITS);
    return oo_tts_get_units(number, n_params, params, n_phonemes, phonemes, n_prosody, prosody, units);
}
static int32_t __stdcall hy_tts_get_pros(uint32_t number, uint32_t n_params, const oo_tts_param *params,
                                         uint32_t n_phonemes, const uint16_t *phonemes, uint32_t n_prosody,
                                         const uint16_t *prosody, uint32_t **durations, uint16_t **pitches)
{
    COUNT(P_TTS_GET_PROS);
    return oo_tts_get_pros(number, n_params, params, n_phonemes, phonemes, n_prosody, prosody, durations, pitches);
}
static int32_t __stdcall hy_tts_pts(uint32_t number, uint32_t n_params, const oo_tts_param *params,
                                    uint32_t n_phonemes, const uint16_t *phonemes, uint32_t n_prosody,
                                    const uint16_t *prosody)
{
    COUNT(P_TTS_PTS);
    return oo_tts_pts(number, n_params, params, n_phonemes, phonemes, n_prosody, prosody);
}

/* ---- patch table ----------------------------------------------------------- */

typedef struct patch {
    const char *name;
    uint32_t va;
    void *impl;
    uint8_t expect[5]; /* first bytes of the original, to refuse the wrong binary */
    uint8_t abs_at;    /* when not 0: expect[abs_at..] starts the address abs_va, moved with the image */
    uint32_t abs_va;
} patch;

static const patch patches[P_COUNT] = {
    {"biquad_run", 0x23401500, (void *)hy_biquad_run, {0x55, 0x8B, 0xEC, 0x83, 0xEC}},
    {"biquad_design", 0x2340B820, (void *)hy_biquad_design, {0x83, 0xEC, 0x18, 0xD9, 0xEE}},
    {"biquad_init", 0x2340BB80, (void *)hy_biquad_init, {0x8B, 0x44, 0x24, 0x1C, 0xD9}},
    {"biquad_normalize", 0x2340BA90, (void *)hy_biquad_normalize, {0x8B, 0x44, 0x24, 0x04, 0x56}},
    {"biquad_response", 0x2340B980, (void *)hy_biquad_response, {0x83, 0xEC, 0x10, 0xDB, 0x44}},
    {"tone_set", 0x23401860, (void *)hy_tone_set, {0x83, 0xEC, 0x0C, 0x53, 0x55}},
    {"tone_run", 0x234019F0, (void *)hy_tone_run, {0x53, 0x0F, 0xBF, 0x5C, 0x24}},
    {"channel_emit", 0x23406AA0, (void *)hy_channel_emit, {0x8B, 0x41, 0x38, 0x8B, 0x90}},
    {"channel_flush", 0x23406E20, (void *)hy_channel_flush, {0x81, 0xEC, 0xF8, 0x01, 0x00}},
    {"channel_deliver", 0x23407170, (void *)hy_channel_deliver, {0x51, 0x53, 0x56, 0x57, 0x8B}},
    {"channel_more_pending", 0x23406DF0, (void *)hy_channel_more_pending, {0x8B, 0x41, 0x34, 0x83, 0x38}},
    {"channel_tick", 0x23401F60, (void *)hy_channel_tick, {0x8B, 0x44, 0x24, 0x04, 0x56}},
    {"channel_pump", 0x23407730, (void *)hy_channel_pump, {0x53, 0x56, 0x8B, 0xF1, 0x8B}},
    {"channel_update_status", 0x23401630, (void *)hy_channel_update_status, {0x56, 0x8B, 0xF1, 0x8B, 0x46}},
    {"channel_clear_block", 0x234015C0, (void *)hy_channel_clear_block, {0x56, 0x8B, 0xF1, 0x68, 0x8C}},
    {"channel_synth_block", 0x23407460, (void *)hy_channel_synth_block, {0x51, 0x53, 0x8B, 0x1D, 0x3C}},
    {"channel_after_block", 0x23407340, (void *)hy_channel_after_block, {0x56, 0x8B, 0xF1, 0x8B, 0x8E}},
    {"channel_select_mode", 0x23407030, (void *)hy_channel_select_mode, {0x8B, 0x44, 0x24, 0x04, 0x8B}},
    {"channel_queue_events", 0x23406F70, (void *)hy_channel_queue_events, {0x8B, 0x44, 0x24, 0x04, 0x8B}},
    {"synth_advance", 0x2340DE40, (void *)hy_synth_advance, {0x55, 0x56, 0x8B, 0xB1, 0x9C}},
    {"resample", 0x23416430, (void *)hy_resample, {0x8B, 0x4C, 0x24, 0x08, 0x8B}},
    {"interp_clear", 0x23415CA0, (void *)hy_interp_clear, {0x83, 0x79, 0x0C, 0x00, 0x74}},
    {"decim_clear", 0x23415700, (void *)hy_decim_clear, {0x83, 0x79, 0x08, 0x00, 0x74}},
    {"sfx_clear", 0x23417670, (void *)hy_sfx_clear, {0x56, 0x8B, 0xF1, 0x8B, 0x4E}},
    {"units_join_long", 0x2340EF10, (void *)hy_units_join_long, {0x51, 0x8B, 0x81, 0xB8, 0x1A}},
    {"units_gain", 0x2340E690, (void *)hy_units_gain, {0x8B, 0x44, 0x24, 0x04, 0x69}},
    {"fade_linear", 0x23417780, (void *)hy_fade_linear, {0x8B, 0x4C, 0x24, 0x0C, 0x53}},
    {"overlap_add", 0x23417970, (void *)hy_overlap_add, {0x8B, 0x44, 0x24, 0x10, 0x85}},
    {"units_data_offset", 0x2340E890, (void *)hy_units_data_offset, {0x8B, 0x44, 0x24, 0x04, 0x56}},
    {"g722_reset", 0x23409E80, (void *)hy_g722_reset, {0x81, 0xEC, 0x00, 0x01, 0x00}},
    {"units_choose", 0x2340C370, (void *)hy_units_choose, {0x51, 0x53, 0x55, 0x56, 0x8B}},
    {"units_params", 0x2340E290, (void *)hy_units_params, {0x83, 0xEC, 0x44, 0xA1, 0x9C}},
    {"units_level", 0x2340E490, (void *)hy_units_level, {0x8B, 0x81, 0x38, 0x1B, 0x06}},
    {"pitch_at", 0x23412200, (void *)hy_pitch_at, {0x83, 0xEC, 0x08, 0x8B, 0x44}},
    {"mul_q14", 0x23421C40, (void *)hy_mul_q14, {0x53, 0x8B, 0x5C, 0x24, 0x0C}},
    {"formant_synth", 0x2340E080, (void *)hy_formant_synth, {0x53, 0x8B, 0x5C, 0x24, 0x0C}},
    {"biquad_run_d", 0x2341AE50, (void *)hy_biquad_run_d, {0x55, 0x8B, 0xEC, 0x51, 0x53}},
    {"biquad_run_d_noB2", 0x2341B000, (void *)hy_biquad_run_d_noB2, {0x55, 0x8B, 0xEC, 0x51, 0x53}},
    {"biquad_add_d", 0x2341AF80, (void *)hy_biquad_add_d, {0x55, 0x8B, 0xEC, 0x51, 0x53}},
    {"biquad_add_d_noB2", 0x23408130, (void *)hy_biquad_add_d_noB2, {0x55, 0x8B, 0xEC, 0x51, 0x53}},
    {"biquad_run_first", 0x2341ADF0, (void *)hy_biquad_run_first, {0x55, 0x8B, 0xEC, 0x51, 0x53}},
    {"biquad_run_d16", 0x2341AEC0, (void *)hy_biquad_run_d16, {0x55, 0x8B, 0xEC, 0x83, 0xEC}},
    {"biquad_preset", 0x2340BB40, (void *)hy_biquad_preset, {0xDD, 0x41, 0x58, 0xDC, 0x05}},
    {"freq_warp", 0x23422310, (void *)hy_freq_warp, {0x8B, 0x4C, 0x24, 0x04, 0x8B}},
    {"freq_unwarp", 0x23422370, (void *)hy_freq_unwarp, {0x8B, 0x4C, 0x24, 0x04, 0x81}},
    {"argmin_abs", 0x23421E30, (void *)hy_argmin_abs, {0x8B, 0x4C, 0x24, 0x08, 0x53}},
    {"level_correct", 0x2341E540, (void *)hy_level_correct, {0x80, 0x7C, 0x24, 0x08, 0x00}},
    {"fs_set_params", 0x2341B230, (void *)hy_fs_set_params, {0x8B, 0x54, 0x24, 0x08, 0x56}},
    {"fs_changes", 0x2341B410, (void *)hy_fs_changes, {0x53, 0x8A, 0x5C, 0x24, 0x08}},
    {"fs_smooth_one", 0x2341B880, (void *)hy_fs_smooth_one, {0x56, 0x8B, 0xF1, 0x8B, 0x4C}},
    {"fs_smooth", 0x2341D400, (void *)hy_fs_smooth, {0x56, 0x6A, 0x10, 0x6A, 0x00}},
    {"fs_clear_filters", 0x2341C8B0, (void *)hy_fs_clear_filters, {0xD9, 0xEE, 0x56, 0xDD, 0x91}},
    {"fs_noise", 0x2341B9F0, (void *)hy_fs_noise, {0x53, 0x8B, 0x5C, 0x24, 0x08}},
    {"fs_band_mix", 0x2341BA90, (void *)hy_fs_band_mix, {0x83, 0xEC, 0x1C, 0x8B, 0x44}},
    {"fs_band_level", 0x2341BC60, (void *)hy_fs_band_level, {0x8B, 0x44, 0x24, 0x04, 0x69}},
    {"fs_pulse_reset", 0x2341B950, (void *)hy_fs_pulse_reset, {0x83, 0xEC, 0x08, 0x8B, 0x81}},
    {"fs_pulse", 0x2341D490, (void *)hy_fs_pulse, {0x51, 0x8B, 0x81, 0x10, 0xAA}},
    {"fs_pulse_chunks", 0x2341D680, (void *)hy_fs_pulse_chunks, {0x55, 0x8B, 0xEC, 0x83, 0xE4}},
    {"fs_source", 0x2341D7C0, (void *)hy_fs_source, {0x83, 0xEC, 0x0C, 0x53, 0x55}},
    {"fs_cascade", 0x2341BCC0, (void *)hy_fs_cascade, {0x83, 0xEC, 0x24, 0xD9, 0xEE}},
    {"fs_parallel", 0x2341C2C0, (void *)hy_fs_parallel, {0x83, 0xEC, 0x20, 0xD9, 0xEE}},
    {"fs_reset", 0x2341E400, (void *)hy_fs_reset, {0x8B, 0x44, 0x24, 0x04, 0x56}},
    {"biquad_set_gain_at", 0x2340BA50, (void *)hy_biquad_set_gain_at, {0x8B, 0x44, 0x24, 0x0C, 0x56}},
    {"fs_construct", 0x2341DFE0, (void *)hy_fs_construct, {0x6A, 0xFF, 0x68, 0xDC, 0x00}},
    {"window_build", 0x23417880, (void *)hy_window_build, {0xA1, 0x08, 0xD7, 0x47, 0x23}, 1, 0x2347D708},
    {"window_release", 0x23417940, (void *)hy_window_release, {0xA1, 0x08, 0xD7, 0x47, 0x23}, 1, 0x2347D708},
    {"fs_destruct", 0x2341CF40, (void *)hy_fs_destruct, {0x6A, 0xFF, 0x68, 0x50, 0x00}},
    {"channel_destroy", 0x23401CE0, (void *)hy_channel_destroy, {0x53, 0x56, 0x8B, 0xF1, 0x8B}},
    {"channel_aux_destroy", 0x2340D600, (void *)hy_channel_aux_destroy, {0x33, 0xC0, 0x89, 0x81, 0x44}},
    {"voice_release_locked", 0x23425220, (void *)hy_voice_release_locked, {0xA1, 0x34, 0x3E, 0x48, 0x23}, 1,
     0x23483E34},
    {"voice_release", 0x234232D0, (void *)hy_voice_release, {0x56, 0x8B, 0xF1, 0x8B, 0x46}},
    {"cached_file_release", 0x23426EF0, (void *)hy_cached_file_release, {0x8B, 0x81, 0x18, 0x02, 0x00}},
    {"cached_file_find", 0x23425440, (void *)hy_cached_file_find, {0x8B, 0x4C, 0x24, 0x04, 0x8B}},
    {"file_unmap", 0x234254A0, (void *)hy_file_unmap, {0x56, 0x8B, 0xF1, 0x8B, 0x46}},
    {"texts_destroy", 0x23419850, (void *)hy_texts_destroy, {0xC7, 0x01, 0xD0, 0x4D, 0x44}, 2, 0x23444DD0},
    {"grammar_destroy", 0x2341A0C0, (void *)hy_grammar_destroy, {0xC7, 0x01, 0xF4, 0x4D, 0x44}, 2, 0x23444DF4},
    {"phoneme_destroy", 0x2341A250, (void *)hy_phoneme_destroy, {0xC7, 0x01, 0x18, 0x4E, 0x44}, 2, 0x23444E18},
    {"prosody_destroy", 0x2341A4D0, (void *)hy_prosody_destroy, {0xC7, 0x01, 0x3C, 0x4E, 0x44}, 2, 0x23444E3C},
    {"text_queue_destroy", 0x2341F460, (void *)hy_text_queue_destroy, {0x53, 0x56, 0x8B, 0xF1, 0x8B}},
    {"effects_destroy", 0x234084C0, (void *)hy_effects_destroy, {0x6A, 0xFF, 0x68, 0x0E, 0xFD}},
    {"sfx_destroy", 0x23417710, (void *)hy_sfx_destroy, {0x53, 0x56, 0x8B, 0xF1, 0x57}},
    {"synth_destroy", 0x23414DA0, (void *)hy_synth_destroy, {0x6A, 0xFF, 0x68, 0xBE, 0xFE}},
    {"synth_clear_positions", 0x23412B70, (void *)hy_synth_clear_positions, {0x56, 0x57, 0x8D, 0xB1, 0x80}},
    {"synth_part_destroy", 0x23411CA0, (void *)hy_synth_part_destroy, {0x56, 0x8B, 0xF1, 0x57, 0x8B}},
    {"unit_cache_destroy", 0x2340B410, (void *)hy_unit_cache_destroy, {0x56, 0x8B, 0xF1, 0x83, 0x3E}},
    {"decoder_destroy", 0x234095A0, (void *)hy_decoder_destroy, {0x6A, 0xFF, 0x68, 0xAC, 0xFD}},
    {"decoder_free", 0x234090F0, (void *)hy_decoder_free, {0x55, 0x56, 0x8B, 0xF1, 0x33}},
    {"dec_aux_destroy", 0x2340C630, (void *)hy_dec_aux_destroy, {0x56, 0x8B, 0xF1, 0x8B, 0x46}},
    {"dec_store_destroy", 0x23416AD0, (void *)hy_dec_store_destroy, {0x56, 0x8B, 0xF1, 0x57, 0x8B}},
    {"dec_entry_destroy", 0x23421F30, (void *)hy_dec_entry_destroy, {0x56, 0x8B, 0xF1, 0x66, 0x83}},
    {"list_destroy", 0x234224C0, (void *)hy_list_destroy, {0x53, 0x56, 0x57, 0x8B, 0xF1}},
    {"buffer_release", 0x23422490, (void *)hy_buffer_release, {0x56, 0x8B, 0xF1, 0x8B, 0x06}},
    {"interp_destroy", 0x23415FB0, (void *)hy_interp_destroy, {0x56, 0x8B, 0xF1, 0xE8, 0x48}},
    {"interp_free", 0x23415C00, (void *)hy_interp_free, {0x53, 0x56, 0x8B, 0xF1, 0x33}},
    {"decim_destroy", 0x234157B0, (void *)hy_decim_destroy, {0x56, 0x8B, 0xF1, 0x8B, 0x46}},
    {"interp_init", 0x23415AF0, (void *)hy_interp_init, {0x8B, 0xC1, 0x8B, 0x4C, 0x24}},
    {"decim_init", 0x23415770, (void *)hy_decim_init, {0x8B, 0x44, 0x24, 0x04, 0x56}},
    {"resample_setup", 0x234162E0, (void *)hy_resample_setup, {0x8B, 0x54, 0x24, 0x10, 0x83}},
    {"buffer_init", 0x23421400, (void *)hy_buffer_init, {0x8B, 0x54, 0x24, 0x04, 0x8B}},
    {"buffer_reserve", 0x23421430, (void *)hy_buffer_reserve, {0x83, 0xEC, 0x08, 0x56, 0x8B}},
    {"effects_init", 0x23408310, (void *)hy_effects_init, {0x6A, 0xFF, 0x68, 0xD5, 0xFC}},
    {"effects_setup", 0x234089C0, (void *)hy_effects_setup, {0x81, 0xEC, 0x90, 0x06, 0x00}},
    {"effects_unload", 0x234081A0, (void *)hy_effects_unload, {0x56, 0x57, 0x8B, 0xF1, 0x33}},
    {"synth_init", 0x234147D0, (void *)hy_synth_init, {0x6A, 0xFF, 0x68, 0x8F, 0xFE}},
    {"synth_slot_init", 0x23417DD0, (void *)hy_synth_slot_init, {0x8B, 0xC1, 0x33, 0xC9, 0x89}},
    {"tracks_init", 0x23412400, (void *)hy_tracks_init, {0x8B, 0xC1, 0x83, 0xC9, 0xFF}},
    {"list_init", 0x234215A0, (void *)hy_list_init, {0x8B, 0x44, 0x24, 0x0C, 0x53}},
    {"list_reset", 0x23421680, (void *)hy_list_reset, {0x53, 0x56, 0x8B, 0xF1, 0x8B}},
    {"params_defaults", 0x2340D610, (void *)hy_params_defaults, {0x8B, 0x44, 0x24, 0x04, 0xB9}},
    {"params_copy", 0x2340D640, (void *)hy_params_copy, {0x8B, 0x54, 0x24, 0x04, 0x33}},
    {"synth_part_reset", 0x23410D40, (void *)hy_synth_part_reset, {0x53, 0x56, 0x8B, 0xF1, 0x8B}},
    {"synth_reset", 0x23412C30, (void *)hy_synth_reset, {0x33, 0xC0, 0x56, 0x8D, 0xB1}},
    {"synth_reset_positions", 0x23412D50, (void *)hy_synth_reset_positions, {0x83, 0xEC, 0x0C, 0x53, 0x55}},
    {"synth_set_voice", 0x23413310, (void *)hy_synth_set_voice, {0x6A, 0xFF, 0x68, 0xDB, 0xFD}},
    {"channel_init", 0x23401F90, (void *)hy_channel_init, {0x6A, 0xFF, 0x68, 0x5E, 0xFC}},
    {"channel_clear_output", 0x23406A60, (void *)hy_channel_clear_output, {0xD9, 0xEE, 0x33, 0xC0, 0x89}},
    {"synth_reload_params", 0x23412BB0, (void *)hy_synth_reload_params, {0x56, 0x8B, 0xF1, 0x8B, 0x4E}},
    {"channel_set_method", 0x23401AA0, (void *)hy_channel_set_method, {0x53, 0x55, 0x8B, 0x6C, 0x24}},
    {"channel_unlock", 0x23401B50, (void *)hy_channel_unlock, {0x8B, 0x41, 0x58, 0x6A, 0x00}},
    {"voice_lookup", 0x23427E90, (void *)hy_voice_lookup, {0x8B, 0x44, 0x24, 0x08, 0x8B}},
    {"voice_list_find", 0x234244B0, (void *)hy_voice_list_find, {0x8B, 0x44, 0x24, 0x04, 0x85}},
    {"voice_select", 0x23427CC0, (void *)hy_voice_select, {0x8B, 0x15, 0x34, 0x3E, 0x48}, 2, 0x23483E34},
    {"cached_file_open", 0x23426E10, (void *)hy_cached_file_open, {0x55, 0x56, 0x8B, 0xF1, 0x8B}},
    {"language_folders_init", 0x23424F70, (void *)hy_language_folders_init, {0x33, 0xC0, 0x0F, 0xB7, 0x88}},
    {"voice_header_init", 0x234235A0, (void *)hy_voice_header_init, {0x56, 0x8B, 0xF1, 0xE8, 0xB8}},
    {"voice_header_defaults", 0x23422D60, (void *)hy_voice_header_defaults, {0x83, 0xEC, 0x08, 0x53, 0x56}},
    {"voice_header_reset", 0x23422EC0, (void *)hy_voice_header_reset, {0x56, 0x68, 0x0C, 0x03, 0x00}},
    {"voice_header_parse", 0x234238F0, (void *)hy_voice_header_parse, {0x83, 0xEC, 0x14, 0x53, 0x55}},
    {"file_header_check", 0x23425550, (void *)hy_file_header_check, {0x56, 0x8B, 0x74, 0x24, 0x08}},
    {"symbol_refresh", 0x23417E90, (void *)hy_symbol_refresh, {0x56, 0x8B, 0xF1, 0x8B, 0x4E}},
    {"text_queue_reset", 0x2341EBD0, (void *)hy_text_queue_reset, {0x56, 0x8B, 0xF1, 0x8B, 0x4E}},
    {"sym_boundary", 0x23421AB0, (void *)hy_sym_boundary, {0x8B, 0x44, 0x24, 0x04, 0x33}},
    {"sym_blank", 0x23421AE0, (void *)hy_sym_blank, {0x8B, 0x44, 0x24, 0x04, 0x33}},
    {"isymbol_reset", 0x23417F60, (void *)hy_isymbol_reset, {0x8B, 0x41, 0x1C, 0x83, 0xC0}},
    {"texts_reset", 0x234183A0, (void *)hy_texts_reset, {0x8B, 0x41, 0x1C, 0x83, 0xC0}},
    {"grammar_reset", 0x23418850, (void *)hy_grammar_reset, {0x8B, 0x41, 0x1C, 0x83, 0xC0}},
    {"phoneme_reset", 0x23418A90, (void *)hy_phoneme_reset, {0x8B, 0x41, 0x1C, 0x83, 0xC0}},
    {"buffer_free", 0x23421570, (void *)hy_buffer_free, {0x56, 0x8B, 0xF1, 0x8B, 0x06}},
    {"list_peek", 0x234217F0, (void *)hy_list_peek, {0x56, 0x8B, 0x71, 0x14, 0x39}},
    {"list_advance", 0x23421850, (void *)hy_list_advance, {0x56, 0x8B, 0xF1, 0x8B, 0x46}},
    {"list_get", 0x234218D0, (void *)hy_list_get, {0x8B, 0x44, 0x24, 0x04, 0x50}},
    {"list_push", 0x234218F0, (void *)hy_list_push, {0x8B, 0x41, 0x28, 0x0F, 0xAF}},
    {"key_search", 0x23421960, (void *)hy_key_search, {0x8B, 0x4C, 0x24, 0x0C, 0x85}},
    {"wcs_last", 0x23421A80, (void *)hy_wcs_last, {0x8B, 0x44, 0x24, 0x04, 0x66}},
    {"wcs_after", 0x23421AA0, (void *)hy_wcs_after, {0x8B, 0x44, 0x24, 0x04, 0x66}},
    {"sym_match", 0x23421B70, (void *)hy_sym_match, {0x8B, 0x54, 0x24, 0x08, 0x0F}},
    {"rule_split", 0x23420970, (void *)hy_rule_split, {0x8B, 0x4C, 0x24, 0x04, 0x66}},
    {"is_clause_end", 0x23417D60, (void *)hy_is_clause_end, {0x0F, 0xB7, 0x44, 0x24, 0x04}},
    {"voice_list_find_key", 0x23424580, (void *)hy_voice_list_find_key, {0x8B, 0x51, 0x04, 0x33, 0xC0}},
    {"symbol_at_flagless", 0x2341A240, (void *)hy_symbol_at_flagless, {0x8B, 0x41, 0x34, 0x33, 0xC9}},
    {"texts_match", 0x23419BA0, (void *)hy_texts_match, {0x53, 0x8B, 0x5C, 0x24, 0x0C}},
    {"grammar_match", 0x2341A0D0, (void *)hy_grammar_match, {0x53, 0x8B, 0x5C, 0x24, 0x10}},
    {"phoneme_match", 0x2341A280, (void *)hy_phoneme_match, {0x53, 0x8B, 0x5C, 0x24, 0x10}},
    {"prosody_match", 0x2341A4E0, (void *)hy_prosody_match, {0x53, 0x8B, 0x5C, 0x24, 0x0C}},
    {"texts_skim", 0x2341A970, (void *)hy_texts_skim, {0x57, 0x8B, 0xF9, 0x8B, 0x47}},
    {"isymbol_skim", 0x2341AA40, (void *)hy_isymbol_skim, {0x32, 0xC0, 0xC2, 0x04, 0x00}},
    {"texts_room", 0x234183C0, (void *)hy_texts_room, {0x51, 0x53, 0x55, 0x56, 0x8B}},
    {"phoneme_room", 0x23418AB0, (void *)hy_phoneme_room, {0x51, 0x53, 0x55, 0x56, 0x8B}},
    {"isymbol_room", 0x23417F80, (void *)hy_isymbol_room, {0x53, 0x56, 0x8B, 0xF1, 0x8B}},
    {"isymbol_terminate", 0x23417F10, (void *)hy_isymbol_terminate, {0x51, 0x8B, 0x54, 0x24, 0x08}},
    {"isymbol_add_chars", 0x2341A730, (void *)hy_isymbol_add_chars, {0x66, 0x8B, 0x44, 0x24, 0x18}},
    {"isymbol_take", 0x23419630, (void *)hy_isymbol_take, {0x56, 0x8B, 0xF1, 0x8B, 0x06}},
    {"grammar_take", 0x23418970, (void *)hy_grammar_take, {0x56, 0x57, 0x8B, 0x7C, 0x24}},
    {"phoneme_take", 0x23418EA0, (void *)hy_phoneme_take, {0x56, 0x57, 0x8B, 0x7C, 0x24}},
    {"symbol_copy", 0x234181A0, (void *)hy_symbol_copy, {0x8B, 0x54, 0x24, 0x08, 0x85}},
    {"sym_from_char", 0x23419660, (void *)hy_sym_from_char, {0x53, 0x8B, 0x5C, 0x24, 0x0C}},
    {"char_search", 0x23419290, (void *)hy_char_search, {0x8B, 0x4C, 0x24, 0x0C, 0x85}},
    {"params_set", 0x2340D6F0, (void *)hy_params_set, {0x8B, 0x54, 0x24, 0x08, 0x83}},
    {"params_apply_list", 0x2340D850, (void *)hy_params_apply_list, {0x83, 0xEC, 0x08, 0x80, 0x7C}},
    {"rules_param_changes", 0x23418260, (void *)hy_rules_param_changes, {0x53, 0x8B, 0x5C, 0x24, 0x08}},
    {"rules_runs", 0x23418040, (void *)hy_rules_runs, {0x83, 0xEC, 0x0C, 0x53, 0x56}},
    {"rules_try", 0x2341AA50, (void *)hy_rules_try, {0x51, 0x83, 0x7C, 0x24, 0x08}},
    {"rules_apply", 0x2341A570, (void *)hy_rules_apply, {0x83, 0xEC, 0x10, 0x53, 0x0F}},
    {"rules_run", 0x2341ABA0, (void *)hy_rules_run, {0x83, 0xEC, 0x40, 0x53, 0x8B}},
    {"rules_stage", 0x23418310, (void *)hy_rules_stage, {0x8B, 0x44, 0x24, 0x08, 0x56}},
    {"rules_stage_input", 0x23418350, (void *)hy_rules_stage_input, {0x8B, 0x44, 0x24, 0x0C, 0x56}},
    {"rules_words", 0x23419DE0, (void *)hy_rules_words, {0x83, 0xEC, 0x18, 0x53, 0x55}},
    {"rules_word_classes", 0x23418870, (void *)hy_rules_word_classes, {0x51, 0x53, 0x8B, 0x5C, 0x24}},
    {"rules_marks", 0x23418BC0, (void *)hy_rules_marks, {0x83, 0xEC, 0x0C, 0x53, 0x56}},
    {"rules_stress", 0x23418D40, (void *)hy_rules_stress, {0x83, 0x7C, 0x24, 0x0C, 0x00}},
    {"rules_stress_from", 0x2341A260, (void *)hy_rules_stress_from, {0x8B, 0x44, 0x24, 0x04, 0x8B}},
    {"text_scan_input", 0x23419A60, (void *)hy_text_scan_input, {0x51, 0x53, 0x55, 0x8B, 0x6C}},
    {"text_pipeline", 0x2341EEC0, (void *)hy_text_pipeline, {0x56, 0x8B, 0xF1, 0x8B, 0x46}},
    {"text_queue_output", 0x2341F080, (void *)hy_text_queue_output, {0x53, 0x8B, 0xD9, 0x80, 0x7B}},
    {"text_queue_pump", 0x2341F5C0, (void *)hy_text_queue_pump, {0x56, 0x8B, 0xF1, 0x83, 0x3E}},
    {"texts_add_text", 0x23419860, (void *)hy_texts_add_text, {0x51, 0x56, 0x57, 0x8B, 0x7C}},
    {"symbol_add_newline", 0x23417ED0, (void *)hy_symbol_add_newline, {0x51, 0x56, 0x8B, 0xF1, 0x0F}},
    {"symbol_load_params", 0x234182E0, (void *)hy_symbol_load_params, {0x56, 0x8B, 0xF1, 0x8B, 0x46}},
    {"symbol_queue_change", 0x23418250, (void *)hy_symbol_queue_change, {0x8B, 0x49, 0x24, 0x85, 0xC9}},
    {"syms_to_text", 0x23419450, (void *)hy_syms_to_text, {0x8B, 0x54, 0x24, 0x0C, 0x85}},
    {"param_mask", 0x2340D810, (void *)hy_param_mask, {0x8B, 0x44, 0x24, 0x04, 0x8B}},
    {"voice_key_find", 0x234184D0, (void *)hy_voice_key_find, {0x8B, 0x44, 0x24, 0x04, 0x83}},
    {"language_index", 0x234230B0, (void *)hy_language_index, {0x56, 0x8B, 0x74, 0x24, 0x08}},
    {"text_queue_clear", 0x2341ECA0, (void *)hy_text_queue_clear, {0x56, 0x8B, 0xF1, 0x8B, 0x4E}},
    {"text_queue_input", 0x2341ECC0, (void *)hy_text_queue_input, {0x8B, 0x44, 0x24, 0x10, 0x8B}},
    {"text_queue_load_params", 0x2341ED00, (void *)hy_text_queue_load_params, {0x56, 0x8B, 0xF1, 0x8B, 0x4E}},
    {"text_queue_changes", 0x2341ED30, (void *)hy_text_queue_changes, {0x55, 0x8B, 0xEC, 0x83, 0xE4}},
    {"text_queue_append", 0x2341EDB0, (void *)hy_text_queue_append, {0x53, 0x56, 0x8B, 0x74, 0x24}},
    {"text_queue_counts", 0x2341EE30, (void *)hy_text_queue_counts, {0x8B, 0x41, 0x30, 0x8B, 0x50}},
    {"text_queue_strings", 0x2341EE60, (void *)hy_text_queue_strings, {0x56, 0x8B, 0xF1, 0x8B, 0x46}},
    {"params_apply_array", 0x2340D7D0, (void *)hy_params_apply_array, {0x53, 0x8B, 0x5C, 0x24, 0x0C}},
    {"synth_queue_changes", 0x23412BE0, (void *)hy_synth_queue_changes, {0x83, 0xEC, 0x08, 0x53, 0x57}},
    {"channel_lock", 0x23401B30, (void *)hy_channel_lock, {0x8B, 0x44, 0x24, 0x04, 0x8B}},
    {"tts_ttp", 0x23403930, (void *)hy_tts_ttp, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_append_in_context", 0x23404120, (void *)hy_tts_append_in_context, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_speak_append", 0x23404420, (void *)hy_tts_speak_append, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_speak", 0x23404550, (void *)hy_tts_speak, {0x56, 0x8B, 0x74, 0x24, 0x08}},
    {"channel_get_method", 0x23401A90, (void *)hy_channel_get_method, {0x8B, 0x81, 0xB8, 0x01, 0x00}},
    {"channel_get_format", 0x23401A20, (void *)hy_channel_get_format, {0x8B, 0x91, 0xA4, 0x01, 0x00}},
    {"channel_check_format", 0x23401A60, (void *)hy_channel_check_format, {0x8B, 0x44, 0x24, 0x04, 0x66}},
    {"channel_set_status", 0x234015F0, (void *)hy_channel_set_status, {0x83, 0xB9, 0xB8, 0x01, 0x00}},
    {"channel_inject", 0x234017E0, (void *)hy_channel_inject, {0x8B, 0x44, 0x24, 0x04, 0x85}},
    {"params_clamp", 0x2340D780, (void *)hy_params_clamp, {0x8B, 0x44, 0x24, 0x04, 0x83}},
    {"language_id", 0x234027D0, (void *)hy_language_id, {0x8B, 0x44, 0x24, 0x04, 0x85}},
    {"voice_list_recent", 0x23424530, (void *)hy_voice_list_recent, {0x53, 0x57, 0x8B, 0x79, 0x04}},
    {"voice_take_recent", 0x23427E10, (void *)hy_voice_take_recent, {0xA1, 0x34, 0x3E, 0x48, 0x23}, 1, 0x23483E34},
    {"tts_append", 0x23405AA0, (void *)hy_tts_append, {0x8B, 0x44, 0x24, 0x10, 0x8B}},
    {"tts_mute", 0x23403800, (void *)hy_tts_mute, {0x57, 0x8B, 0x7C, 0x24, 0x08}},
    {"tts_get_params", 0x234033F0, (void *)hy_tts_get_params, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_desc_params", 0x234032E0, (void *)hy_tts_desc_params, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_get_voice_data_ptr", 0x23404620, (void *)hy_tts_get_voice_data_ptr, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_set_audio_method", 0x23404A20, (void *)hy_tts_set_audio_method, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_get_audio_method", 0x23404920, (void *)hy_tts_get_audio_method, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_get_wave_format", 0x23404720, (void *)hy_tts_get_wave_format, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_set_wave_format", 0x23404820, (void *)hy_tts_set_wave_format, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_set_status", 0x23404B20, (void *)hy_tts_set_status, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_get_install_desc", 0x23402FA0, (void *)hy_tts_get_install_desc, {0x56, 0x8B, 0x74, 0x24, 0x08}},
    {"tts_get_param_value", 0x234034F0, (void *)hy_tts_get_param_value, {0x57, 0x8B, 0x7C, 0x24, 0x08}},
    {"tts_inject_params", 0x234045A0, (void *)hy_tts_inject_params, {0x56, 0x8B, 0x74, 0x24, 0x08}},
    {"tts_read_status", 0x23403890, (void *)hy_tts_read_status, {0xE8, 0xAB, 0xF0, 0xFF, 0xFF}},
    {"tts_get_voices", 0x23404CD0, (void *)hy_tts_get_voices, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_get_charset", 0x234035D0, (void *)hy_tts_get_charset, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"sdk_open", 0x23407CB0, (void *)hy_sdk_open, {0x51, 0x6A, 0x00, 0x6A, 0x00}},
    {"sdk_close", 0x23407CD0, (void *)hy_sdk_close, {0x6A, 0x00, 0xE8, 0x69, 0xD4}},
    {"sdk_version", 0x23407CE0, (void *)hy_sdk_version, {0x6A, 0x00, 0xE8, 0x09, 0xB3}},
    {"sdk_config", 0x23407CF0, (void *)hy_sdk_config, {0xE9, 0x4B, 0xB4, 0xFF, 0xFF}},
    {"sdk_dialog", 0x23407D00, (void *)hy_sdk_dialog, {0xE9, 0xBB, 0xB4, 0xFF, 0xFF}},
    {"sdk_desc_params", 0x23407D10, (void *)hy_sdk_desc_params, {0x8B, 0x44, 0x24, 0x08, 0x8B}},
    {"sdk_get_params", 0x23407D30, (void *)hy_sdk_get_params, {0x8B, 0x44, 0x24, 0x04, 0x50}},
    {"sdk_get_param_value", 0x23407D40, (void *)hy_sdk_get_param_value, {0x8B, 0x44, 0x24, 0x0C, 0x8B}},
    {"sdk_get_charset", 0x23407D60, (void *)hy_sdk_get_charset, {0x8B, 0x44, 0x24, 0x0C, 0x8B}},
    {"sdk_mute", 0x23407D80, (void *)hy_sdk_mute, {0xC7, 0x44, 0x24, 0x04, 0x00}},
    {"sdk_read_status", 0x23407D90, (void *)hy_sdk_read_status, {0x8B, 0x44, 0x24, 0x04, 0x50}},
    {"sdk_ttp", 0x23407DA0, (void *)hy_sdk_ttp, {0x8B, 0x44, 0x24, 0x1C, 0x8B}},
    {"sdk_pts", 0x23407DD0, (void *)hy_sdk_pts, {0x8B, 0x44, 0x24, 0x18, 0x8B}},
    {"sdk_get_pros", 0x23407E00, (void *)hy_sdk_get_pros, {0x8B, 0x44, 0x24, 0x20, 0x8B}},
    {"sdk_get_units", 0x23407E40, (void *)hy_sdk_get_units, {0x8B, 0x44, 0x24, 0x1C, 0x8B}},
    {"sdk_append", 0x23407E70, (void *)hy_sdk_append, {0x8B, 0x44, 0x24, 0x10, 0x8B}},
    {"sdk_append_in_context", 0x23407E90, (void *)hy_sdk_append_in_context, {0x8B, 0x44, 0x24, 0x18, 0x8B}},
    {"sdk_speak_append", 0x23407EC0, (void *)hy_sdk_speak_append, {0x6A, 0x00, 0xE8, 0x59, 0xC5}},
    {"sdk_speak", 0x23407ED0, (void *)hy_sdk_speak, {0x8B, 0x44, 0x24, 0x10, 0x8B}},
    {"sdk_inject_params", 0x23407EF0, (void *)hy_sdk_inject_params, {0x8B, 0x44, 0x24, 0x08, 0x8B}},
    {"sdk_get_voice_data_ptr", 0x23407F10, (void *)hy_sdk_get_voice_data_ptr, {0x8B, 0x44, 0x24, 0x04, 0x50}},
    {"sdk_get_wave_format", 0x23407F20, (void *)hy_sdk_get_wave_format, {0x8B, 0x44, 0x24, 0x04, 0x50}},
    {"sdk_set_wave_format", 0x23407F30, (void *)hy_sdk_set_wave_format, {0x8B, 0x44, 0x24, 0x04, 0x50}},
    {"sdk_get_audio_method", 0x23407F40, (void *)hy_sdk_get_audio_method, {0x8B, 0x44, 0x24, 0x04, 0x50}},
    {"sdk_set_status", 0x23407F50, (void *)hy_sdk_set_status, {0x8B, 0x44, 0x24, 0x04, 0x50}},
    {"sdk_get_langs", 0x23407F60, (void *)hy_sdk_get_langs, {0xE9, 0xBB, 0xCC, 0xFF, 0xFF}},
    {"sdk_get_voices", 0x23407F70, (void *)hy_sdk_get_voices, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"sdk_get_voices_ex", 0x234080C0, (void *)hy_sdk_get_voices_ex, {0x8B, 0x44, 0x24, 0x0C, 0x8B}},
    {"sdk_audio_callback", 0x234080E0, (void *)hy_sdk_audio_callback, {0xA1, 0x90, 0xE9, 0x46, 0x23}, 1, 0x2346E990},
    {"sdk_set_audio_method", 0x23408110, (void *)hy_sdk_set_audio_method, {0x8B, 0x4C, 0x24, 0x04, 0x8B}},
    {"tts_close", 0x23405140, (void *)hy_tts_close, {0x56, 0x8B, 0x74, 0x24, 0x08}},
    {"tts_close_down", 0x23405AD0, (void *)hy_tts_close_down, {0xA1, 0x1C, 0xE5, 0x46, 0x23}, 1, 0x2346E51C},
    {"engine_stop", 0x234063F0, (void *)hy_engine_stop, {0x83, 0x3D, 0x28, 0xE5, 0x46}, 2, 0x2346E528},
    {"tts_version", 0x23402FF0, (void *)hy_tts_version, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_get_langs", 0x23404C20, (void *)hy_tts_get_langs, {0x55, 0x8B, 0xEC, 0x6A, 0xFE}},
    {"tts_config", 0x23403140, (void *)hy_tts_config, {0x51, 0xA1, 0x1C, 0xE5, 0x46}, 2, 0x2346E51C},
    {"tts_dialog", 0x234031C0, (void *)hy_tts_dialog, {0xE8, 0x7B, 0xF7, 0xFF, 0xFF}},
    {"tts_startup", 0x23402F70, (void *)hy_tts_startup, {0xA1, 0x1C, 0xE5, 0x46, 0x23}, 1, 0x2346E51C},
    {"tts_open", 0x23404F60, (void *)hy_tts_open, {0xA1, 0x1C, 0xE5, 0x46, 0x23}, 1, 0x2346E51C},
    {"tts_pts", 0x23405270, (void *)hy_tts_pts, {0x51, 0x56, 0x8B, 0x74, 0x24}},
    {"syms_from_chars", 0x234193B0, (void *)hy_syms_from_chars, {0x55, 0x56, 0x8B, 0x74, 0x24}},
    {"tts_get_units", 0x23403D40, (void *)hy_tts_get_units, {0x83, 0xEC, 0x0C, 0x57, 0x8B}},
    {"tts_get_pros", 0x234054F0, (void *)hy_tts_get_pros, {0x83, 0xEC, 0x14, 0x53, 0x8B}},
    {"synth_next_utterance", 0x23412E00, (void *)hy_synth_next_utterance, {0x53, 0x55, 0x8B, 0x6C, 0x24}},
    {"synth_split_positions", 0x23413B00, (void *)hy_synth_split_positions, {0x83, 0xEC, 0x38, 0x8B, 0x81}},
    {"synth_levels", 0x2340DB80, (void *)hy_synth_levels, {0x83, 0xEC, 0x40, 0x55, 0x8B}},
    {"pitch_reset", 0x23410FE0, (void *)hy_pitch_reset, {0x33, 0xC0, 0x89, 0x81, 0xD8}},
    {"pitch_question", 0x23411040, (void *)hy_pitch_question, {0x83, 0xB9, 0xE4, 0x12, 0x00}},
    {"pitch_ending", 0x234110A0, (void *)hy_pitch_ending, {0x8B, 0x44, 0x24, 0x04, 0x0F}},
    {"sym_newline", 0x23421B20, (void *)hy_sym_newline, {0x8B, 0x44, 0x24, 0x04, 0xB9}},
    {"synth_choose_segments", 0x23413920, (void *)hy_synth_choose_segments, {0x83, 0xEC, 0x20, 0xA1}, 4, 0x2345279C},
    {"lunt_find", 0x23421010, (void *)hy_lunt_find, {0x83, 0xEC, 0x38, 0x53, 0x8B}},
    {"synth_start", 0x2340FA30, (void *)hy_synth_start, {0x53, 0x55, 0x56, 0x8B, 0xE9}},
    {"synth_step", 0x2340FCA0, (void *)hy_synth_step, {0x51, 0x53, 0x56, 0x8B, 0xF1}},
    {"tracks_shift", 0x234124E0, (void *)hy_tracks_shift, {0x8B, 0x41, 0x18, 0x8B, 0x51}},
    {"tracks_shift_end", 0x234125D0, (void *)hy_tracks_shift_end, {0x8B, 0x41, 0x04, 0x83, 0xCA}},
    {"tracks_plan", 0x23412610, (void *)hy_tracks_plan, {0x83, 0xEC, 0x4C, 0x53, 0x55}},
    {"ms_at_speed", 0x23421BD0, (void *)hy_ms_at_speed, {0x8B, 0x4C, 0x24, 0x08, 0x83}},
    {"unit_duration", 0x234114C0, (void *)hy_unit_duration, {0x83, 0xEC, 0x10, 0x8B, 0x4C}},
    {"word_fit", 0x23410E50, (void *)hy_word_fit, {0x51, 0x53, 0x56, 0x8B, 0x71}},
    {"word_contour", 0x23411D10, (void *)hy_word_contour, {0x83, 0xEC, 0x08, 0x8B, 0x54}},
    {"word_at_speed", 0x23412010, (void *)hy_word_at_speed, {0x83, 0xEC, 0x0C, 0x53, 0x55}},
    {"word_follow", 0x23410E00, (void *)hy_word_follow, {0x56, 0x8B, 0xF1, 0xE8, 0x38}},
    {"pitch_tune", 0x234112C0, (void *)hy_pitch_tune, {0x8B, 0x81, 0xEC, 0x12, 0x00}},
    {"pitch_range", 0x23411380, (void *)hy_pitch_range, {0x56, 0x57, 0x8B, 0x7C, 0x24}},
    {"sfx_queue", 0x234175C0, (void *)hy_sfx_queue, {0x56, 0x57, 0x66, 0x8B, 0x7C}},
    {"slot_events", 0x234142A0, (void *)hy_slot_events, {0x55, 0x8B, 0x6C, 0x24, 0x08}},
    {"synth_pause", 0x23413010, (void *)hy_synth_pause, {0x51, 0x55, 0x8B, 0x6C, 0x24}},
    {"pause_for_ending", 0x23413160, (void *)hy_pause_for_ending, {0x8B, 0x81, 0x64, 0x3A, 0x00}},
    {"skip_slots", 0x23414F70, (void *)hy_skip_slots, {0x51, 0x53, 0x56, 0x8B, 0xF1}},
    {"read_word", 0x23414740, (void *)hy_read_word, {0x56, 0x8B, 0xF1, 0xE8, 0x08}},
    {"build_positions", 0x23415050, (void *)hy_build_positions, {0x83, 0xEC, 0x18, 0x53, 0x55}},
    {"tree_init", 0x23420780, (void *)hy_tree_init, {0x6A, 0xFF, 0x68}, 3, 0x234401DC},
    {"tree_free", 0x23420610, (void *)hy_tree_free, {0x53, 0x56, 0x8B, 0xF1, 0x57}},
    {"tree_link_after", 0x23421150, (void *)hy_tree_link_after, {0xB9}, 1, 0x2347FA80},
    {"tree_link_remove", 0x234211C0, (void *)hy_tree_link_remove, {0x56, 0x8B, 0x74, 0x24, 0x08}},
    {"tree_add_child", 0x23421220, (void *)hy_tree_add_child, {0x57, 0xB9}, 2, 0x2347FA80},
    {"tree_delete", 0x23421290, (void *)hy_tree_delete, {0x53, 0x8B, 0x5C, 0x24, 0x08}},
    {"tree_prune", 0x23421390, (void *)hy_tree_prune, {0x8B, 0x54, 0x24, 0x04, 0x8B}},
    {"search_start", 0x2341F740, (void *)hy_search_start, {0x56, 0xB9}, 2, 0x2347FA80},
    {"search_end", 0x2341F7C0, (void *)hy_search_end, {0xB9}, 1, 0x2347FA80},
    {"search_add", 0x2341FDD0, (void *)hy_search_add, {0x83, 0xEC, 0x50, 0x8B, 0x44}},
    {"search_no_rule", 0x2341FB10, (void *)hy_search_no_rule, {0x53, 0x56, 0x57, 0x8B, 0x7C}},
    {"search_keep", 0x2341FBF0, (void *)hy_search_keep, {0x83, 0xEC, 0x08, 0x8B, 0x44}},
    {"search_path", 0x2341F8A0, (void *)hy_search_path, {0x56, 0x6A, 0xFF, 0xE8, 0xA8}},
    {"search_apply", 0x2341F970, (void *)hy_search_apply, {0x57, 0x8B, 0x7C, 0x24, 0x0C}},
    {"search_free_list", 0x2341FAE0, (void *)hy_search_free_list, {0x8B, 0x44, 0x24, 0x04, 0x83}},
    {"synth_select_units", 0x2340E110, (void *)hy_synth_select_units, {0x83, 0xEC, 0x0C, 0x55, 0x56}},
    {"language_list_build", 0x234269C0, (void *)hy_language_list_build, {0x81, 0xEC, 0xFC, 0x0A, 0x00}},
    {"language_list_release", 0x23423070, (void *)hy_language_list_release, {0x53, 0x8B, 0xD9, 0x8B, 0x43}},
    {"voice_list_read", 0x23425980, (void *)hy_voice_list_read, {0x6A, 0xFF, 0x68}, 3, 0x2344027E},
    {"voice_list_write", 0x234261D0, (void *)hy_voice_list_write, {0x81, 0xEC, 0x34, 0x04, 0x00}},
    {"vl_init", 0x23424160, (void *)hy_vl_init, {0x8B, 0xC1, 0x33, 0xC9, 0x83}},
    {"vl_append", 0x23424190, (void *)hy_vl_append, {0x6A, 0xFF, 0x68}, 3, 0x2344020B},
    {"vl_copy_objects", 0x23424260, (void *)hy_vl_copy_objects, {0x6A, 0xFF, 0x68}, 3, 0x23440246},
    {"vl_release_entry", 0x234243A0, (void *)hy_vl_release_entry, {0x8B, 0xC1, 0x83, 0x38, 0x00}},
    {"vl_same", 0x234243D0, (void *)hy_vl_same, {0x51, 0x8B, 0x44, 0x24, 0x08}},
    {"vl_find_name", 0x234245B0, (void *)hy_vl_find_name, {0x55, 0x8B, 0x69, 0x04, 0x33}},
    {"vl_clear", 0x23424630, (void *)hy_vl_clear, {0x51, 0x55, 0x56, 0x33, 0xED}},
    {"vl_remove", 0x23424700, (void *)hy_vl_remove, {0x53, 0x8B, 0xD9, 0x83, 0x3B}},
    {"vl_copy", 0x234247D0, (void *)hy_vl_copy, {0x51, 0x56, 0x8B, 0x74, 0x24}},
    {"vl_sort", 0x23424840, (void *)hy_vl_sort, {0x8B, 0x41, 0x04, 0x83, 0xF8}},
    {"vl_release", 0x23424880, (void *)hy_vl_release, {0x8B, 0x01, 0x85, 0xC0, 0x76}},
    {"vl_scan", 0x23426F70, (void *)hy_vl_scan, {0x55, 0x8B, 0xEC, 0x83, 0xE4}},
    {"vl_build", 0x23427610, (void *)hy_vl_build, {0x6A, 0xFF, 0x68}, 3, 0x2344031B},
    {"vl_end", 0x23427A70, (void *)hy_vl_end, {0xA1}, 1, 0x23483E34},
    {"cached_files_release_all", 0x23426CF0, (void *)hy_cached_files_release_all, {0x51, 0x53, 0x55, 0x56, 0x57}},
    {"settings_load", 0x23417440, (void *)hy_settings_load, {0x80, 0x3D}, 2, 0x2347D6F3},
    {"settings_folders", 0x23416C90, (void *)hy_settings_folders, {0x81, 0xEC, 0x10, 0x02, 0x00}},
    {"engine_start", 0x23406940, (void *)hy_engine_start, {0x80, 0x3D}, 2, 0x2346E525},
    {"engine_tick", 0x23406280, (void *)hy_engine_tick, {0x53, 0x8B, 0x5C, 0x24, 0x10}},
    {"channel_reset", 0x234016F0, (void *)hy_channel_reset, {0x53, 0x56, 0x8B, 0xF1, 0x8B}},
    {"engine_thread", 0x234064F0, (void *)hy_original_thread, {0x81, 0xEC, 0x38, 0x02, 0x00}},
    {"analysis_block", 0x23410870, (void *)hy_analysis_block, {0x83, 0xEC, 0x50, 0xA1}, 4, 0x2345279C},
    {"analysis_handover", 0x23410AE0, (void *)hy_analysis_handover, {0x83, 0xEC, 0x50, 0xA1}, 4, 0x2345279C},
    {"history_push_int", 0x2340F930, (void *)hy_history_push_int, {0x56, 0x8B, 0xF1, 0x83, 0x3E}},
    {"history_push_params", 0x2340F990, (void *)hy_history_push_params, {0x83, 0xEC, 0x44, 0xA1}, 4, 0x2345279C},
    {"decoder_setup", 0x23409260, (void *)hy_decoder_setup, {0x55, 0x8B, 0xEC, 0x83, 0xE4}},
    {"unit_decode", 0x23408CE0, (void *)hy_unit_decode, {0x55, 0x8B, 0xEC, 0x83, 0xE4}},
    {"parametric_block", 0x2340FF40, (void *)hy_parametric_block, {0x83, 0xEC, 0x60, 0xA1}, 4, 0x2345279C},
    {"parametric_handover", 0x234104F0, (void *)hy_parametric_handover, {0x83, 0xEC, 0x58, 0xA1}, 4, 0x2345279C},
    {"device_load", 0x23401390, (void *)hy_device_load, {0x53, 0x56, 0x33, 0xDB, 0x33}},
    {"device_unload", 0x234014B0, (void *)hy_device_unload, {0x53, 0x33, 0xDB, 0x38, 0x1D}},
    {"device_open", 0x23401430, (void *)hy_device_open, {0xA1}, 1, 0x234540CC},
    {"device_close", 0x23401460, (void *)hy_device_close, {0x80, 0x3D}, 2, 0x234540E4},
    {"device_reset", 0x23401400, (void *)hy_device_reset, {0xA1}, 1, 0x234540D4},
    {"mixer_query", 0x234026B0, (void *)hy_mixer_query, {0x8B, 0x44, 0x24, 0x04, 0x3B}},
    {"mixer_stop", 0x23402780, (void *)hy_mixer_stop, {0xA1}, 1, 0x23450020},
    {"language_code", 0x234078C0, (void *)hy_language_code, {0x83, 0xEC, 0x08, 0x56, 0x8B}},
    {"user_language_code", 0x23407970, (void *)hy_user_language_code, {0xFF, 0x15}, 2, 0x234410B0},
    {"activation_language", 0x23422840, (void *)hy_activation_language, {0x8B, 0x44, 0x24, 0x04, 0x83}},
    {"prompts_path", 0x234227B0, (void *)hy_prompts_path, {0x83, 0xEC, 0x24, 0xA1}, 4, 0x2345279C},
    {"prompts_read", 0x23405B20, (void *)hy_prompts_read, {0x83, 0xEC, 0x08, 0x53, 0x55}},
    {"prompts_load", 0x23422A40, (void *)hy_prompts_load, {0x81, 0xEC, 0x10, 0x02, 0x00}},
    {"install_desc_init", 0x23422570, (void *)hy_install_desc_init, {0x8B, 0x44, 0x24, 0x04, 0x53}},
    {"install_product", 0x23422870, (void *)hy_install_product, {0x81, 0xEC, 0x28, 0x06, 0x00}},
    {"synth_has_work", 0x2340E070, (void *)hy_synth_has_work, {0x33, 0xC0, 0x83, 0xB9, 0x2C}},
};

static int env_list_has(const char *var, const char *name)
{
    char buf[1024];
    char *tok, *ctx = NULL;
    DWORD n = GetEnvironmentVariableA(var, buf, sizeof buf);
    if (!n || n >= sizeof buf) return 0;
    for (tok = strtok_s(buf, ",", &ctx); tok; tok = strtok_s(NULL, ",", &ctx))
        if (!strcmp(tok, "all") || !strcmp(tok, name)) return 1;
    return 0;
}

static int write_jump(uint8_t *at, const void *target)
{
    DWORD old;
    int32_t rel = (int32_t)((const uint8_t *)target - (at + 5));
    if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
    at[0] = 0xE9;
    memcpy(at + 1, &rel, 4);
    VirtualProtect(at, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 5);
    return 1;
}

/*
 * Patch the original. Returns the number of functions now running as C, or
 * -1 if `orig` is not A3s.dll 3.06. Call before TTSStartUp.
 */
__declspec(dllexport) int __cdecl oo_hybrid_install(HMODULE orig)
{
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)orig;
    const IMAGE_NT_HEADERS *nt;
    char st[64];
    int i, count = 0;

    if (!orig) return -1;
    nt = (const IMAGE_NT_HEADERS *)((const uint8_t *)orig + dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != ORIG_TIMESTAMP) return -1;
    g_base = (uint8_t *)orig;

    if (GetEnvironmentVariableA("OO_HYBRID_SELFTEST", st, sizeof st) && st[0]) {
        if (!strcmp(st, "1")) strcpy_s(st, sizeof st, "biquad_run"); /* the original meaning */
        for (i = 0; i < P_COUNT; ++i)
            if (!strcmp(st, patches[i].name)) g_selftest = i;
    }

    /* rand() is shared with original code that still calls it */
    oo_crt_bind_rand((int(__cdecl *)(void))ORIG(0x2342BE77), (void(__cdecl *)(unsigned int))ORIG(0x2342BE6A));

    /* exp/cos run as the C ports unless OO_HYBRID_ORIG_CRT is set */
    if (GetEnvironmentVariableA("OO_HYBRID_ORIG_CRT", NULL, 0) != 0)
        oo_crt_bind_original((double(__cdecl *)(double))ORIG(0x2342BBF0),  /* _exp */
                             (double(__cdecl *)(double))ORIG(0x2342BC80)); /* _cos */

    for (i = 0; i < P_COUNT; ++i) {
        uint8_t *at = (uint8_t *)ORIG(patches[i].va);
        uint8_t expect[5];
        if (env_list_has("OO_HYBRID_DISABLE", patches[i].name)) continue;
        memcpy(expect, patches[i].expect, 5);
        if (patches[i].abs_at) { /* an address in the code: relocated with the image */
            uint32_t va = (uint32_t)(uintptr_t)ORIG(patches[i].abs_va);
            memcpy(expect + patches[i].abs_at, &va, (size_t)(5 - patches[i].abs_at));
        }
        if (memcmp(at, expect, 5) != 0) {
            fprintf(stderr, "oo_hybrid: %s does not match the original, not patched\n", patches[i].name);
            return -1;
        }
        if (!write_jump(at, patches[i].impl)) return -1;
        count++;
    }
    return count;
}

/*
 * The counts so far, as text: calls from the original into each patched
 * function (name=N), and the OO_COVER() marks the C code passed
 * (cover.name=N, sorted by name).
 */
__declspec(dllexport) void __cdecl oo_hybrid_stats(char *buf, int len)
{
    int i, j, used = 0, order[COVER_MAX];
    if (len <= 0) return;
    buf[0] = 0;
    for (i = 0; i < P_COUNT && used < len; ++i)
        used += _snprintf_s(buf + used, (size_t)(len - used), _TRUNCATE, "%s%s=%ld", i ? " " : "", patches[i].name,
                            g_calls[i]);
    AcquireSRWLockShared(&g_cover_lock);
    for (i = 0; i < g_cover_count; ++i) { /* insertion sort by name */
        for (j = i; j > 0 && strcmp(g_cover[order[j - 1]].name, g_cover[i].name) > 0; --j) order[j] = order[j - 1];
        order[j] = i;
    }
    for (i = 0; i < g_cover_count && used < len; ++i)
        used += _snprintf_s(buf + used, (size_t)(len - used), _TRUNCATE, " cover.%s=%ld", g_cover[order[i]].name,
                            g_cover[order[i]].n);
    if (g_cover_lost && used < len) /* the table was too small: some marks are missing */
        _snprintf_s(buf + used, (size_t)(len - used), _TRUNCATE, " cover_lost=%ld", g_cover_lost);
    ReleaseSRWLockShared(&g_cover_lock);
}
