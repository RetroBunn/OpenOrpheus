/*
 * voicefile.c - reading voice files and language files. See voicefile.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "engine/voicefile.h"

#include <stddef.h>
#include <string.h>

#include "common/coverage.h"
#include "common/intops.h"
#include "platform.h"

/* VOHI is copied whole over the fields before uhdr_count, which hold no
 * pointer: the same bytes on every platform. */
_Static_assert(offsetof(oo_voice_header, uhdr_count) == 0x128, "the VOHI part of the voice header");

/* Little-endian words from a file, wherever they lie. */
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static void wcopy_ascii(uint16_t *dst, const char *src)
{
    while ((*dst++ = (uint16_t)(uint8_t)*src++) != 0) {}
}

/* The day, month (1 to 12) and year of a time in seconds since 1970, in
 * UTC, as the runtime's _gmtime64 gives them. */
static void utc_date(int64_t t, int32_t *day, int32_t *month, int32_t *year)
{
    int64_t days = t / 86400, era, doe, yoe, doy, mp;
    if (t % 86400 < 0) days -= 1;
    days += 719468; /* from 0000-03-01 */
    era = (days >= 0 ? days : days - 146096) / 146097;
    doe = days - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    *day = (int32_t)(doy - (153 * mp + 2) / 5 + 1);
    *month = (int32_t)(mp < 10 ? mp + 3 : mp - 9);
    *year = (int32_t)(yoe + era * 400 + (*month <= 2));
}

/* A3s.dll 0x23422D60. The runtime's _gmtime64 gives no date before 1970 or
 * after 3000, and the original would then read through NULL. */
oo_voice_header *oo_voice_header_defaults(oo_voice_header *h)
{
    int32_t day, month, year;

    OO_COVER("voice_header_defaults");
    utc_date(oo_plat_time(), &day, &month, &year);
    wcopy_ascii(h->name, "Noname");
    h->text040[0] = 0;
    wcopy_ascii(h->text080, "Standard");
    wcopy_ascii(h->text0C0, "Standard");
    h->revision = 0;
    h->day = (uint16_t)day;
    h->month = (uint16_t)month;
    h->year = (uint16_t)year;
    h->pitch = 100;
    h->f11C = 100;
    h->flags = 0;
    h->f120 = 0;
    h->uid = 0;
    h->gender = 2;
    h->age = 4;
    h->sample_rate = 11025;
    h->encoding = 1;
    h->f118 = 50;
    return h;
}

/* A3s.dll 0x23422EC0 */
void oo_voice_header_reset(oo_voice_header *h)
{
    int k;

    OO_COVER("voice_header_reset");
    memset(h, 0, sizeof *h);
    for (k = 0; k < 11; ++k) h->pho_scale[k] = 1000;
    for (k = 0; k < 7; ++k) h->pro_scale[k] = 1000;
    for (k = 0; k < 18; ++k) h->anl_scale[k] = 1000;
    h->weight = 0;
}

/* A3s.dll 0x234235A0. The defaults are cleared at once: only the clock is
 * read. */
oo_voice_header *oo_voice_header_init(oo_voice_header *h)
{
    OO_COVER("voice_header_init");
    oo_voice_header_defaults(h);
    oo_voice_header_reset(h);
    return h;
}

/* A3s.dll 0x234223D0 */
int32_t oo_checksum(const uint8_t *data, uint32_t n)
{
    uint32_t sum = 0x4AB578E3u, i;

    OO_COVER("checksum");
    for (i = 0; i < n; ++i) sum += 0x33333u * (uint32_t)(data[i] ^ 0x55);
    return (int32_t)sum;
}

