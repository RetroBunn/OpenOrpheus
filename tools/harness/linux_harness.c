/*
 * orpheus_harness on Linux: speaks through libopenorpheus.so and captures its
 * exact PCM through the callback audio method, with harness.cpp's options and
 * its files, byte for byte, so that tools/corpus.py runs and compares both.
 *
 *   orpheus_harness --dll libopenorpheus.so --list
 *   orpheus_harness --dll libopenorpheus.so --voice-uid 0x00011000 --text "Hello." --out hello.wav
 *
 * See the comment at the top of harness.cpp for the options. Not here: --play
 * (the library has no audio device on Linux), --hybrid (the original runs on
 * Windows only) and --user-settings.
 *
 * Settings isolation: XDG_CONFIG_HOME is a new, empty folder, deleted
 * afterwards, or --settings-dir's; --reg NAME=VALUE writes the setting into
 * its settings.conf.
 *
 * The clock TTSOpen seeds rand() with is time(), which this program defines
 * itself (it is linked to export it), fixed while TTSOpen runs.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <ftw.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "openorpheus/openorpheus.h"

/* ---- the clock ---- */

static volatile int g_fix_time;
static long long g_open_time = 1767225600; /* 2026-01-01 00:00:00 UTC */

__attribute__((visibility("default"))) time_t time(time_t *out)
{
    struct timeval tv;
    time_t t;
    gettimeofday(&tv, NULL);
    t = g_fix_time ? (time_t)g_open_time : tv.tv_sec;
    if (out) *out = t;
    return t;
}

static uint32_t ticks(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)((uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000);
}

static void wait_ms(int ms)
{
    const struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000};
    nanosleep(&t, NULL);
}

/* ---- the library ---- */

static struct {
    __typeof__(TTSStartUp) *StartUp;
    __typeof__(TTSCloseDown) *CloseDown;
    __typeof__(TTSVersion) *Version;
    __typeof__(TTSOpen) *Open;
    __typeof__(TTSClose) *Close;
    __typeof__(TTSGetLangs) *GetLangs;
    __typeof__(TTSGetVoices) *GetVoices;
    __typeof__(TTSDescParams) *DescParams;
    __typeof__(TTSGetParams) *GetParams;
    __typeof__(TTSGetWaveFormat) *GetWaveFormat;
    __typeof__(TTSSpeak) *Speak;
    __typeof__(TTSReadStatus) *ReadStatus;
    __typeof__(TTSTTP) *Ttp;
    __typeof__(TTSPTS) *Pts;
    __typeof__(TTSGetPros) *GetPros;
    __typeof__(TTSGetUnits) *GetUnits;
} api;

static int load_api(const char *path)
{
    static const struct {
        const char *name;
        void **at;
    } names[] = {{"TTSStartUp", (void **)&api.StartUp},
                 {"TTSCloseDown", (void **)&api.CloseDown},
                 {"TTSVersion", (void **)&api.Version},
                 {"TTSOpen", (void **)&api.Open},
                 {"TTSClose", (void **)&api.Close},
                 {"TTSGetLangs", (void **)&api.GetLangs},
                 {"TTSGetVoices", (void **)&api.GetVoices},
                 {"TTSDescParams", (void **)&api.DescParams},
                 {"TTSGetParams", (void **)&api.GetParams},
                 {"TTSGetWaveFormat", (void **)&api.GetWaveFormat},
                 {"TTSSpeak", (void **)&api.Speak},
                 {"TTSReadStatus", (void **)&api.ReadStatus},
                 {"TTSTTP", (void **)&api.Ttp},
                 {"TTSPTS", (void **)&api.Pts},
                 {"TTSGetPros", (void **)&api.GetPros},
                 {"TTSGetUnits", (void **)&api.GetUnits}};
    size_t k;
    void *const lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        fprintf(stderr, "dlopen failed: %s\n", dlerror());
        return 0;
    }
    for (k = 0; k < sizeof names / sizeof names[0]; ++k) {
        *names[k].at = dlsym(lib, names[k].name);
        if (!*names[k].at) {
            fprintf(stderr, "missing export %s\n", names[k].name);
            return 0;
        }
    }
    return 1;
}

static const char *error_name(int32_t e)
{
    static const char *const names[] = {
        "TTS_SUCCESS", "TTS_OPEN", "TTS_NO_AUDIO", "TTS_NO_TIMER", "TTS_CLOSED",
        "TTS_EXCEPT", "TTS_MEMORY", "TTS_PARNUM", "TTS_NO_LANG", "TTS_ARGUMENT",
        "TTS_INVALID_TEXT", "TTS_INVALID_GRAM", "TTS_INVALID_PHON", "TTS_INVALID_PROS",
        "TTS_INVALID_INST", "TTS_FAIL", "TTS_DEMO_EXPIRED", "error 17", "error 18 (activation?)"};
    return e >= 0 && (size_t)e < sizeof names / sizeof names[0] ? names[e] : "unknown error";
}

