/*
 * oo_extract: decode the recorded speech of an Orpheus 2 or 3 natural voice
 * (.vcx) into a WAV file, with the decompiled G.722 decoder and the way the
 * engine uses it.
 *
 *   oo_extract voice.vcx out.wav [--segments list.txt]
 *
 * The voice file stores its speech one pitch period ("unit") at a time
 * (docs/formats.md): the ANLY chunk gives each unit's length, and in PCMW
 * each unit's G.722 data follows a 17-byte lead-in, the 34 samples before
 * it. Like the engine, this resets the decoder for every unit, decodes the
 * lead-in and the unit, and drops the lead-in. The units are written one
 * after the other, in the file's order.
 *
 * --segments writes one line per segment (a run of units whose positions
 * continue; the voice has thousands, each a fraction of a second):
 * its first sample in the WAV, its length in samples and its unit count.
 *
 * Orpheus 2's files differ only in their unit records, 40 bytes where Orpheus
 * 3's are 36, with the same first fields.
 *
 * The output is the voice talent's recordings from the original product:
 * keep it out of the repository.
 *
 * Portable C; links the engine library for src/audio/g722.c.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/g722.h"

#define LEAD_SAMPLES 34 /* decoded and dropped before each unit */

static uint32_t u32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t u16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* Find a chunk in the first unit of an OrpheusUnit file. */
static const uint8_t *chunk(const uint8_t *d, size_t size, const char *tag, uint32_t *len)
{
    uint32_t base, count, i;
    if (size < 0x88) return NULL;
    base = u32(d + 0x80);
    if (base > size - 4) return NULL;
    count = u32(d + base);
    for (i = 0; i < count; ++i) {
        const uint8_t *e = d + base + 4 + 12 * (size_t)i;
        if ((size_t)(e - d) + 12 > size) return NULL;
        if (!memcmp(e, tag, 4)) {
            uint32_t off = u32(e + 4);
            *len = u32(e + 8);
            if ((uint64_t)base + off + *len > size) return NULL;
            return d + base + off;
        }
    }
    return NULL;
}

int main(int argc, char **argv)
{
    const char *seg_path = NULL;
    FILE *f, *seg = NULL;
    uint8_t *d, hdr[44];
    const uint8_t *vohi, *anly, *pcmw;
    uint32_t vohi_len, anly_len, pcmw_len, record, units, u, rate, encoding, offset = 0;
    uint32_t total = 0, seg_start = 0, seg_units = 0, segments = 0;
    size_t size;
    long fsize;
    static oo_g722 st;
    static int16_t buf[65536 + LEAD_SAMPLES + 2];
    int i;

    for (i = 3; i < argc; ++i) {
        if (!strcmp(argv[i], "--segments") && i + 1 < argc) {
            seg_path = argv[++i];
        } else {
            argc = 0;
        }
    }
    if (argc < 3) {
        fprintf(stderr, "usage: oo_extract voice.vcx out.wav [--segments list.txt]\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (!f || fseek(f, 0, SEEK_END) || (fsize = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET)) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    size = (size_t)fsize;
    d = (uint8_t *)malloc(size);
    if (!d || fread(d, 1, size, f) != size) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    fclose(f);

    vohi = chunk(d, size, "VOHI", &vohi_len);
    anly = chunk(d, size, "ANLY", &anly_len);
    pcmw = chunk(d, size, "PCMW", &pcmw_len);
    if (!vohi || vohi_len < 0x110 || !anly || !pcmw) {
        fprintf(stderr, "%s is not an Orpheus voice file with VOHI, ANLY and PCMW chunks\n", argv[1]);
        return 1;
    }
    rate = u16(vohi + 0x10C);
    encoding = u16(vohi + 0x10E);
    if (encoding != 2) {
        fprintf(stderr, "recorded speech has encoding %u; only 2 (G.722, the natural voices) is supported\n",
                (unsigned)encoding);
        return 1;
    }
    record = u16(d + 0x74) >= 3 ? 36 : 40; /* the file format's version */
    units = anly_len / record;

    f = fopen(argv[2], "wb");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", argv[2]);
        return 1;
    }
    if (seg_path && !(seg = fopen(seg_path, "w"))) {
        fprintf(stderr, "cannot write %s\n", seg_path);
        return 1;
    }
    memset(hdr, 0, sizeof hdr);
    fwrite(hdr, 1, sizeof hdr, f); /* filled in at the end */
    if (seg) fprintf(seg, "first_sample\tsamples\tunits\n");

    for (u = 0; u < units; ++u) {
        const uint8_t *rec = anly + record * (size_t)u;
        uint32_t start = u16(rec + 0x20), len = u16(rec + 0x22);
        uint32_t n = (len & 1 ? len + 1 : len) + LEAD_SAMPLES, bytes = n / 2, k;
        if (offset + bytes > pcmw_len) {
            fprintf(stderr, "unit %u runs past the end of the recorded speech; stopping\n", (unsigned)u);
            break;
        }
        if (start == 0 && u != 0) { /* a new segment */
            if (seg) fprintf(seg, "%u\t%u\t%u\n", (unsigned)seg_start, (unsigned)(total - seg_start), (unsigned)seg_units);
            segments++;
            seg_start = total;
            seg_units = 0;
        }
        /* as the engine does (0x23408CE0): reset, decode lead-in and unit, drop the lead-in */
        oo_g722_reset(&st);
        oo_g722_decode(&st, pcmw + offset, buf, (int32_t)n);
        for (k = 0; k < len; ++k) {
            uint8_t s[2];
            s[0] = (uint8_t)(uint16_t)buf[LEAD_SAMPLES + k];
            s[1] = (uint8_t)((uint16_t)buf[LEAD_SAMPLES + k] >> 8);
            fwrite(s, 1, 2, f);
        }
        total += len;
        seg_units++;
        offset += bytes;
    }
    if (seg) {
        fprintf(seg, "%u\t%u\t%u\n", (unsigned)seg_start, (unsigned)(total - seg_start), (unsigned)seg_units);
        fclose(seg);
    }
    segments++;

    memcpy(hdr, "RIFF", 4);
    put32(hdr + 4, 36 + total * 2);
    memcpy(hdr + 8, "WAVEfmt ", 8);
    put32(hdr + 16, 16);
    hdr[20] = 1; /* PCM */
    hdr[22] = 1; /* mono */
    put32(hdr + 24, rate);
    put32(hdr + 28, rate * 2);
    hdr[32] = 2;
    hdr[34] = 16;
    memcpy(hdr + 36, "data", 4);
    put32(hdr + 40, total * 2);
    if (fseek(f, 0, SEEK_SET) || fwrite(hdr, 1, sizeof hdr, f) != sizeof hdr || fclose(f)) {
        fprintf(stderr, "cannot write %s\n", argv[2]);
        return 1;
    }
    printf("%s: %u units in %u segments, %u samples at %u Hz (%.1f minutes); %u of %u bytes of recorded speech used\n",
           argv[2], (unsigned)u, (unsigned)segments, (unsigned)total, (unsigned)rate, total / (double)rate / 60.0,
           (unsigned)offset, (unsigned)pcmw_len);
    free(d);
    return 0;
}
