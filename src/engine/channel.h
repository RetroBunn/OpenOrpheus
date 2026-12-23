/*
 * channel.h - one speech channel (the original's 0x3830-byte channel object).
 *
 * PARTIAL. Only the fields decompiled code uses so far are named; the rest
 * is padding (`unkXXXX`) at the original offsets, because in the hybrid
 * build these objects are shared with original code. hybrid/hybrid.c checks
 * every named offset. Fields and the objects they point to get filled in as
 * more of the engine is decompiled. Names marked (?) are guesses.
 */
#ifndef OO_ENGINE_CHANNEL_H
#define OO_ENGINE_CHANNEL_H

#include <stdint.h>

#include "audio/g722.h"
#include "audio/resample.h"
#include "audio/tone.h"
#include "common/abi.h"
#include "common/buffer.h"
#include "engine/sfx.h"
#include "synth/smooth.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OO_OUT_CAPACITY 2758 /* samples in the output buffer (0x158C bytes) */
#define OO_MAX_MARKS 100     /* audio control events per output buffer */

/* Audio control event as the client callback receives it (the SDK's AUCTL). */
typedef struct oo_mark {
    int32_t pos;   /* sample position in the buffer */
    int32_t type;  /* 2 = index mark, 1 = volume */
    int32_t value;
} oo_mark;

/* The same event in the layout the internal audio device receives. */
typedef struct oo_device_mark {
    int32_t type;
    int32_t value;
    int32_t pos;
    int32_t unk0c;
} oo_device_mark;

/* An event waiting to be attached to the next block. */
typedef struct oo_pending_mark {
    int32_t type;
    int32_t value;
    int32_t unk08;
    int32_t unk0c;
} oo_pending_mark;

/* Client audio callback (audio method 1). Returns 0 when it took the buffer. */
typedef uint32_t(OO_STDCALL *oo_audio_fn)(uint32_t channel, int16_t *pcm, uint32_t n, oo_mark *marks,
                                          uint32_t nmarks);

/* Objects the channel points to: partial, first fields used so far only. */

/* A symbol of the text half (20 bytes): a character of the text, which
 * the stages turn into words, phonemes and prosodic marks (?). Each text
 * object keeps an array of them. */
typedef struct oo_sym {
    uint16_t code;   /* +0x00  0xE7FF in the boundary that starts an array */
    uint16_t code2;  /* +0x02 */
    uint16_t flags;  /* +0x04  the character's class flags (docs/formats.md, DFTX): 0x0200 blank */
    uint16_t f06;    /* +0x06 */
    uint32_t voice_key; /* +0x08  the voice it was read with (oo_symbol.voice_key) */
    uint16_t f0C;    /* +0x0C */
    uint16_t f0E;    /* +0x0E */
    uint16_t f10;    /* +0x10 */
    uint16_t f12;    /* +0x12  32 at first */
} oo_sym;

/* In f0E, OpenOrpheus's own and never in the exact mode: the newline
 * TTSSpeakAppend ends a text with (oo_text_queue_append). The parameters'
 * masks (oo_param_mask) and the rules leave this bit alone. */
#define OO_SYM_TEXT_END 0x2000

/* ISYMBOL, the base of the text classes TEXTS, GRAMMAR, PHONEME and
 * PROSODY, which differ in their virtual methods and their set-up
 * (src/text/symbols.h). 0x60 bytes on x86; a PROSODY object stops at
 * f58 (0x58 bytes). */
typedef struct oo_symbol {
    const void *vtable;       /* +0x00  the class: oo_global_vtable() of it */
    struct oo_voice_header **header; /* +0x04  where the channel keeps the text side's voice header, */
    void **lang;              /* +0x08  its language data, */
    int32_t *voice;           /* +0x0C  its voice's entry */
    void **lang700;           /* +0x10  and its language data + 700 */
    oo_buffer *buf14;         /* +0x14  room for the symbols */
    oo_buffer *buf18;         /* +0x18  8 bytes each */
    oo_sym *syms;             /* +0x1C  buf14's data */
    void *data18;             /* +0x20  buf18's data */
    oo_list *list;            /* +0x24  TEXTS: 10 entries of 8 bytes, 100 more at a time */
    int32_t *params;          /* +0x28  TEXTS: its copy of the channel's 20 parameters */
    struct oo_channel_aux *aux; /* +0x2C  TEXTS: the channel's parameters */
    const struct oo_rule_table *rules; /* +0x30  the rule table being run; its first index gives the character classes */
    oo_sym *cur;              /* +0x34  where the symbols are read */
    oo_sym *end;              /* +0x38  where they are written */
    int32_t reserved;         /* +0x3C  room asked for since the reset (oo_symbol_room); the last stage's output count */
    int32_t pending;          /* +0x40  symbols written */
    uint16_t letter;          /* +0x44  a letter the class tests compare with; 45 ('-') at first */
    uint16_t acc_flags;       /* +0x46  PHONEME: the flags (f0E) of symbols taken from TEXTS, ORed */
    uint16_t acc_count;       /* +0x48  PHONEME: their counts (f10), added up */
    uint16_t space;           /* +0x4A  32 (' ') */
    uint32_t voice_key;       /* +0x4C  the first word of its voice's entry in the voice list */
    uint16_t held_count;      /* +0x50  TEXTS: parameter changes held for the next symbol (its f10), */
    uint16_t held_flags;      /* +0x52  and their flags (its f0E) */
    int32_t kind;             /* +0x54  0 TEXTS, 1 PHONEME, 2 PROSODY, 3 GRAMMAR */
    oo_sym *f58;              /* +0x58  not in PROSODY */
    oo_sym *f5C;              /* +0x5C  not in PROSODY */
} oo_symbol;

/* The text processing stages (channel +0x34, and another at +0x4C). */
typedef struct oo_text_queue {
    int32_t pending; /* +0x00  text waiting to be processed (?) */
    uint8_t f04;     /* +0x04 */
    uint8_t unk05[3];
    /* +0x08: TEXTS 0-3, GRAMMAR 4, 5 and 11, PHONEME 6-8 and 10, PROSODY 9 and 12 */
    oo_symbol *stage[13];
} oo_text_queue;