/* ---- memory and text ---- */

static void *need(void *p)
{
    if (!p) {
        fprintf(stderr, "out of memory\n");
        exit(7);
    }
    return p;
}

typedef struct wide {
    uint16_t *s;
    size_t n;
} wide;

/* UTF-8 to UTF-16, a wrong byte as U+FFFD */
static wide widen(const char *s, size_t n)
{
    const unsigned char *p = (const unsigned char *)s, *const end = p + n;
    wide w;
    w.s = (uint16_t *)need(malloc((n + 1) * sizeof *w.s));
    w.n = 0;
    while (p < end) {
        const int more = *p < 0x80 ? 0 : *p >= 0xC2 && *p < 0xE0 ? 1 : *p >= 0xE0 && *p < 0xF0 ? 2 : *p >= 0xF0 && *p < 0xF5 ? 3 : -1;
        uint32_t c = more < 0 ? 0xFFFD : more ? *p & (0x3Fu >> more) : *p;
        int k;
        ++p;
        for (k = 0; k < more; ++k) {
            if (p == end || (*p & 0xC0) != 0x80) {
                c = 0xFFFD;
                break;
            }
            c = c << 6 | (*p++ & 0x3Fu);
        }
        if (c >= 0x10000) {
            w.s[w.n++] = (uint16_t)(0xD800 + ((c - 0x10000) >> 10));
            w.s[w.n++] = (uint16_t)(0xDC00 + ((c - 0x10000) & 0x3FF));
        } else {
            w.s[w.n++] = (uint16_t)c;
        }
    }
    w.s[w.n] = 0;
    return w;
}

static size_t wide_length(const uint16_t *s)
{
    size_t n = 0;
    while (s && s[n]) ++n;
    return n;
}

static wide wide_copy(const uint16_t *s)
{
    wide w;
    w.n = wide_length(s);
    w.s = (uint16_t *)need(calloc(w.n + 1, sizeof *w.s));
    if (w.n) memcpy(w.s, s, w.n * sizeof *w.s);
    return w;
}

/* A text file as harness.cpp writes them (Windows's "w, ccs=UTF-8"): a byte
 * order mark, UTF-8, and a carriage return before each line's end. */
static FILE *side_file(const char *out, const char *suffix)
{
    char *const path = (char *)need(malloc(strlen(out) + strlen(suffix) + 1));
    FILE *f;
    strcat(strcpy(path, out), suffix);
    f = fopen(path, "wb");
    if (f)
        fputs("\xEF\xBB\xBF", f);
    else
        fprintf(stderr, "cannot write %s\n", path);
    free(path);
    return f;
}

static void say(FILE *f, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void say(FILE *f, const char *format, ...)
{
    char *s = NULL, *p;
    va_list ap;
    int n;
    va_start(ap, format);
    n = vasprintf(&s, format, ap);
    va_end(ap);
    if (n < 0) need(NULL);
    for (p = s; *p; ++p) {
        if (*p == '\n') fputc('\r', f);
        fputc(*p, f);
    }
    free(s);
}

static void put_utf8(FILE *f, uint32_t c)
{
    if (c < 0x80) {
        fputc((int)c, f);
    } else if (c < 0x800) {
        fputc((int)(0xC0 | c >> 6), f);
        fputc((int)(0x80 | (c & 0x3F)), f);
    } else if (c < 0x10000) {
        fputc((int)(0xE0 | c >> 12), f);
        fputc((int)(0x80 | (c >> 6 & 0x3F)), f);
        fputc((int)(0x80 | (c & 0x3F)), f);
    } else {
        fputc((int)(0xF0 | c >> 18), f);
        fputc((int)(0x80 | (c >> 12 & 0x3F)), f);
        fputc((int)(0x80 | (c >> 6 & 0x3F)), f);
        fputc((int)(0x80 | (c & 0x3F)), f);
    }
}

/* text on one line: backslash and control characters escaped */
static void escaped(FILE *f, const uint16_t *s, size_t n)
{
    size_t i;
    for (i = 0; i < n; ++i) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00u);
        else if (c >= 0xD800 && c < 0xE000)
            c = 0xFFFD;
        if (c == '\\')
            fputs("\\\\", f);
        else if (c < 0x20 || c == 0x7F)
            fprintf(f, "\\x%02X", (unsigned)c);
        else
            put_utf8(f, c);
    }
}

/* a name in a column of `width` characters */
static void padded(const uint16_t *s, int width)
{
    int n = (int)wide_length(s);
    escaped(stdout, s, (size_t)n);
    for (; n < width; ++n) putchar(' ');
}

/* ---- capture ---- */

typedef struct mark {
    uint64_t pos;
    uint32_t type, value;
} mark;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int16_t *g_pcm;
static size_t g_samples, g_pcm_room;
static mark *g_marks;
static size_t g_n_marks, g_marks_room;
static uint32_t g_calls, g_last_call;