/* A3s.dll 0x23422FD0 */
uint8_t oo_chunks_have(const uint8_t *dir, uint32_t count, const uint32_t *tags)
{
    uint8_t found = 1;

    OO_COVER("chunks_have");
    for (; *tags; ++tags) {
        uint32_t i;
        found = 0;
        for (i = 0; i < count && !found; ++i)
            if (rd32(dir + 12 * (size_t)i) == *tags || *tags == OO_TAG('P', 'C', 'M', 'W')) found = 1;
        if (!found) return 0;
    }
    return found;
}

/* One of an index's three tables, when it has a count: the count, the
 * keys, the words and what follows them. */
static int index_table(const uint8_t *p, int32_t *count, const uint8_t **keys, const uint8_t **words,
                       const uint8_t **after)
{
    int32_t n;
    if (!p || (n = (int32_t)rd32(p)) == 0) return 0;
    *count = n;
    *keys = p + 4;
    *words = *keys + oo_imul32(oo_add32(n, 1) / 2, 4);
    if (after) *after = *words + oo_imul32(n, 4);
    return 1;
}

/* A3s.dll 0x234235C0. The original takes an empty index from a static
 * object that nothing writes: all zero. */
void oo_rule_table_setup(const uint8_t *src, oo_rule_table *t, const uint8_t *base)
{
    static const oo_rule_table empty;
    int k;

    OO_COVER("rule_table_setup");
    if (!src) {
        OO_COVER("rule_table_setup/none");
        *t = empty;
        return;
    }
    t->f00 = (int32_t)rd32(src);
    for (k = 0; k < 5; ++k) {
        const uint32_t off = rd32(src + 4 + 4 * k);
        t->part[k] = off ? base + off : NULL;
    }
    t->count0 = empty.count0;
    t->keys0 = empty.keys0;
    t->words0 = empty.words0;
    t->after0 = empty.after0;
    index_table(t->part[0], &t->count0, &t->keys0, &t->words0, &t->after0);
    t->count1 = empty.count1;
    t->keys1 = empty.keys1;
    t->words1 = empty.words1;
    index_table(t->part[1], &t->count1, &t->keys1, &t->words1, NULL);
    t->count2 = empty.count2;
    t->keys2 = empty.keys2;
    t->words2 = empty.words2;
    index_table(t->part[2], &t->count2, &t->keys2, &t->words2, NULL);
}

/* clip(w, 6400) x scale / 100 (W chunks) and n x scale / 1000 (N chunks),
 * rounded half away from zero in 32 bits, kept to 16. */
static void scale_w(uint16_t *scale, const uint8_t *w, int32_t *weight)
{
    const uint16_t v = rd16(w);
    const int32_t clip = v > 6400 ? 6400 : v;
    *scale = (uint16_t)oo_div_round(oo_imul32(clip, *scale), 100);
    *weight = oo_add32(*weight, clip);
}
static void scale_n(uint16_t *scale, const uint8_t *n)
{
    *scale = (uint16_t)oo_div_round(oo_imul32(*scale, rd16(n)), 1000);
}

static const uint32_t k_voice_chunks[] = {
    OO_TAG('V', 'O', 'H', 'I'), OO_TAG('W', 'P', 'H', 'O'), OO_TAG('W', 'P', 'R', 'O'), OO_TAG('W', 'A', 'N', 'L'),
    OO_TAG('N', 'P', 'H', 'O'), OO_TAG('N', 'P', 'R', 'O'), OO_TAG('N', 'A', 'N', 'L'), OO_TAG('F', 'S', 'P', 'C'),
    OO_TAG('A', 'N', 'L', 'Y'), OO_TAG('T', 'P', 'I', 'T'), OO_TAG('T', 'S', 'T', 'R'), OO_TAG('T', 'T', 'O', 'N'),
    OO_TAG('T', 'D', 'U', 'R'), OO_TAG('P', 'U', 'L', 'S'), OO_TAG('S', 'P', 'K', 'R'), OO_TAG('P', 'C', 'M', 'W'),
    0};
static const uint32_t k_checksum_chunk[] = {OO_TAG('C', 'S', 'U', 'M'), 0};