/* The text the client sent (channel +0x30): a TEXTS object. */
typedef oo_symbol oo_text_input;

/* Units on their way to the synthesiser (channel +0x48): a list. */
typedef oo_list oo_unit_queue;

/* One unit in a voice's unit table (36 bytes; the file's ANLY chunk). */
typedef struct oo_unit_record {
    int16_t peak;       /* +0x00  (?) its level: a position's level comes from its loudest unit */
    int16_t params[15]; /* +0x02  (?) the unit's analysis: formants and more (see unit_params) */
    uint16_t start;  /* +0x20  position in its segment: the sum of the lengths before it */
    uint16_t length; /* +0x22  samples, at the voice's rate: one pitch period */
} oo_unit_record;

/* One entry of the voice's segment table (56 bytes). */
typedef struct oo_segment {
    uint16_t code;       /* +0x00  (?) its phoneme: 32 a space, as the original's blank segment's */
    uint8_t unk02[0x04 - 0x02];
    uint16_t params[12]; /* +0x04  what a position takes at +0x88 (its join and kind) */
    uint16_t w1C;      /* +0x1C  (?) a duration: over the position's w06, the seek's time scale */
    uint16_t duration; /* +0x1E  (?) its own duration: a position's is taken as a percentage of it */
    uint8_t unk20[0x2C - 0x20];
    int32_t unit;       /* +0x2C  its first unit in the voice's unit table */
    int32_t link;       /* +0x30  its first unit's first sample in the recordings (the samples of
                         * all the units before it); -1 when it has no units, and then the
                         * neighbouring position cannot lend it units */
    int16_t unit_count; /* +0x34  its units */
    uint8_t unk36[0x38 - 0x36];
} oo_segment;

/* One unit's record for the formant tracks (132 bytes, in SPKR's third
 * list): how each of the 13 tracks moves into and out of the unit. Where
 * two units meet, the one with the higher rank decides the value at the
 * boundary (its base plus its percent of the other's target) and how long
 * the move takes (src/synth/formant.c, oo_tracks_plan). */
typedef struct oo_track_rec {
    int16_t rank;         /* +0x00 */
    int16_t target[13];   /* +0x02  the value each track heads for in this unit */
    int16_t base[13];     /* +0x1C */
    int16_t percent[13];  /* +0x36  of the other unit's target, at a boundary this unit decides */
    int16_t own_ms[13];   /* +0x50  the unit's own moves, when it decides them */
    int16_t other_ms[13]; /* +0x6A  a neighbour's move, when this unit decides it */
} oo_track_rec;

/* Cache of decoded units (synth +0x11730), a ring of `count` entries. */
typedef struct oo_unit_cache_entry {
    int32_t unit;  /* -1 when empty (?) */
    uint32_t size; /* bytes */
    void *data;    /* room for max_size bytes */
} oo_unit_cache_entry;

typedef struct oo_unit_cache {
    oo_unit_cache_entry *entries;
    uint32_t count;
    uint32_t max_size; /* bytes per entry */
    uint32_t next;     /* the entry the next unit replaces */
} oo_unit_cache;

/* A voice source entry for the formant synthesiser (12 bytes in the
 * original): a glottal pulse. */
typedef struct oo_source {
    int16_t len;          /* +0  samples in pulse[] */
    int16_t w1;           /* +2  (?) at least 1000 is used */
    int16_t w2;           /* +4  (?) */
    int16_t end;          /* +6  where the pulse is cut, if more than 5 */
    const int16_t *pulse; /* +8  set when the voice is loaded */
} oo_source;

/* An index in a voice or language file, set up from a record of six words
 * (oo_rule_table_setup): the record's first word, its five offsets as
 * pointers, and three tables found through the first three. Each of those
 * starts with a count n, then n 16-bit keys (?) padded to a whole number
 * of words, then n 32-bit words (?). What reads them is in the text half,
 * not decompiled yet. 64 bytes on x86. */
typedef struct oo_rule_table {
    int32_t f00;               /* +0x00 */
    const uint8_t *part[5];    /* +0x04  NULL for an offset of 0 */
    int32_t count0;            /* +0x18  part[0]'s table */
    const uint8_t *keys0;      /* +0x1C */
    const uint8_t *words0;     /* +0x20 */
    const uint8_t *after0;     /* +0x24  what follows the words */
    int32_t count1;            /* +0x28  part[1]'s table */
    const uint8_t *keys1;      /* +0x2C */
    const uint8_t *words1;     /* +0x30 */
    int32_t count2;            /* +0x34  part[2]'s table */
    const uint8_t *keys2;      /* +0x38 */
    const uint8_t *words2;     /* +0x3C */
} oo_rule_table;

/* A voice: its voice file's VOHI chunk, copied whole, then what the other
 * chunks of the file give (docs/formats.md). 0x30C bytes on x86. The
 * pointers point into the mapped voice file. */