static uint32_t on_audio(uint32_t channel, int16_t *pcm, uint32_t n, AUCTL *ctl, uint32_t nctl)
{
    uint32_t i;
    (void)channel;
    pthread_mutex_lock(&g_lock);
    if (g_samples + n > g_pcm_room) {
        g_pcm_room = (g_samples + n) * 2;
        g_pcm = (int16_t *)need(realloc(g_pcm, g_pcm_room * sizeof *g_pcm));
    }
    if (n && pcm) memcpy(g_pcm + g_samples, pcm, n * sizeof *pcm);
    if (g_n_marks + nctl > g_marks_room) {
        g_marks_room = (g_n_marks + nctl) * 2;
        g_marks = (mark *)need(realloc(g_marks, g_marks_room * sizeof *g_marks));
    }
    for (i = 0; ctl && i < nctl; ++i) {
        mark *const m = &g_marks[g_n_marks++];
        m->pos = g_samples + (uint64_t)(int64_t)ctl[i].Pos;
        m->type = (uint32_t)ctl[i].Type;
        m->value = (uint32_t)ctl[i].Value;
    }
    if (pcm) g_samples += n;
    ++g_calls;
    g_last_call = ticks();
    pthread_mutex_unlock(&g_lock);
    return 0;
}

static uint64_t fnv1a(void)
{
    uint64_t h = 1469598103934665603ull;
    const unsigned char *const p = (const unsigned char *)g_pcm;
    size_t i;
    for (i = 0; i < g_samples * 2; ++i) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

static void le(FILE *f, uint32_t v, int bytes)
{
    while (bytes--) {
        fputc((int)(v & 0xFF), f);
        v >>= 8;
    }
}

static int write_wav(const char *path, uint32_t rate)
{
    const uint32_t bytes = (uint32_t)(g_samples * 2);
    size_t i;
    FILE *const f = fopen(path, "wb");
    if (!f) return 0;
    fputs("RIFF", f);
    le(f, 36 + bytes, 4);
    fputs("WAVEfmt ", f);
    le(f, 16, 4);
    le(f, 1, 2);
    le(f, 1, 2);
    le(f, rate, 4);
    le(f, rate * 2, 4);
    le(f, 2, 2);
    le(f, 16, 2);
    fputs("data", f);
    le(f, bytes, 4);
    for (i = 0; i < g_samples; ++i) le(f, (uint16_t)g_pcm[i], 2);
    return fclose(f) == 0;
}

/* ---- options ---- */

typedef struct param_spec {
    uint32_t pos;
    char *name, *value;
} param_spec;

static struct {
    const char *dll, *out, *settings_dir;
    wide text;
    int have_text, list, ttp, ttp_lines, pts, real_time, keep_settings;
    long lang, voice;
    uint32_t voice_uid;
    param_spec *params, *reg;
    size_t n_params, n_reg;
    int repeat;
    uint32_t timeout_ms, stall_ms;
} o = {.lang = -1, .voice = -1, .repeat = 1, .timeout_ms = 300000, .stall_ms = 10000};

static int add_spec(param_spec **list, size_t *n, const char *v, uint32_t pos)
{
    const char *const eq = strchr(v, '=');
    if (!eq || eq == v) return 0;
    *list = (param_spec *)need(realloc(*list, (*n + 1) * sizeof **list));
    (*list)[*n].pos = pos;
    (*list)[*n].name = (char *)need(strndup(v, (size_t)(eq - v)));
    (*list)[*n].value = (char *)need(strdup(eq + 1));
    ++*n;
    return 1;
}

static wide read_text(const char *path)
{
    FILE *const f = fopen(path, "rb");
    char *s = NULL;
    size_t n = 0, room = 0, got = 0;
    wide w;
    if (f) {
        do {
            if (n + 4096 > room) s = (char *)need(realloc(s, room = room * 2 + 8192));
            got = fread(s + n, 1, 4096, f);
            n += got;
        } while (got);
        fclose(f);
    }
    w = n >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3) ? widen(s + 3, n - 3) : widen(s, n);
    free(s);
    return w;
}