/* One chunk; 0 when it fails a check. */
static uint8_t voice_chunk(oo_voice_header *h, const uint8_t *entry, const uint8_t *unit, uint8_t no_checksum)
{
    const uint32_t tag = rd32(entry), size = rd32(entry + 8);
    const uint8_t *p = unit + rd32(entry + 4);
    int k;

    switch (tag) {
    case OO_TAG('V', 'O', 'H', 'I'):
        if (size < 0x128) return 0;
        memcpy(h, p, 0x128); /* the fields before uhdr_count, which hold no pointer */
        break;
    case OO_TAG('W', 'P', 'H', 'O'):
        for (k = 0; k < 11; ++k) scale_w(&h->pho_scale[k], p + 2 * k, &h->weight);
        break;
    case OO_TAG('W', 'P', 'R', 'O'):
        for (k = 0; k < 7; ++k) scale_w(&h->pro_scale[k], p + 2 * k, &h->weight);
        break;
    case OO_TAG('W', 'A', 'N', 'L'):
        for (k = 0; k < 18; ++k) scale_w(&h->anl_scale[k], p + 2 * k, &h->weight);
        break;
    case OO_TAG('N', 'P', 'H', 'O'):
        h->npho = p;
        for (k = 0; k < 11; ++k) scale_n(&h->pho_scale[k], p + 2 * k);
        break;
    case OO_TAG('N', 'P', 'R', 'O'):
        h->npro = p;
        for (k = 0; k < 7; ++k) scale_n(&h->pro_scale[k], p + 2 * k);
        break;
    case OO_TAG('N', 'A', 'N', 'L'):
        h->nanl = p;
        for (k = 0; k < 18; ++k) scale_n(&h->anl_scale[k], p + 2 * k);
        break;
    case OO_TAG('C', 'S', 'U', 'M'):
        OO_COVER("voice_header_parse/checksum");
        if (no_checksum) return 0;
        if ((int32_t)rd32(p) != oo_checksum((const uint8_t *)h, 0x128)) return 0;
        break;
    case OO_TAG('T', 'T', 'O', 'N'): h->tton = p; break;
    case OO_TAG('L', 'C', 'N', 'D'): h->lcnd = p; break;
    case OO_TAG('S', 'T', 'V', 'A'): oo_rule_table_setup(p, &h->stva, p); break;
    case OO_TAG('F', 'S', 'P', 'C'):
        h->segments = (const oo_segment *)p;
        if (size % 0x38) return 0;
        h->segment_count = size / 0x38;
        break;
    case OO_TAG('U', 'H', 'D', 'R'):
        h->uhdr = p;
        if (size & 7) return 0;
        h->uhdr_count = size >> 3;
        break;
    case OO_TAG('S', 'T', 'V', 'P'): oo_rule_table_setup(p, &h->stvp, p); break;
    case OO_TAG('S', 'P', 'K', 'R'): h->spkr = p; break;
    case OO_TAG('T', 'S', 'T', 'R'): h->tstr = p; break;
    case OO_TAG('T', 'D', 'U', 'R'): h->tdur = p; break;
    case OO_TAG('P', 'U', 'L', 'S'): h->puls = p; break;
    case OO_TAG('L', 'U', 'N', 'T'): oo_rule_table_setup(p, &h->lunt, p); break;
    case OO_TAG('T', 'P', 'I', 'T'): h->tpit = p; break;
    case OO_TAG('P', 'C', 'M', 'W'):
        h->data = p;
        h->data_size = 0;
        switch (h->encoding) {
        case 1:
        case 2: h->data_size = (int32_t)size; break;
        case 3:
        case 4: h->data_size = -1; break;
        case 5:
        case 6: h->data_size = 0; break;
        case 7: /* a compact voice's frames: OpenOrpheus's own (src/synth/compact.c); the original refuses the file */
            OO_COVER("voice_header_parse/compact");
            h->data_size = (int32_t)size;
            break;
        default: OO_COVER("voice_header_parse/encoding"); return 0;
        }
        break;
    case OO_TAG('A', 'N', 'L', 'Y'):
        h->units = (const oo_unit_record *)p;
        if (size % 0x24) return 0;
        h->unit_count = size / 0x24;
        break;
    case OO_TAG('W', 'P', 'A', 'U'): /* a voice's own word pause: OpenOrpheus's own; the original skips the chunk */
        OO_COVER("voice_header_parse/word_pause");
        if (size < 2) return 0;
        h->word_pause = (int16_t)rd16(p);
        break;
    default: break;
    }
    return 1;
}