typedef struct oo_voice_header {
    uint16_t name[32];      /* +0x000 */
    uint16_t text040[32];   /* +0x040  (?) empty by default */
    uint16_t text080[32];   /* +0x080  (?) "Standard" by default */
    uint16_t text0C0[32];   /* +0x0C0  (?) "Standard" by default */
    uint16_t revision;      /* +0x100  (?) */
    uint16_t day;           /* +0x102 */
    uint16_t month;         /* +0x104 */
    uint16_t year;          /* +0x106 */
    uint16_t gender;        /* +0x108  0 neutral, 1 female, 2 male */
    uint16_t age;           /* +0x10A  (?) 4 = adult */
    uint16_t sample_rate;   /* +0x10C  rate of the recorded units */
    uint16_t encoding;      /* +0x10E  1 PCM, 2 G.722, 3/4 parametric, 5/6 silence */
    uint32_t flags;         /* +0x110  0x10: speaks from units; 0x2: filter them (unit_filter); 0x100: two
                                       positions to a phoneme (TTSGetPros adds the second's length) */
    int32_t pitch;          /* +0x114  default pitch, Hz */
    int32_t f118;           /* +0x118  (?) 50 by default */
    int32_t f11C;           /* +0x11C  (?) 100 by default */
    int32_t f120;           /* +0x120 */
    int32_t uid;            /* +0x124  the language in the high word */
    /* the rest is set from the other chunks */
    uint32_t uhdr_count;    /* +0x128  UHDR entries, 8 bytes each */
    uint32_t segment_count; /* +0x12C  FSPC entries */
    uint32_t unit_count;    /* +0x130  ANLY records */
    int32_t data_size;      /* +0x134  bytes of recorded speech, -1 if not known */
    uint16_t pho_scale[11]; /* +0x138  (?) per mille: WPHO, then NPHO */
    int16_t word_pause;     /* +0x14E  padding in the original; OpenOrpheus's own: ms after each word, from WPAU */
    uint16_t pro_scale[7];  /* +0x150  (?) WPRO, then NPRO */
    uint8_t unk15E[2];
    uint16_t anl_scale[18]; /* +0x160  (?) WANL, then NANL */
    const uint8_t *npho;    /* +0x184 */
    const uint8_t *npro;    /* +0x188 */
    const uint8_t *nanl;    /* +0x18C */
    int32_t weight;         /* +0x190  (?) the W chunks' values added up, each at most 6400 */
    const uint8_t *lcnd;    /* +0x194 */
    const uint8_t *uhdr;    /* +0x198 */
    const oo_segment *segments;  /* +0x19C  FSPC */
    const oo_unit_record *units; /* +0x1A0  the unit table, ANLY */
    const uint8_t *puls;    /* +0x1A4 */
    const uint8_t *spkr;    /* +0x1A8 */
    const uint8_t *data;    /* +0x1AC  the recorded speech (PCMW) */
    void *extra;            /* +0x1B0  (?) allocated with the header and freed with it */
    int32_t unit_header;    /* +0x1B4  bytes before each unit's samples: 17, the 34 samples before it */
    oo_rule_table stva;     /* +0x1B8 */
    oo_rule_table stvp;     /* +0x1F8 */
    oo_rule_table lunt;     /* +0x238 */
    const uint8_t *tpit;    /* +0x278 */
    const uint8_t *tstr;    /* +0x27C */
    const uint8_t *tton;    /* +0x280 */
    uint8_t unk284[8];
    const uint8_t *tdur;    /* +0x28C */
    int16_t source_count;   /* +0x290  entries in sources[] */
    uint8_t unk292[2];
    oo_source sources[8];   /* +0x294  from PULS, for the formant synthesiser, by unit_params[14] */
    int16_t spkr_count0;    /* +0x2F4  SPKR: a count and its words, */
    const int16_t *spkr0;   /* +0x2F8 */
    int16_t spkr_count1;    /* +0x2FC  a count and three words each, */
    const int16_t *spkr1;   /* +0x300 */
    int16_t spkr_count2;    /* +0x304  and a count and what follows: */
    const oo_track_rec *spkr2; /* +0x308  the tracks' records; spkr1's first word picks a unit's */
} oo_voice_header;

/* One position of the utterance in the synthesiser (0xCC bytes): the
 * records at synth +0x12E04, one per entry of the per-position event
 * arrays. The synthesiser's cursor points at the current one. */
typedef struct oo_position {
    uint16_t f00;        /* +0x00 */
    uint16_t code;       /* +0x02  (?) its phoneme; 32 a space (TTSGetPros looks), 0xE7FF a boundary */
    uint16_t flags;      /* +0x04  its symbol's class flags: 0xC000 for no phoneme, 0x8000 alone a pause */
    uint16_t w06;        /* +0x06  (?) a duration: the segment's w1C over it is the seek's time scale */
    uint16_t ratio_num;  /* +0x08  (?) time ratio, numerator */
    uint16_t stress;     /* +0x0A  its word's stress mark (oo_synth_part) */
    uint16_t tone;       /* +0x0C  its word's tone */
    uint16_t place;      /* +0x0E  (?) 1, 2 or 3: a first half is never 3, a second never 1 */
    uint16_t word_f08;   /* +0x10  its word's f08 and f04 */
    uint16_t word_f04;   /* +0x12 */
    uint8_t unk14[0x16 - 0x14];
    uint16_t pitch;      /* +0x16  the target pitch, Hz (TTSGetPros gives it, the SDK says) */
    uint16_t ratio_den;  /* +0x18  (?) time ratio, denominator; the duration, ms (TTSGetPros gives it) */
    uint8_t unk1A[0x1E - 0x1A];
    uint16_t place2;     /* +0x1E  (?) a pause sets it with place */
    uint8_t unk20[0x28 - 0x20];
    int32_t parts;       /* +0x28  (?) entries in each half of part[], up to 10 */
    int32_t part[20];    /* +0x2C  (?) two lists of up to ten: part[0..9], and from +0x54 part[10..19],
                                   the parts' lengths, which add up to the duration */
    void *mem7C;         /* +0x7C  (?) freed when an utterance ends (oo_synth_clear_positions) */
    int32_t f80;         /* +0x80  the index marks and balance changes given positions with it */
    int32_t sfx_pending; /* +0x84  sound effects waiting to play */
    uint16_t join;       /* +0x88  (?) a percentage: 100 and 0 decide the kind of join */
    uint16_t w8A;        /* +0x8A  100 at first */
    uint16_t w8C;        /* +0x8C */
    uint16_t w8E;        /* +0x8E */
    uint16_t w90;        /* +0x90 */
    uint16_t w92;        /* +0x92 */
    uint16_t w94;        /* +0x94 */
    uint16_t w96;        /* +0x96 */
    uint16_t w98;        /* +0x98 */
    uint16_t w9A;        /* +0x9A */
    uint16_t kind;       /* +0x9C  (?) kinds 1, 2, 6 and 7 keep their level */
    uint8_t unk9E[0xA0 - 0x9E];
    uint32_t segment;    /* +0xA0  (?) this position's entry in the voice's segment table */
    int32_t unit;        /* +0xA4  (?) this position's first unit in the voice's unit table */
    int32_t first_sample; /* +0xA8  (?) where that unit starts in the recordings, in samples */
    int32_t cost_target; /* +0xAC  the unit search's costs for the candidate chosen here (src/synth/select.c): */
    int32_t cost_before; /* +0xB0  against this position, against the two before, */
    int32_t cost_after;  /* +0xB4  against the two after, */
    int32_t cost_join;   /* +0xB8  and of its join with the candidate before */
    int32_t unit_count;  /* +0xBC  (?) units at this position; 0 for none */
    int32_t seek_ms;     /* +0xC0  (?) where its seek ends, ms (seek_end) */
    int32_t level;       /* +0xC4  peak level for units here (oo_units_level) */
    int32_t start;       /* +0xC8  (?) when the position starts, in the time_b scale */
} oo_position;