static int parse_args(int argc, char **argv)
{
    int i;
    for (i = 1; i < argc; ++i) {
        const char *const a = argv[i];
        const char *v;
        if (!strcmp(a, "--list")) o.list = 1;
        else if (!strcmp(a, "--ttp")) o.ttp = 1;
        else if (!strcmp(a, "--ttp-lines")) o.ttp_lines = 1;
        else if (!strcmp(a, "--pts")) o.pts = 1;
        else if (!strcmp(a, "--real-time")) o.real_time = 1;
        else if (!strcmp(a, "--keep-settings")) o.keep_settings = 1;
        else if (i + 1 == argc) return 0;
        else if (v = argv[++i], !strcmp(a, "--dll")) o.dll = v;
        else if (!strcmp(a, "--reg")) { if (!add_spec(&o.reg, &o.n_reg, v, 0)) return 0; }
        else if (!strcmp(a, "--text")) { o.text = widen(v, strlen(v)); o.have_text = 1; }
        else if (!strcmp(a, "--text-file")) { o.text = read_text(v); o.have_text = 1; }
        else if (!strcmp(a, "--out")) o.out = v;
        else if (!strcmp(a, "--lang")) o.lang = strtol(v, NULL, 10);
        else if (!strcmp(a, "--voice")) o.voice = strtol(v, NULL, 10);
        else if (!strcmp(a, "--voice-uid")) o.voice_uid = (uint32_t)strtoul(v, NULL, 0);
        else if (!strcmp(a, "--repeat")) o.repeat = (int)strtol(v, NULL, 10);
        else if (!strcmp(a, "--timeout")) o.timeout_ms = (uint32_t)strtoul(v, NULL, 10);
        else if (!strcmp(a, "--stall-ms")) o.stall_ms = (uint32_t)strtoul(v, NULL, 10);
        else if (!strcmp(a, "--settings-dir")) o.settings_dir = v;
        else if (!strcmp(a, "--open-time")) g_open_time = strtoll(v, NULL, 10);
        else if (!strcmp(a, "--param")) { if (!add_spec(&o.params, &o.n_params, v, 0)) return 0; }
        else if (!strcmp(a, "--param-at")) {
            char *colon = NULL;
            const uint32_t pos = (uint32_t)strtoul(v, &colon, 10);
            if (*colon != ':' || !add_spec(&o.params, &o.n_params, colon + 1, pos)) return 0;
        } else return 0;
    }
    if (!o.dll) return 0;
    if (o.voice_uid) o.lang = (long)(o.voice_uid >> 16);
    if (!o.list && (o.lang < 0 || (o.voice < 0 && !o.voice_uid) || !o.have_text || !o.out)) return 0;
    return o.repeat >= 1;
}

/* ---- the engine ---- */

static uint32_t g_channel;
static int32_t g_n_langs, g_n_desc;
static const TTSLANGINFO *g_langs;
static const TTSPARDESC *g_desc;

static long lang_index(long code)
{
    int32_t i;
    for (i = 0; i < g_n_langs; ++i)
        if (g_langs[i].IDNum == code) return i;
    return -1;
}

static long voice_index(uint32_t uid)
{
    int32_t n = 0, k;
    TTSVOICEINFO_EX *vs = NULL;
    if (api.GetVoices(g_channel, (int32_t)(uid >> 16), &n, &vs)) return -1;
    for (k = 0; k < n; ++k)
        if (vs[k].Uid == uid) return k;
    return -1;
}

static long param_number(const char *name)
{
    char *end;
    const long num = strtol(name, &end, 10);
    int32_t i;
    if (!*end && *name) return num;
    for (i = 0; i < g_n_desc; ++i) {
        const uint16_t *const d = g_desc[i].Name;
        size_t k = 0;
        if (!d) continue;
        while (d[k] && d[k] < 0x80 && name[k] && (d[k] | 32) == (name[k] | 32)) ++k;
        if (!d[k] && !name[k]) return i;
    }
    return -1;
}

/* the parameters given, in the order of their positions, language and voice first */
static TTSPARAM *build_params(long lang, long voice, uint32_t *count)
{
    TTSPARAM *const p = (TTSPARAM *)need(calloc(o.n_params + 2, sizeof *p));
    size_t i, k, n = 2;
    p[0].ParamIndex = TTSP_LANGUAGE;
    p[0].PValue = (int32_t)lang;
    p[1].ParamIndex = TTSP_VOICE;
    p[1].PValue = (int32_t)voice;
    for (i = 0; i < o.n_params; ++i) {
        const char *const v = o.params[i].value;
        const long num = param_number(o.params[i].name);
        long value;
        if (num < 0) {
            fprintf(stderr, "unknown parameter %s\n", o.params[i].name);
            return NULL;
        }
        if (num == TTSP_LANGUAGE && (*v | 32) == 'l') {
            value = lang_index(strtol(v + 1, NULL, 10));
            if (value < 0) fprintf(stderr, "language %s not installed\n", v);
        } else if (num == TTSP_VOICE && (*v | 32) == 'u') {
            value = voice_index((uint32_t)strtoul(v + 1, NULL, 0));
            if (value < 0) fprintf(stderr, "voice %s not installed\n", v);
        } else {
            value = strtol(v, NULL, 0);
            goto put;
        }
        if (value < 0) return NULL;
    put:
        for (k = n++; k > 2 && p[k - 1].TextIndex > o.params[i].pos; --k) p[k] = p[k - 1];
        p[k].TextIndex = o.params[i].pos;
        p[k].PhonIndex = 0;
        p[k].ParamIndex = (int32_t)num;
        p[k].PValue = (int32_t)value;
    }
    *count = (uint32_t)n;
    return p;
}

