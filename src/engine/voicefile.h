/*
 * voicefile.h - reading a voice file into a voice header, and a language's
 * .tts and .exc files into its language data. Decompiled from A3s.dll 3.06.
 *
 * The files are mapped into memory and read in place: the header and the
 * language data point into them. A file is a directory of chunks, 12 bytes
 * each (a tag, an offset and a size; docs/formats.md), and a list of tags
 * says which chunks it must have. Little-endian data is assumed, as
 * everywhere else.
 */
#ifndef OO_ENGINE_VOICEFILE_H
#define OO_ENGINE_VOICEFILE_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A chunk tag: its four characters as one little-endian word. */
#define OO_TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

/* The header .vcx, .tts and .exc files start with (0x7C bytes). */
typedef struct oo_file_header {
    uint32_t size;            /* +0x00  the file's size */
    uint16_t format[16];      /* +0x04  "OrpheusUnit", "Orpheus" or "OrpheusExns" */
    uint16_t code[8];         /* +0x24  the language, e.g. "00001" */
    uint16_t description[32]; /* +0x34 */
    uint16_t version[2];      /* +0x74  the engine's, 3, then the file's own major part */
    uint32_t f78;             /* +0x78  and its minor part (docs/formats.md) */
} oo_file_header;

/* A character table of a .tts file (12 bytes on x86): 6-byte entries. */
typedef struct oo_char_table {
    uint16_t f00;           /* +0x0  the chunk's first word */
    uint16_t f02;           /* +0x2  0 once read */
    uint32_t count;         /* +0x4 */
    const uint8_t *entries; /* +0x8 */
} oo_char_table;

/* What a language's .tts file and its user's .exc file give (0x34C bytes
 * on x86; the voice list's entries point at one). The text half reads it;
 * the channel's text side keeps a pointer to chars[0] (700 bytes in). */
typedef struct oo_language_data {
    oo_file_header header;  /* +0x000  the .tts file's */
    oo_rule_table rules[9]; /* +0x07C  STAN STGR STTP STSY STPP STPR STBN STAC, then the .exc file's */
    oo_char_table chars[12]; /* +0x2BC  DFTX DFPH DFPR DFGR; the rest stay empty */
} oo_language_data;

enum { OO_RULES_EXC = 8 }; /* rules[8]: the .exc file's table */

/* The language data's character tables: what the channel keeps for its
 * text side as "language data + 700" (chars is 700 bytes in on x86). */
static inline void *oo_language_chars(void *lang) { return ((oo_language_data *)lang)->chars; }

/* Make a voice header: its defaults (oo_voice_header_defaults), then all of
 * it cleared (oo_voice_header_reset). Returns h. (0x234235A0) */
oo_voice_header *oo_voice_header_init(oo_voice_header *h);

/* The VOHI part's defaults: the name "Noname", today's date (from the
 * clock, src/platform.h), 11025 Hz, encoding 1 and so on. Returns h.
 * (0x23422D60) */
oo_voice_header *oo_voice_header_defaults(oo_voice_header *h);

/* All of it cleared, with the scales at 1000 (per mille). (0x23422EC0) */
void oo_voice_header_reset(oo_voice_header *h);

/* Read a voice from the start of its unit in a voice file: a chunk count,
 * then the directory, the offsets from the unit's start. 0 when the unit
 * lacks a chunk the voice needs, has more than 200 or none, or one of
 * several checks fails (sizes, the encoding, the checksum, which a CSUM
 * chunk must give unless `no_checksum`, and then must not be there).
 * (0x234238F0) */
uint8_t oo_voice_header_parse(oo_voice_header *h, const uint8_t *unit, uint8_t no_checksum);

/* 1 when a directory of `count` entries has every tag of a list that ends
 * in 0; PCMW always counts as there. (0x23422FD0, __cdecl) */
uint8_t oo_chunks_have(const uint8_t *dir, uint32_t count, const uint32_t *tags);

/* Set up an index from its record in a file, the offsets counted from
 * `base`; with no record, an empty one. (0x234235C0, __cdecl) */
void oo_rule_table_setup(const uint8_t *src, oo_rule_table *t, const uint8_t *base);

/* The VOHI part's checksum. (0x234223D0, __cdecl) */
int32_t oo_checksum(const uint8_t *data, uint32_t n);

/* 1 when a file's header is there (size not 0), has the format name and
 * version 3. (0x23425550, __cdecl) */
uint8_t oo_file_header_check(const oo_file_header *h, const uint16_t *format);

/* Read a language's .tts file and its .exc file (either may be NULL): 0
 * when the .tts file is not there, not an Orpheus file, or lacks a chunk.
 * Chunks that do not fit in the file are left out. (0x23425660, __cdecl) */
uint8_t oo_language_data_parse(oo_language_data *d, const uint8_t *tts, const uint8_t *exc);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_VOICEFILE_H */