/* The intonation contour (synth +0x61B44 points at one): a start value and
 * time, then up to five points reached after each duration (ms). */
typedef struct oo_contour {
    int32_t kind;      /* +0x00  the tone or stress record's third word; -1 at first */
    int32_t level;     /* +0x04  where it starts: 0 low, 1 middle, 2 high; 1 at first */
    int32_t end_level; /* +0x08  where it ends; 1 at first */
    int32_t value0;    /* +0x0C */
    int32_t time0;     /* +0x10  ms before the first point */
    uint8_t no_clamp;  /* +0x14  set: the pitch may leave its range */
    uint8_t unk15[3];
    int32_t count;     /* +0x18  points */
    int32_t value[5];  /* +0x1C */
    int32_t dur[5];    /* +0x30  ms from the previous point; below 1 counts as 1 */
} oo_contour;

/* The natural voices' unit search (12 bytes, at synth +0xBF44): the ends
 * of the paths found so far, as a list of links in the engine's tree
 * (src/synth/select.h), the list before the last position while it is
 * added, and the tree's root. */
typedef struct oo_search {
    int32_t ends; /* +0x0 */
    int32_t prev; /* +0x4 */
    int32_t root; /* +0x8 */
} oo_search;

/* The speaker's pitch range (what synth +0x277C points at). */
/* A tune's pitch record (TPIT, 8 bytes): what the pitch's info points at. */
typedef struct oo_pitch_info {
    int16_t fall_long;  /* +0x00  (?) cents the pitch falls over an utterance longer than 5 s */
    int16_t fall_short; /* +0x02  (?) the same per 1500 ms more of a shorter one */
    int16_t range;      /* +0x04  (?) cents */
    int16_t final;      /* +0x06  the last word's point, cents */
} oo_pitch_info;

/* Pitch state (synth +0x277C): a table of 2^(c/1200) and the last range. */
typedef struct oo_pitch {
    const oo_pitch_info *info; /* +0x00 */
    int32_t ratio[1200];       /* +0x04  percent for c cents, c = 0..1199 */
    int32_t center;            /* +0x12C4 (?) half of it is taken off the middle */
    int32_t high;              /* +0x12C8 */
    int32_t mid;               /* +0x12CC */
    int32_t low;               /* +0x12D0 */
    int32_t up;                /* +0x12D4 */
    int32_t down;              /* +0x12D8 */
    int32_t declination;       /* +0x12DC (?) cents per 1000 steps of time_left */
    int32_t contour_value;     /* +0x12E0 the contour's value last read */
    int32_t question;          /* +0x12E4 (?) 3 none yet; 2 the text marked one (q or Q), 1 '?', 0 '.' or '!' */
    int32_t ending;            /* +0x12E8 (?) how the utterance ends: 0 '.' or ':', 1 '?', 2 '!', 3 otherwise,
                                          4 a marked question, 5 a newline */
    int32_t tune;              /* +0x12EC (?) the ending as the contour takes it: 5 as 3, 4 as 0 */
    int32_t prev_ending;       /* +0x12F0 (?) the utterance before's */
} oo_pitch; /* 0x12F4 bytes */

/* The formant voices' parameter tracks (what synth +0x00 points at): 13
 * tracks, each an attack from start to target, then a hold or a release
 * to its final value; their values are the first 13 parameter words. */
typedef struct oo_tracks {
    int32_t prev;          /* +0x00  the units before, at and after the cursor: -1 for none */
    int32_t cur;           /* +0x04 */
    int32_t next;          /* +0x08 */
    int32_t end;           /* +0x0C  the current unit's duration, us: when it ends in the time_c scale */
    int32_t next_end;      /* +0x10  the next unit's; 20000 at first and with none */
    const oo_track_rec *rec[3]; /* +0x14  their records; the original's default (0x23451338) for none */
    int32_t after[13];     /* +0x20  what follows the attack: 0 attack, 1 release, 2 hold */
    int32_t state[13];     /* +0x54  1 attack, 2 release, 3 hold */
    int16_t attack_ms[15]; /* +0x88 */
    int16_t hold_ms[15];   /* +0xA6 */
    int16_t release_ms[15]; /* +0xC4 */
    int16_t start[15];     /* +0xE2 */
    int16_t target[15];    /* +0x100 */
    int16_t final[15];     /* +0x11E */
    int16_t out[15];       /* +0x13C  the parameter words; [13] becomes the pitch */
} oo_tracks;

/* Voice settings applied to every block's parameters (synth +0x61B0C). */
typedef struct oo_shape {
    int32_t pitch;           /* +0x00  the voice's base pitch: parameter 1 on a voice change */
    int32_t prosody_scale;   /* +0x04  parameter 17 on a voice change */
    int16_t f08;             /* +0x08  (?) TTSGetVoices reports it */
    uint8_t unk0A[2];
    int16_t f0C;             /* +0x0C  (?) TTSGetVoices reports it */
    uint8_t unk0E[2];
    int16_t shift;  /* +0x10  (?) percent taken off parameters 0 to 3 */
    uint8_t unk12[2];
    int32_t level;  /* +0x14  (?) percent applied to parameter 12 */
    int16_t source; /* +0x18  becomes parameter 14: the voice's source entry */
    uint8_t unk1A[2];
} oo_shape;