static void list(const TTSWAVEFORMAT *wf)
{
    int32_t cur[32] = {0}, i, k;
    printf("channel %u, wave format: tag %u, %u ch, %u Hz, %u bits\n", g_channel, wf->Tag, wf->Channels,
           wf->SamplesPerSec, wf->BitsPerSample);
    printf("\n%d parameters:\n", g_n_desc);
    for (i = 0; i < g_n_desc; ++i) {
        static const uint16_t unknown[] = {'?', 0};
        printf("  %2d  ", i);
        padded(g_desc[i].Name ? g_desc[i].Name : unknown, 18);
        printf(" type %u  [%d, %d]\n", g_desc[i].PType, g_desc[i].MinValue, g_desc[i].MaxValue);
    }
    if (!api.GetParams(g_channel, cur)) {
        printf("current values:");
        for (i = 0; i < g_n_desc; ++i) printf(" %d", cur[i]);
        printf("\n");
    }
    printf("\n%d languages (index, code, name, versions):\n", g_n_langs);
    for (i = 0; i < g_n_langs; ++i) {
        const TTSLANGINFO *const l = &g_langs[i];
        int32_t n = 0;
        TTSVOICEINFO_EX *vs = NULL;
        printf("  %2d  %5d  ", i, l->IDNum);
        padded(l->Name, 28);
        printf(" %u %u %u %u\n", l->Ver[0], l->Ver[1], l->Ver[2], l->Ver[3]);
        if (api.GetVoices(g_channel, l->IDNum, &n, &vs)) continue;
        for (k = 0; k < n; ++k) {
            const uint32_t *const last = (const uint32_t *)(const void *)&vs[k].ProsodyScale;
            printf("        voice %d: ", k);
            padded(vs[k].Name, 20);
            printf(" uid %#010x flags %#06x gender %u age %u pitch %d (+132: %u)\n", vs[k].Uid, vs[k].Flags,
                   (unsigned)(uint16_t)vs[k].Gender, (unsigned)(uint16_t)vs[k].Age, vs[k].DefPitch, *last);
        }
    }
}

/* until the engine says nothing on the channel (harness.cpp's WaitIdle) */
static void wait_idle(FILE *f)
{
    const uint32_t t0 = ticks();
    uint32_t quiet_since = 0;
    for (;;) {
        TTSSTATUS st = {0, 0};
        int32_t e;
        uint32_t now, last, silent;
        wait_ms(10);
        e = api.ReadStatus(g_channel, &st);
        now = ticks();
        pthread_mutex_lock(&g_lock);
        last = g_last_call;
        pthread_mutex_unlock(&g_lock);
        silent = now - (last && last - t0 < 0x80000000u ? last : t0);
        if (!e && !st.Talking && silent >= 300) {
            if (!quiet_since) quiet_since = now;
            if (now - quiet_since >= 300) return;
        } else {
            quiet_since = 0;
        }
        if (silent >= 2000) return;
        if (now - t0 > 60000) {
            say(f, "wait: timed out\n");
            return;
        }
    }
}

/* TTSGetUnits and TTSGetPros on what TTSTTP gave (harness.cpp's LowLevel):
 * the units' records in the 32-bit layout, without their pointer. */
static void low_level(const TTSPARAM *pars, uint32_t n_pars, const uint16_t *phonemes, const uint16_t *prosody,
                      int stalled, FILE *f)
{
    const size_t stride = sizeof(void *) == 8 ? 216 : 204, rest = sizeof(void *) == 8 ? 0x88 : 0x80;
    const wide ph = wide_copy(phonemes), pr = wide_copy(prosody);
    TTSPARAM *const pp = (TTSPARAM *)need(calloc(n_pars, sizeof *pp));
    void *units = NULL;
    uint32_t *durations = NULL, i;
    uint16_t *pitches = NULL;
    size_t k;
    int32_t e;
    int b;
    if (stalled) {
        say(f, "getunits, getpros: not called (stalled)\n");
        return;
    }
    for (i = 0; i < n_pars; ++i) {
        pp[i] = pars[i];
        pp[i].PhonIndex = pp[i].TextIndex;
    }
    e = api.GetUnits(g_channel, n_pars, pp, (uint32_t)ph.n, ph.s, (uint32_t)pr.n, pr.s, &units);
    say(f, "getunits: %s\n", error_name(e));
    if (!e && units) {
        for (k = 0; k < 4 * ph.n + 64; ++k) {
            const unsigned char *const r = (const unsigned char *)units + stride * k;
            say(f, "unit %zu:", k);
            for (b = 0; b < 204; ++b) {
                if (b % 4 == 0) say(f, " ");
                if (b >= 0x7C && b < 0x80)
                    say(f, "--");
                else
                    say(f, "%02x", r[b < 0x7C ? (size_t)b : rest + (size_t)(b - 0x80)]);
            }
            say(f, "\n");
            if (k > 0 && (r[2] | r[3] << 8) == 0xE7FF) break;
        }
    }
    wait_idle(f);

    e = api.GetPros(g_channel, n_pars, pp, (uint32_t)ph.n, ph.s, (uint32_t)pr.n, pr.s, &durations, &pitches);
    say(f, "getpros: %s\ndurn:", error_name(e));
    if (e || !durations || !pitches) durations = NULL;
    for (k = 0; durations && k < ph.n; ++k) say(f, " %d", (int32_t)durations[k]);
    say(f, "\npitch:");
    for (k = 0; durations && k < ph.n; ++k) say(f, " %u", pitches[k]);
    say(f, "\n");
    wait_idle(f);
    free(pp);
}