/* Not in the original (a crash fix, see oo_voice_header_parse): where the
 * unit's data ends, the end of its last chunk; and the size of its PULS
 * chunk, the last one the directory lists, as the loader keeps that one. */
static uint32_t unit_end(const uint8_t *dir, int32_t count)
{
    uint32_t end = 0;
    int32_t i;
    for (i = 0; i < count; ++i) {
        const uint32_t e = rd32(dir + 12 * i + 4) + rd32(dir + 12 * i + 8);
        if (e > end) end = e;
    }
    return end;
}
static uint32_t puls_size(const uint8_t *dir, int32_t count)
{
    uint32_t size = 0;
    int32_t i;
    for (i = 0; i < count; ++i)
        if (rd32(dir + 12 * i) == OO_TAG('P', 'U', 'L', 'S')) size = rd32(dir + 12 * i + 8);
    return size;
}
/* Whether a source record's pulse starts outside the unit's data, `room`
 * bytes from PULS to its end. */
static int pulse_outside(const uint8_t *rec, uint32_t room) { return rd16(rec) && rd32(rec + 8) >= room; }

/* A3s.dll 0x234238F0 */
uint8_t oo_voice_header_parse(oo_voice_header *h, const uint8_t *unit, uint8_t no_checksum)
{
    const int32_t count = (int32_t)rd32(unit);
    const uint8_t *dir = unit + 4, *rec, *p;
    int32_t i, n;

    OO_COVER("voice_header_parse");
    if (count == 0 || count > 200) return 0;
    if (!oo_chunks_have(dir, (uint32_t)count, k_voice_chunks)) return 0;
    if (!no_checksum && !oo_chunks_have(dir, (uint32_t)count, k_checksum_chunk)) return 0;
    for (i = 0; i < count; ++i) {
        if (!voice_chunk(h, dir + 12 * (size_t)i, unit, no_checksum)) {
            OO_COVER("voice_header_parse/bad");
            return 0;
        }
    }

    /* The sources: a count, then 12 bytes each, the pulse an offset from
     * PULS; a first word of 0 takes the default source. The original
     * does not check the count against the eight it has room for.
     *
     * A crash fix, not in the original: its records start 4 bytes into
     * PULS, after the count and two bytes of padding, as in every voice file
     * but one. Swedish Anders' (00046/anders.vcx) has no padding: read 2 bytes
     * late, its one record puts the pulse some 41 MB past PULS, outside the
     * file, and the original crashes as soon as the formant synthesiser
     * plays that pulse (in synthesis from analysis, at A3s.dll 0x23421E3B).
     * So when a pulse would start outside the unit's data, OpenOrpheus reads
     * the records 2 bytes in, as that file has them, if every pulse then
     * lies inside PULS; failing that, such a source is the default one. Any
     * other file reads as in the original. */
    h->source_count = (int16_t)rd16(h->puls);
    rec = h->puls + 4;
    {
        const uint32_t room = unit_end(dir, count) - (uint32_t)(h->puls - unit), size = puls_size(dir, count);
        int outside = 0, fits = 1;
        for (i = 0; i < h->source_count; ++i) outside |= pulse_outside(h->puls + 4 + 12 * i, room);
        if (outside) {
            OO_COVER("voice_header_parse/pulse_outside");
            for (i = 0; i < h->source_count; ++i) {
                const uint8_t *r = h->puls + 2 + 12 * i;
                if (14u + 12u * (uint32_t)i > size || (rd16(r) && (rd32(r + 8) > size || 2u * rd16(r) > size - rd32(r + 8))))
                    fits = 0;
            }
            if (fits) rec = h->puls + 2;
        }
        for (i = 0; i < h->source_count; ++i, rec += 12) {
            oo_source *s = &h->sources[i];
            if (rd16(rec) && !(outside && pulse_outside(rec, room))) {
                s->len = (int16_t)rd16(rec);
                s->w1 = (int16_t)rd16(rec + 2);
                s->w2 = (int16_t)rd16(rec + 4);
                s->end = (int16_t)rd16(rec + 6);
                s->pulse = (const int16_t *)(const void *)(h->puls + rd32(rec + 8));
            } else {
                OO_COVER("voice_header_parse/default_source");
                s->len = 0;
                s->w1 = 10000;
                s->w2 = 100;
                s->end = 0;
                s->pulse = (const int16_t *)(const void *)h->puls;
            }
        }
    }

    /* SPKR: three counted lists, one after the other. */
    p = h->spkr;
    n = (int16_t)rd16(p);
    h->spkr_count0 = (int16_t)n;
    h->spkr0 = (const int16_t *)(const void *)(p + 2);
    p += 2 + 2 * n;
    n = (int16_t)rd16(p);
    h->spkr_count1 = (int16_t)n;
    h->spkr1 = (const int16_t *)(const void *)(p + 2);
    p += 2 + 6 * n;
    h->spkr_count2 = (int16_t)rd16(p);
    h->spkr2 = (const oo_track_rec *)(const void *)(p + 2);

    h->unit_header = h->encoding == 2 ? 17 : 0;
    return 1;
}