/* Words of the current unit's parameters (synth unit_params[]). */
#define OO_UP_JOIN 12  /* (?) a percentage: above 95 and 0 decide the kind of join */
#define OO_UP_PITCH 13 /* replaced by the pitch in Hz: a block is one pitch period */

#define OO_SYNTH_POSITIONS 1004 /* entries in the per-position event arrays */

/* A unit of a word (16 bytes). */
typedef struct oo_part_unit {
    int32_t unit;     /* +0x00  in the voice's SPKR, -1 for none */
    int32_t duration; /* +0x04  ms */
    int32_t f08;      /* +0x08  0 */
    int32_t place;    /* +0x0C  (?) 1 to 3, by the phonemes around its own */
} oo_part_unit;

/* A word on its way into positions (synth +0x2774 and +0x2778: the word
 * being read and the one before, swapped for each word; 0x84 bytes): its
 * phonemes, their units with their durations (src/synth/words.c), and its
 * intonation contour, which goes to the synthesiser's contours. */
typedef struct oo_synth_part {
    int32_t stress;      /* +0x00  (?) its stress mark: 1, 2, 3 for '1', '2', '3', 4 for 'A', else 0 */
    int32_t f04;         /* +0x04  (?) where it is in its phrase, 1 to 4; 1 at first */
    int32_t f08;         /* +0x08  (?) the same by what follows it, 1 to 4; 1 at first */
    int32_t phonemes;    /* +0x0C  entries in the three lists below */
    oo_buffer *buf10;    /* +0x10 */
    int16_t *ph_flags;   /* +0x14  each phoneme's class flags; 20 of 0x8000 at first */
    oo_buffer *buf18;    /* +0x18 */
    int16_t *ph_ms;      /* +0x1C  each phoneme's duration, ms */
    oo_buffer *buf20;    /* +0x20 */
    int32_t *ph_units;   /* +0x24  each phoneme's number of units */
    int32_t units;       /* +0x28  entries in unit[] */
    int32_t duration;    /* +0x2C  ms: its units' added up */
    int32_t f30;         /* +0x30 */
    oo_buffer *buf34;    /* +0x34 */
    oo_part_unit *unit;  /* +0x38  the units, in buf34 */
    int32_t tone;        /* +0x3C  (?) the low four bits of its first phoneme flagged 0x800 */
    oo_contour contour;  /* +0x40 */
} oo_synth_part;

/* (?) A short history of `count` items (synth +0xBFA4 and +0xBFA8: 3 ints,
 * +0xBFAC: 3 sets of the 15 unit parameters), used by block modes 2 to 7. */
typedef struct oo_history {
    void *data;    /* +0x0 */
    int32_t count; /* +0x4 */
    void *p8;      /* +0x8  (?) where the next goes */
    void *pC;      /* +0xC  (?) */
} oo_history;

/* (?) 504 records of 20 bytes at synth +0x14; TTSPTS makes an array of
 * them too. */
typedef struct oo_synth_slot {
    int16_t w0;  /* +0x00  32 at first */
    int16_t w2;  /* +0x02  32 at first */
    int16_t w4;  /* +0x04  512 at first */
    int16_t w6;  /* +0x06  not set by the constructor */
    int32_t f8;  /* +0x08 */
    int16_t wC;  /* +0x0C */
    int16_t wE;  /* +0x0E */
    int16_t w10; /* +0x10 */
    int16_t w12; /* +0x12 */
} oo_synth_slot;

/* An entry of the decoder's table1. */
typedef struct oo_dec_entry {
    double d;      /* +0x00  the ring's weighted average, as last worked out */
    int16_t count; /* +0x08  its arrays' length (odd); they are only freed when this is above 0 */
    int16_t w0A;   /* +0x0A */
    double *a;     /* +0x0C  1.0 each at first */
    double *b;     /* +0x10  0.0 each at first, then the decoder's value for it */
    uint8_t unk14[4];
} oo_dec_entry;    /* 0x18 bytes */

/* (?) A part of the decoder (at +0xAB0, and what its store points to). */
typedef struct oo_dec_aux {
    int32_t n;    /* +0x00 */
    uint8_t unk04[4];
    double x;     /* +0x08 */
    void *a;      /* +0x10 */
    void *b;      /* +0x14 */
    void *c;      /* +0x18 */
    uint8_t unk1C[4];
} oo_dec_aux;

/* (?) Another part of the decoder (at +0x890). */
typedef struct oo_dec_store {
    uint8_t unk000[0x200];
    double d200;     /* +0x200 */
    int32_t f208;    /* +0x208 */
    int16_t w20C;    /* +0x20C  16 at first */
    uint8_t unk20E[2];
    oo_dec_aux *aux; /* +0x210 */
    int16_t w214;    /* +0x214  16 at first */
    uint8_t unk216[2];
    void *mem218;    /* +0x218 */
    uint8_t unk21C[4];
} oo_dec_store;

/* The unit decoder (synth +0x11738, 0xB08 bytes; 0x23408CE0 decodes the
 * parametric encodings with it). Its G.722 state is at +0x47C. */
typedef struct oo_decoder {
    int16_t count2;      /* +0x000  entries in table2 */
    uint8_t unk002[2];
    int32_t f004;        /* +0x004  the output rate */
    double d008;         /* +0x008 */
    double d010;         /* +0x010 */
    oo_g722_enc enc;     /* +0x018 */
    oo_g722 g722;        /* +0x47C  the G.722 decoder's state */
    oo_dec_store store;  /* +0x890 */
    oo_dec_aux aux;      /* +0xAB0 */
    int16_t count1;      /* +0xAD0  entries in table1 */
    int16_t fAD2;        /* +0xAD2 */
    int16_t fAD4;        /* +0xAD4 */
    uint8_t unkAD6[2];
    double *memAD8;      /* +0xAD8  count1 values spread evenly over (0, 0.499) */
    double *memADC;      /* +0xADC  the same */
    int16_t fAE0;        /* +0xAE0 */
    uint8_t unkAE2[2];
    oo_dec_entry **table1; /* +0xAE4 */
    void **table2;       /* +0xAE8  count2 frames of 0x200 bytes, a ring */
    int16_t wAEC;        /* +0xAEC */
    int16_t wAEE;        /* +0xAEE */
    void *memAF0;        /* +0xAF0 */
    uint8_t unkAF4[4];
    double dAF8;         /* +0xAF8 */
    double *memB00;      /* +0xB00  count1 values spread evenly over (0, 0.499) */
    void *frame;         /* +0xB04  the current frame of table2 */
} oo_decoder;