static int speak(const TTSWAVEFORMAT *wf, const TTSVERSIONINFO *ver)
{
    const long lang = lang_index(o.lang), voice = o.voice_uid ? voice_index(o.voice_uid) : o.voice;
    TTSPARAM *pars, *pts_pars = NULL;
    uint32_t n_pars = 0, i;
    wide phon = {NULL, 0}, pros = {NULL, 0};
    int stalled = 0, run;
    uint64_t first_hash = 0;
    size_t k;

    if (lang < 0) { fprintf(stderr, "language %ld not installed\n", o.lang); return 4; }
    if (voice < 0) { fprintf(stderr, "voice %#x not installed\n", o.voice_uid); return 4; }
    pars = build_params(lang, voice, &n_pars);
    if (!pars) return 4;

    if (o.pts) {
        uint16_t *g = NULL, *ph = NULL, *pr = NULL;
        int32_t e;
        pts_pars = (TTSPARAM *)need(calloc(n_pars, sizeof *pts_pars));
        memcpy(pts_pars, pars, n_pars * sizeof *pars);
        e = api.Ttp(g_channel, n_pars, pts_pars, (uint32_t)o.text.n, o.text.s, &g, &ph, &pr);
        if (e) { fprintf(stderr, "TTSTTP: %s\n", error_name(e)); return 5; }
        phon = wide_copy(ph);
        pros = wide_copy(pr);
        for (i = 0; i < n_pars; ++i) pts_pars[i].PhonIndex = pts_pars[i].TextIndex;
    }

    for (run = 0; run < o.repeat; ++run) {
        uint32_t t0, quiet_since = 0;
        int started = 0;
        int32_t e, cur[32] = {0};
        uint64_t h;
        FILE *f;
        pthread_mutex_lock(&g_lock);
        g_samples = g_n_marks = 0;
        g_calls = g_last_call = 0;
        pthread_mutex_unlock(&g_lock);
        t0 = ticks();
        e = o.pts ? api.Pts(g_channel, n_pars, pts_pars, (uint32_t)phon.n, phon.s, (uint32_t)pros.n, pros.s)
                  : api.Speak(g_channel, n_pars, pars, (uint32_t)o.text.n, o.text.s);
        if (e) { fprintf(stderr, "%s: %s\n", o.pts ? "TTSPTS" : "TTSSpeak", error_name(e)); return 5; }

        /* when it is done, or stalled: harness.cpp says how that is told */
        stalled = 0;
        for (;;) {
            TTSSTATUS st = {0, 0};
            uint32_t now, calls, last;
            wait_ms(10);
            e = api.ReadStatus(g_channel, &st);
            now = ticks();
            pthread_mutex_lock(&g_lock);
            calls = g_calls;
            last = g_last_call;
            pthread_mutex_unlock(&g_lock);
            if (e == TTS_FAIL) {
                if (now - t0 <= o.timeout_ms) continue;
                fprintf(stderr, "TTSReadStatus: TTS_FAIL (channel busy until the timeout)\n");
                return 6;
            }
            if (e) { fprintf(stderr, "TTSReadStatus: %s\n", error_name(e)); return 5; }
            if (st.Talking || calls) started = 1;
            if (started && !st.Talking && (!calls || now - last >= 300)) {
                if (!quiet_since) quiet_since = now;
                if (now - quiet_since >= 300) break;
            } else {
                quiet_since = 0;
            }
            if (st.Talking && now - (calls ? last : t0) >= o.stall_ms) {
                stalled = 1;
                fprintf(stderr, "stalled: talking but no audio for %u ms\n", o.stall_ms);
                break;
            }
            if (!started && now - t0 > 10000) { fprintf(stderr, "speech never started\n"); return 6; }
            if (now - t0 > o.timeout_ms) {
                fprintf(stderr, "timed out (talking %d, %zu samples in %u callbacks)\n", st.Talking, g_samples, calls);
                return 6;
            }
        }

        pthread_mutex_lock(&g_lock);
        h = fnv1a();
        printf("run %d: %zu samples (%.3f s) in %u callbacks, %zu marks, fnv1a %016llx%s%s\n", run + 1, g_samples,
               (double)g_samples / (wf->SamplesPerSec ? wf->SamplesPerSec : 1), g_calls, g_n_marks,
               (unsigned long long)h,
               run == 0 ? "" : h == first_hash ? "  (same as run 1)" : "  (DIFFERS from run 1)",
               stalled ? "  STALLED" : "");
        if (run != 0) {
            pthread_mutex_unlock(&g_lock);
            continue;
        }
        first_hash = h;
        if (!write_wav(o.out, wf->SamplesPerSec)) { fprintf(stderr, "cannot write %s\n", o.out); return 7; }
        f = side_file(o.out, ".txt");
        if (!f) return 7;
        api.GetParams(g_channel, cur);
        say(f, "status: %s\n", stalled ? "stalled" : "complete");
        say(f, "engine: %u.%02u flags %#x\n", ver->VerMaj, ver->VerMin, ver->Flags);
        say(f, "rate: %u\nbits: %u\n", wf->SamplesPerSec, wf->BitsPerSample);
        if (o.real_time)
            say(f, "open-time: real\n");
        else
            say(f, "open-time: %lld\n", g_open_time);
        say(f, "settings: isolated\nlanguage: %ld (index %ld)\nvoice: %ld", o.lang, lang, voice);
        if (o.voice_uid) say(f, " (uid %#010x)", o.voice_uid);
        say(f, "\ntext: ");
        escaped(f, o.text.s, o.text.n);
        say(f, "\n");
        if (o.pts) {
            say(f, "spoken: TTSPTS\nphon: ");
            escaped(f, phon.s, phon.n);
            say(f, "\npros: ");
            escaped(f, pros.s, pros.n);
            say(f, "\nphonindex:");
            for (i = 0; i < n_pars; ++i) say(f, " %u", pts_pars[i].PhonIndex);
            say(f, "\n");
        }
        say(f, "params:");
        for (i = 0; i < n_pars; ++i) say(f, " %u:%d=%d", pars[i].TextIndex, pars[i].ParamIndex, pars[i].PValue);
        say(f, "\nparams-after:");
        for (i = 0; i < (uint32_t)g_n_desc; ++i) say(f, " %u=%d", i, cur[i]);
        say(f, "\nsamples: %zu\ncallbacks: %u\nmarks: %zu\n", g_samples, g_calls, g_n_marks);
        for (k = 0; k < g_n_marks; ++k)
            say(f, "mark %llu %u %u\n", (unsigned long long)g_marks[k].pos, g_marks[k].type, g_marks[k].value);
        pthread_mutex_unlock(&g_lock);
        fclose(f);
    }

    if (o.ttp) {
        /* after the capture, so it cannot change the audio */
        TTSPARAM *const tp = (TTSPARAM *)need(calloc(n_pars, sizeof *tp));
        uint16_t *g = NULL, *ph = NULL, *pr = NULL;
        FILE *const f = side_file(o.out, ".ttp.txt");
        int32_t e;
        if (!f) return 7;
        memcpy(tp, pars, n_pars * sizeof *pars);
        e = api.Ttp(g_channel, n_pars, tp, (uint32_t)o.text.n, o.text.s, &g, &ph, &pr);
        say(f, "result: %s\n", error_name(e));
        if (!e) {
            say(f, "gram: ");
            escaped(f, g, wide_length(g));
            say(f, "\nphon: ");
            escaped(f, ph, wide_length(ph));
            say(f, "\npros: ");
            escaped(f, pr, wide_length(pr));
            say(f, "\nphonindex:");
            for (i = 0; i < n_pars; ++i) say(f, " %u:%d=%u", tp[i].TextIndex, tp[i].ParamIndex, tp[i].PhonIndex);
            say(f, "\n");
            low_level(pars, n_pars, ph, pr, stalled, f);
        }
        fclose(f);
        printf("ttp: %s\n", error_name(e));
    }
    return stalled ? 8 : 0;
}