/* A3s.dll 0x23425550 */
uint8_t oo_file_header_check(const oo_file_header *h, const uint16_t *format)
{
    int i;

    OO_COVER("file_header_check");
    if (!h || h->size == 0) return 0;
    for (i = 0; format[i] == h->format[i]; ++i)
        if (!format[i]) return h->version[0] == 3;
    return 0;
}

/* A3s.dll 0x23423020: a character table; the original's test of its first
 * word for 0xFFFF compares the word, widened, with -1, and never holds. */
static void char_table_read(oo_char_table *c, const uint8_t *p)
{
    c->f00 = rd16(p);
    c->f02 = 0;
    c->count = rd32(p + 4);
    if (c->count == 0) return;
    c->entries = p + 8;
}

/* A3s.dll 0x234255B0. Only the first word, the count and the entries of
 * each character table are cleared. */
static void language_data_reset(oo_language_data *d)
{
    int k;
    for (k = 0; k < 9; ++k) oo_rule_table_setup(NULL, &d->rules[k], NULL);
    for (k = 0; k < 12; ++k) {
        d->chars[k].f00 = 0;
        d->chars[k].count = 0;
        d->chars[k].entries = NULL;
    }
}

static const uint32_t k_language_chunks[] = {
    OO_TAG('S', 'T', 'A', 'N'), OO_TAG('S', 'T', 'G', 'R'), OO_TAG('S', 'T', 'T', 'P'), OO_TAG('S', 'T', 'S', 'Y'),
    OO_TAG('S', 'T', 'P', 'P'), OO_TAG('S', 'T', 'P', 'R'), OO_TAG('S', 'T', 'B', 'N'), OO_TAG('S', 'T', 'A', 'C'),
    OO_TAG('D', 'F', 'T', 'X'), OO_TAG('D', 'F', 'P', 'H'), OO_TAG('D', 'F', 'P', 'R'), OO_TAG('D', 'F', 'G', 'R'),
    OO_TAG('O', 'P', 'A', 'N'), OO_TAG('O', 'P', 'G', 'R'), OO_TAG('O', 'P', 'T', 'X'), OO_TAG('O', 'P', 'P', 'P'),
    OO_TAG('O', 'P', 'B', 'N'), OO_TAG('O', 'P', 'A', 'C'), OO_TAG('O', 'P', 'P', 'R'), 0};