/* A compact voice's utterance, as its preparation leaves it for its blocks
 * (src/synth/hmm.c, OpenOrpheus's own): each position's first frame, its
 * frames and its duration by rule (microseconds), and each frame's values
 * (the mel-cepstrum, then the aperiodicity bands and voicing), each in its
 * static's fraction bits (src/synth/hmm.h). */
typedef struct oo_compact_utterance {
    const struct oo_voice_header *voice; /* the voice it was made for; NULL: to be made */
    int32_t positions;                   /* entries in first[], count[] and dur_us[] */
    int32_t *first, *count, *dur_us;
    int32_t positions_size;              /* allocated */
    int16_t *frames;
    int32_t frames_size;                 /* values allocated */
} oo_compact_utterance;

/* A compact voice's state (src/synth/compact.c): the responses still
 * ringing from the blocks before, from the next block's first sample, the
 * noise's seed, what is left to hand out of the period last made, and the
 * utterance. */
#define OO_COMPACT_RESPONSE 512
#define OO_COMPACT_MAX_HELD 2048
typedef struct oo_compact_state {
    int32_t acc[OO_COMPACT_RESPONSE];
    uint32_t seed;
    int16_t held[OO_COMPACT_MAX_HELD]; /* the rest of the period being handed out, */
    int32_t held_count, held_at;       /* how much, and from where */
    oo_compact_utterance utt;
} oo_compact_state;