/* --ttp-lines: each line of the text as phonemes and prosody, unspoken */
static int ttp_lines(void)
{
    const long lang = lang_index(o.lang), voice = o.voice_uid ? voice_index(o.voice_uid) : o.voice;
    TTSPARAM *pars, *tp;
    uint32_t n_pars = 0;
    size_t at = 0, lines = 0;
    FILE *f;
    if (lang < 0) { fprintf(stderr, "language %ld not installed\n", o.lang); return 4; }
    if (voice < 0) { fprintf(stderr, "voice %#x not installed\n", o.voice_uid); return 4; }
    pars = build_params(lang, voice, &n_pars);
    if (!pars) return 4;
    tp = (TTSPARAM *)need(calloc(n_pars, sizeof *tp));
    f = side_file(o.out, "");
    if (!f) return 7;
    while (at < o.text.n) {
        uint16_t *g = NULL, *ph = NULL, *pr = NULL, *pitches = NULL;
        uint32_t *durations = NULL;
        wide phon, pros;
        size_t end = at, i;
        int32_t e = 0;
        while (end < o.text.n && o.text.s[end] != '\r' && o.text.s[end] != '\n') ++end;
        memcpy(tp, pars, n_pars * sizeof *pars);
        if (end > at) e = api.Ttp(g_channel, n_pars, tp, (uint32_t)(end - at), o.text.s + at, &g, &ph, &pr);
        if (e) { fprintf(stderr, "TTSTTP: %s\n", error_name(e)); fclose(f); return 5; }
        at = end + (end + 1 < o.text.n && o.text.s[end] == '\r' && o.text.s[end + 1] == '\n' ? 2 : 1);
        phon = wide_copy(ph);
        pros = wide_copy(pr);
        escaped(f, g, wide_length(g));
        say(f, "\t");
        escaped(f, phon.s, phon.n);
        say(f, "\t");
        escaped(f, pros.s, pros.n);
        if (o.ttp && phon.n && pros.n) {
            wait_idle(stderr);
            if (api.GetPros(g_channel, n_pars, pars, (uint32_t)phon.n, phon.s, (uint32_t)pros.n, pros.s, &durations,
                            &pitches) ||
                !durations || !pitches)
                durations = NULL;
            for (i = 0; durations && i < phon.n; ++i) say(f, i ? " %d" : "\t%d", (int32_t)durations[i]);
            for (i = 0; durations && i < phon.n; ++i) say(f, i ? " %u" : "\t%u", pitches[i]);
        }
        say(f, "\n");
        free(phon.s);
        free(pros.s);
        ++lines;
    }
    fclose(f);
    printf("%zu lines\n", lines);
    return 0;
}