/* A3s.dll 0x23425660. Both files' headers are copied (a NULL file's from an
 * empty static header) and checked. */
uint8_t oo_language_data_parse(oo_language_data *d, const uint8_t *tts, const uint8_t *exc)
{
    static const oo_file_header none;
    oo_file_header exc_header;
    uint16_t name[16];
    const uint8_t *dir = NULL, *exc_rules = NULL;
    int32_t count, i;
    uint32_t size;

    OO_COVER("language_data_parse");
    language_data_reset(d);
    if (d) {
        if (tts) {
            memcpy(&d->header, tts, sizeof d->header);
            dir = tts + 0x7C;
        } else {
            OO_COVER("language_data_parse/no_tts");
            d->header = none;
        }
    }
    if (exc) {
        memcpy(&exc_header, exc, sizeof exc_header);
        exc_rules = exc + 0x7C;
    } else {
        OO_COVER("language_data_parse/no_exc");
        exc_header = none;
    }
    wcopy_ascii(name, "Orpheus");
    if (!oo_file_header_check(d ? &d->header : NULL, name)) return 0;
    wcopy_ascii(name, "OrpheusExns");
    if (!oo_file_header_check(&exc_header, name)) {
        OO_COVER("language_data_parse/not_exc");
        exc_rules = NULL;
    }
    count = (int32_t)rd32(dir);
    size = d->header.size;
    if (count == 0 || count > 200) return 0;
    dir += 4;
    if (!oo_chunks_have(dir, (uint32_t)count, k_language_chunks)) return 0;
    for (i = 0; i < count; ++i, dir += 12) {
        const uint32_t off = rd32(dir + 4);
        const uint8_t *p = tts + off;
        if (off > size || off + rd32(dir + 8) > size) {
            OO_COVER("language_data_parse/outside");
            continue;
        }
        switch (rd32(dir)) {
        case OO_TAG('S', 'T', 'A', 'N'): oo_rule_table_setup(p, &d->rules[0], tts); break;
        case OO_TAG('S', 'T', 'G', 'R'): oo_rule_table_setup(p, &d->rules[1], tts); break;
        case OO_TAG('S', 'T', 'T', 'P'): oo_rule_table_setup(p, &d->rules[2], tts); break;
        case OO_TAG('S', 'T', 'S', 'Y'): oo_rule_table_setup(p, &d->rules[3], tts); break;
        case OO_TAG('S', 'T', 'P', 'P'): oo_rule_table_setup(p, &d->rules[4], tts); break;
        case OO_TAG('S', 'T', 'P', 'R'): oo_rule_table_setup(p, &d->rules[5], tts); break;
        case OO_TAG('S', 'T', 'B', 'N'): oo_rule_table_setup(p, &d->rules[6], tts); break;
        case OO_TAG('S', 'T', 'A', 'C'): oo_rule_table_setup(p, &d->rules[7], tts); break;
        case OO_TAG('D', 'F', 'T', 'X'): char_table_read(&d->chars[0], p); break;
        case OO_TAG('D', 'F', 'P', 'H'): char_table_read(&d->chars[1], p); break;
        case OO_TAG('D', 'F', 'P', 'R'): char_table_read(&d->chars[2], p); break;
        case OO_TAG('D', 'F', 'G', 'R'): char_table_read(&d->chars[3], p); break;
        default: break;
        }
    }
    oo_rule_table_setup(exc_rules, &d->rules[OO_RULES_EXC], exc);
    return 1;
}