typedef struct oo_synth {
    oo_tracks *tracks;   /* +0x00  the formant voices' parameter tracks */
    int32_t phonemes;    /* +0x04  the utterance's phonemes read so far */
    int32_t words;       /* +0x08  its words read so far */
    oo_list *changes;    /* +0x0C  parameter changes (kind, value) queued with the text */
    struct oo_channel_aux *aux; /* +0x10  the channel's parameter block */
    oo_synth_slot slots[504]; /* +0x14 */
    oo_synth_part *parts[2]; /* +0x2774 */
    oo_pitch pitch;      /* +0x277C */
    oo_contour contours[500]; /* +0x3A70 */
    uint8_t lengthen;    /* +0xBF40  the duration rules' phrase-end lengthening, from unit to unit */
    uint8_t unk0BF41[0xBF44 - 0xBF41];
    oo_search search;    /* +0xBF44  the unit search (src/synth/select.c) */
    int32_t unit_index;  /* +0xBF50  unit within the current position, 0 for its first */
    int32_t unit_a;      /* +0xBF54  the two units whose parameters are blended */
    int32_t unit_b;      /* +0xBF58 */
    uint16_t weight_a;   /* +0xBF5C  percent */
    uint16_t weight_b;   /* +0xBF5E */
    int32_t unit_state;  /* +0xBF60  0 start, 1 step, 2 hold, 3/4 seek, 6 by time, 5 and others: step */
    int32_t unit_last;   /* +0xBF64  stepping stops being plain here */
    int32_t unit_pos;    /* +0xBF68  read position in the current unit, samples at the voice's rate */
    int32_t prev_unit;   /* +0xBF6C */
    int32_t unit_stop1;  /* +0xBF70  the stretch of the position's units a seek goes through; limits for state 6 */
    int32_t unit_stop2;  /* +0xBF74 */
    int32_t seek_start;  /* +0xBF78  microseconds into the recording: the end of unit_stop1 */
    int32_t seek_until;  /* +0xBF7C  the end of unit_stop2 */
    int32_t seek_span;   /* +0xBF80  microseconds of recording between them */
    int32_t seek_t0;     /* +0xBF84  time_b where the seek starts */
    int32_t seek_t1;     /* +0xBF88  and where it ends */
    int32_t seek_dt;     /* +0xBF8C  the time it has: seek_t1 - seek_t0 */
    int32_t seek_rate;   /* +0xBF90  Q14: recording over time */
    int32_t seek_scale;  /* +0xBF94  Q14: the segment's w1C over the position's w06; 0x4000 at first */
    uint8_t by_time;     /* +0xBF98  set: the position's units go by time (unit_state 6) */
    uint8_t no_units;    /* +0xBF99  (?) set: fetch nothing */
    uint8_t fBF9A;       /* +0xBF9A */
    uint8_t seg_after_space; /* +0xBF9B  the segment before the position's is a space; 1 at first */
    uint8_t pos_after_space; /* +0xBF9C  the position before is a space; 1 at first */
    uint8_t first_half;  /* +0xBF9D  voices with flag 0x100: the next is a phoneme's first half; 1 at first */
    uint8_t unk0BF9E[2];
    int32_t level;       /* +0xBFA0  peak level that a block of units is scaled to */
    oo_history *hist[3]; /* +0xBFA4 */
    oo_decimator *unit_decim;     /* +0xBFB0  the voice's rate to the output rate */
    oo_interpolator *unit_interp; /* +0xBFB4 */
    int16_t unit_buf[11168];      /* +0xBFB8  the units for one block, at the voice's rate */
    int32_t f116F8;               /* +0x116F8 */
    uint8_t first_block;          /* +0x116FC  the utterance's first block (formant voices) */
    uint8_t last_block;           /* +0x116FD  its last */
    uint8_t unk116FE[2];
    int32_t overrun;              /* +0x11700  (?) the units' time past their ends, added up */
    int32_t period_us;            /* +0x11704  the pitch period in microseconds */
    int32_t f11708;               /* +0x11708 */
    int32_t marks;                /* +0x1170C  index marks and balance changes given positions */
    struct oo_sfx_source *sfx;    /* +0x11710  the channel's sound effects */
    int32_t sfx_queued;           /* +0x11714  silences and sounds queued for the next pause position */
    int32_t phon;                 /* +0x11718  the slots read: the phoneme being read, */
    int32_t phon_prev;            /* +0x1171C  the one before */
    int32_t phon_next;            /* +0x11720  and after, */
    int32_t word;                 /* +0x11724  the first of the word being read, */
    int32_t word_prev;            /* +0x11728  of the word before */
    int32_t word_next;            /* +0x1172C  and after (a slot flagged 0x5000 or a boundary) */
    oo_unit_cache *cache;         /* +0x11730 */
    uint8_t unk11734[4];
    oo_decoder decoder;           /* +0x11738 */
    int16_t overlap[1379]; /* +0x12240  the last block's tail, added to the next block's head */
    uint8_t unk12D06[2];
    int32_t overlap_prev;  /* +0x12D08  samples in overlap[] for this block */
    int32_t overlap_next;  /* +0x12D0C  samples this block keeps back for the next */
    oo_biquad dc_filter;   /* +0x12D10  (?) a zero at 0 Hz */
    oo_biquad unit_filter; /* +0x12D88  run over each block of units when the voice asks */
    int32_t unit_filter_gain; /* +0x12E00  percent, at 0 Hz */
    oo_position positions[OO_SYNTH_POSITIONS]; /* +0x12E04  (cursor is &positions[pos]) */
    int32_t balance[OO_SYNTH_POSITIONS];     /* +0x44E14  Balance parameter at each position */
    uint8_t balance_set[OO_SYNTH_POSITIONS]; /* +0x45DC4  1 where balance changes */
    int32_t mark_value[OO_SYNTH_POSITIONS];  /* +0x461B0  index mark at each position */
    uint8_t mark_set[OO_SYNTH_POSITIONS];    /* +0x47160  1 where there is an index mark */
    oo_position staged[504];                 /* +0x4754C  (?) the next positions, with their arrays */
    int32_t staged_balance[504];             /* +0x606EC */
    uint8_t staged_balance_set[504];         /* +0x60ECC */
    int32_t staged_mark_value[504];          /* +0x610C4 */
    uint8_t staged_mark_set[504];            /* +0x618A4 */
    int32_t rate;        /* +0x61A9C  sample rate */
    int32_t slot_count;  /* +0x61AA0  the utterance's slots, counted down as they are read */
    int32_t pending;     /* +0x61AA4  > 0 while speech remains to synthesise */
    int32_t f61AA8;      /* +0x61AA8  (?) with f61AB0, scales the pitch range */
    int32_t f61AAC;      /* +0x61AAC  0 means nothing to synthesise (?) */
    int32_t f61AB0;      /* +0x61AB0  duration counter, never below 1 (?) */
    uint8_t events;      /* +0x61AB4  a slot had events (oo_synth_slot_events) */
    uint8_t flag61AB5;   /* +0x61AB5  passed to the unit synthesiser when an utterance starts; the voice's flag 4 */
    uint8_t unk61AB6[2];
    oo_position *cursor; /* +0x61AB8  the current position: &positions[pos] */
    int32_t param_values[20]; /* +0x61ABC  where params points */
    oo_shape shape;      /* +0x61B0C */
    int32_t method;      /* +0x61B28  synthesis method: 0 speech units, 1 from analysis, 2 by rule */
    int32_t state61B2C;  /* +0x61B2C  0 in the utterance, 1 a step past its last position, 2 ended */
    int32_t part;        /* +0x61B30  the current unit: its part of the position */
    int32_t next_part;   /* +0x61B34  the next unit's, here or at the next position */
    int32_t pos;         /* +0x61B38  current position in the per-position arrays */
    int32_t next_pos;    /* +0x61B3C */
    int32_t f61B40;      /* +0x61B40  (?) the position's duration, in the time_b scale */
    const oo_contour *contour; /* +0x61B44 */
    int32_t samples_a;   /* +0x61B48  sample counters and their times in microseconds */
    int32_t time_a;      /* +0x61B4C */
    int32_t samples_b;   /* +0x61B50 */
    int32_t time_b;      /* +0x61B54 */
    int32_t time_b_prev; /* +0x61B58 */
    int32_t end_time;    /* +0x61B5C  (?) when the utterance ends, in the time_c scale */
    int32_t samples_c;   /* +0x61B60 */
    int32_t time_c;      /* +0x61B64 */
    int32_t seek_end;    /* +0x61B68 */
    int32_t seek_time;   /* +0x61B6C  (?) microseconds into the recording */
    void *lang_data;     /* +0x61B70  the voice's language data (src/engine/voicedata.h) */
    oo_voice_header *voice; /* +0x61B74 */
    int32_t *voice_slot; /* +0x61B78  where the channel keeps its voice's entry in the voice list */
    int16_t unit_params[15]; /* +0x61B7C  the current unit's 15 parameters, blended (OO_UP_...) */
    uint8_t unk61B9A[2];
    int32_t *params;     /* +0x61B9C  one int per parameter number (docs/api.md) */
    /* OpenOrpheus's own, past the end of the original's object: */
    oo_compact_state compact; /* a compact voice's decoder (src/synth/compact.c) */
    oo_smooth_state smooth;   /* a natural voice's joins, when not the original's (src/synth/smooth.c) */
    struct oo_ending {        /* what a voice still sounds after it stops (src/synth/ending.c) */
        int32_t on;           /* 0: the original's endings */
        int32_t count, at;    /* samples in x[], and the next to go out */
        int16_t x[OO_OUT_CAPACITY];
    } ending;
} oo_synth;
typedef struct oo_ending oo_ending;

/* A parameter's description (16 bytes on x86), as TTSDescParams gives it. */
typedef struct oo_param_desc {
    int32_t kind;   /* +0x0  1 a range, 0 a list, 2 an index mark */
    int32_t min;    /* +0x4 */
    int32_t max;    /* +0x8 */
    uint16_t *name; /* +0xC  64 wide characters */
} oo_param_desc;

/* The channel's parameters (channel +0x24, 0xB9C bytes): their names and
 * descriptions and their values. Its destructor (0x2340D600) only clears
 * two fields. */