/* ---- the settings ---- */

static int remove_one(const char *path, const struct stat *st, int kind, struct FTW *at)
{
    (void)st;
    (void)kind;
    (void)at;
    return remove(path);
}

static int isolate(char *folder, size_t size)
{
    char path[4200];
    FILE *f;
    size_t k;
    if (o.settings_dir) {
        if (!realpath(o.settings_dir, path) && (mkdir(o.settings_dir, 0700) || !realpath(o.settings_dir, path))) return 0;
        snprintf(folder, size, "%s", path);
    } else {
        const char *const tmp = getenv("TMPDIR");
        snprintf(folder, size, "%s/orpheus_harness_XXXXXX", tmp && tmp[0] ? tmp : "/tmp");
        if (!mkdtemp(folder)) return 0;
    }
    setenv("XDG_CONFIG_HOME", folder, 1);
    if (!o.n_reg) return 1;
    snprintf(path, sizeof path, "%s/openorpheus", folder);
    mkdir(path, 0700);
    snprintf(path, sizeof path, "%s/openorpheus/settings.conf", folder);
    f = fopen(path, "w");
    if (!f) return 0;
    for (k = 0; k < o.n_reg; ++k) fprintf(f, "%s = %s\n", o.reg[k].name, o.reg[k].value);
    return fclose(f) == 0;
}

int main(int argc, char **argv)
{
    char folder[4200];
    TTSVERSIONINFO ver = {0, 0, 0};
    TTSWAVEFORMAT wf;
    int32_t e;
    int rc = 0;
    if (!parse_args(argc, argv)) {
        fprintf(stderr, "usage: orpheus_harness --dll LIBRARY --list\n"
                        "       orpheus_harness --dll LIBRARY (--voice-uid UID | --lang CODE --voice N)\n"
                        "                       (--text T | --text-file F) --out FILE.wav [--ttp] [--pts]\n"
                        "                       [--param NAME=VALUE ...] [--param-at POS:NAME=VALUE ...]\n"
                        "                       [--reg NAME=VALUE ...] [--repeat N] [--open-time S | --real-time]\n"
                        "                       [--settings-dir DIR | --keep-settings] [--ttp-lines]\n"
                        "see the comments at the top of linux_harness.c and harness.cpp\n");
        return 1;
    }
    /* before the library is there: it asks for the folder as its engine starts */
    if (!isolate(folder, sizeof folder)) { fprintf(stderr, "cannot make the settings folder\n"); return 3; }
    if (!load_api(o.dll)) return 2;
    e = api.StartUp();
    if (e) { fprintf(stderr, "TTSStartUp: %s\n", error_name(e)); return 3; }
    e = api.Version(&ver);
    printf("engine version %u.%02u flags %#x (%s)\n", ver.VerMaj, ver.VerMin, ver.Flags, error_name(e));

    g_fix_time = !o.real_time;
    e = api.Open(&g_channel, TTSM_CALLBACK, on_audio);
    g_fix_time = 0;
    if (e) { fprintf(stderr, "TTSOpen: %s\n", error_name(e)); api.CloseDown(); return 3; }
    memset(&wf, 0, sizeof wf);
    api.GetWaveFormat(g_channel, &wf);
    api.GetLangs(&g_n_langs, &g_langs);
    api.DescParams(g_channel, &g_n_desc, &g_desc);

    if (o.list) list(&wf);
    else rc = o.ttp_lines ? ttp_lines() : speak(&wf, &ver);

    api.Close(g_channel);
    api.CloseDown();
    if (!o.settings_dir) {
        if (o.keep_settings)
            printf("settings folder kept: %s\n", folder);
        else
            nftw(folder, remove_one, 16, FTW_DEPTH | FTW_PHYS);
    }
    return rc;
}