typedef struct oo_channel_aux {
    uint16_t names[20][64];   /* +0x000 */
    oo_param_desc descs[20];  /* +0xA00 */
    int32_t fB40;             /* +0xB40 */
    int32_t fB44;             /* +0xB44 */
    uint8_t fB48;             /* +0xB48 */
    uint8_t unkB49[3];
    int32_t params[20];       /* +0xB4C  one per parameter number (docs/api.md) */
} oo_channel_aux;

/* The channel's wave format: a WAVEFORMATEX, with its 2 bytes of padding. */
typedef struct oo_wave_format {
    uint16_t tag;           /* +0x0  1 PCM */
    uint16_t channels;      /* +0x2 */
    uint32_t rate;          /* +0x4 */
    uint32_t bytes_per_sec; /* +0x8 */
    uint16_t align;         /* +0xC */
    uint16_t bits;          /* +0xE */
    uint16_t extra;         /* +0x10 */
    uint8_t unk12[2];
} oo_wave_format;

struct oo_fsynth; /* src/synth/fsynth.h */

typedef struct oo_channel {
    void *text_lang;       /* +0x00  the text objects' voice: its language data */
    void *text_lang700;    /* +0x04  (?) that + 700 bytes */
    oo_voice_header *text_header; /* +0x08  and its header */
    int32_t text_voice;    /* +0x0C  the text objects' entry in the voice list (src/engine/voicedata.h) */
    int32_t synth_voice;   /* +0x10  the synthesiser's */
    oo_sfx_source *sfx;    /* +0x14  sound-effect source */
    oo_sfx_source *sfx18;  /* +0x18  the same object (the constructor stores one pointer in both);
                                     the clears go through this one */
    oo_interpolator *sfx_interp; /* +0x1C  sound effects: 11025 Hz to the output rate */
    oo_decimator *sfx_decim;     /* +0x20 */
    oo_channel_aux *aux;   /* +0x24 */
    oo_buffer *sfx_mem;    /* +0x28  holds sfx_buf */
    int16_t *sfx_buf;      /* +0x2C  sound-effect samples, volume applied */
    oo_text_input *input;  /* +0x30 */
    oo_text_queue *text;   /* +0x34 */
    oo_synth *synth;       /* +0x38 */
    struct oo_fsynth *fsynth; /* +0x3C  the formant synthesiser; every block mode passes it on */
    uint16_t *charset;     /* +0x40  TTSGetCharSet's characters */
    struct oo_voice_info *voice_infos; /* +0x44  TTSGetVoices's records */
    oo_unit_queue *units;  /* +0x48 */
    oo_text_queue *text2;  /* +0x4C  TTSTTP's queue */
    int32_t f50;           /* +0x50  1 once TTSOpen has it in its table; the engine thread clears it
                                     when TTSClose asks (message 0x8014) */
    volatile int32_t mute; /* +0x54  set by TTSMute from another thread */
    void *lock;            /* +0x58  the channel's lock, a semaphore: the API functions wait on it */
    int32_t talking;       /* +0x5C  TTSReadStatus Talking */
    int32_t last_mark;     /* +0x60  TTSReadStatus LastMark */
    int32_t queued_flag;   /* +0x64  when set, TTSReadStatus reports queued_mark */
    int32_t queued_mark;   /* +0x68 */
    int32_t device_status[5]; /* +0x6C  filled by the audio device: [0] flags (bit 4: hold), [2] mark */
    oo_buffer *bufs[6];    /* +0x80  [0] to [2]: TTSTTP's phonemes, grammar and prosody */
    void *buf_data[6];     /* +0x98  (?) their data */
    oo_tone tone;          /* +0xB0  bass and treble filters */
    int32_t volume_scale;  /* +0x1A0  percent, applied with the Volume parameter */
    oo_wave_format wave_format; /* +0x1A4 */
    int32_t audio_method;  /* +0x1B8  0 internal device, 1 callback, 2 external, 128 discard */
    int32_t index;         /* +0x1BC  channel number */
    oo_audio_fn callback;  /* +0x1C0 */
    uint8_t synthesizing;  /* +0x1C4  an utterance is being synthesised */
    uint8_t unk01C5[3];
    int32_t mode;          /* +0x1C8  block generator, see oo_channel_synth_block */
    int32_t active_mode;   /* +0x1CC  the mode that produced the last block */
    int32_t next_mode;     /* +0x1D0  mode after a hand-over (modes 4 and 7) */
    int16_t warmup;        /* +0x1D4  extra blocks run when modes 2 and 5 start */
    int16_t countdown;     /* +0x1D6  blocks left in a hand-over */
    int16_t block[OO_OUT_CAPACITY]; /* +0x1D8  the block being synthesised */
    int32_t block_count;   /* +0x1764 */
    oo_device_mark device_marks[OO_MAX_MARKS]; /* +0x1768 */
    oo_mark marks[OO_MAX_MARKS];               /* +0x1DA8 */
    oo_pending_mark pending_marks[2];          /* +0x2258 */
    int32_t pending_count;                     /* +0x2278 */
    int16_t out[OO_OUT_CAPACITY];              /* +0x227C  output buffer */
    int32_t out_count;     /* +0x3808  samples in out[] */
    uint8_t out_full;      /* +0x380C  emit refused the last block (?) */
    uint8_t unk380D[3];
    int32_t mark_count;    /* +0x3810  events in marks[] / device_marks[] */
    int32_t capacity;      /* +0x3814  block limit: 172 at first, then 1379 */
    uint8_t busy;          /* +0x3818  (?) */
    uint8_t device_hold;   /* +0x3819  (?) device reports a hold: no silence padding */
    uint8_t padded;        /* +0x381A  silence padding was sent */
    uint8_t use_mixer;     /* +0x381B  this channel drives the built-in wave-out mixer */
    int32_t device_state;  /* +0x381C  0 idle, 1 playing, 2 padded */
    uint32_t t_start;      /* +0x3820  tick count when text arrived */
    uint32_t t_first_audio; /* +0x3824 tick count of the first callback */
    uint32_t t_3828;       /* +0x3828  (?) cleared with them when text arrives; nothing reads it */
    uint8_t unk382C[4];
} oo_channel;

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_CHANNEL_H */
