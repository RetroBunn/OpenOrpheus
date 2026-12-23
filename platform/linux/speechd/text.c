/*
 * text.c - a message of Speech Dispatcher's as the engine takes it: UTF-16
 * text, the parameters' changes at their places in it, and index marks for
 * what is to happen when the sound gets there.
 *
 * The server sends text as SSML: it wraps plain text in <speak>, writes <, >
 * and & as entities, and puts a mark of its own after each sentence, by which
 * it pauses. Orca puts one before each word. Here the marks, breaks, say-as and
 * changes of language are read, and any other element's text is read out.
 *
 * The engine keeps the last change of a parameter at any one place, so
 * everything that happens at one place shares one index mark (as the NVDA
 * driver does, docs/nvda.md).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wctype.h>

#include "module.h"

#define SPELL 3        /* parameter 2: letters and digits one at a time */
#define MAX_DEPTH 64   /* SSML elements within one another */
#define MAX_BREAK 60000

typedef struct builder {
    sd_utterance *u;
    const sd_settings *set;
    const sd_voice *voice, *user;
    uint32_t next_group;
    int open_group;       /* the last action's index mark is at this place still */
    uint32_t group_at;
    int spelling;
    uint32_t before;      /* the last character, for where words start */
    int newline;          /* a line ended, and only spaces came since */
} builder;

static int grow(void **p, uint32_t *room, uint32_t need, size_t size)
{
    uint32_t more = *room ? *room : 32;
    void *q;
    if (need <= *room) return 1;
    while (more < need) more *= 2;
    q = realloc(*p, more * size);
    if (!q) return 0;
    *p = q;
    *room = more;
    return 1;
}

static void param(builder *b, int32_t kind, int32_t value)
{
    sd_utterance *const u = b->u;
    if (!grow((void **)&u->params, &u->params_room, u->n_params + 1, sizeof *u->params)) {
        u->failed = 1;
        return;
    }
    u->params[u->n_params].text_index = u->count;
    u->params[u->n_params].phon_index = 0;
    u->params[u->n_params].kind = kind;
    u->params[u->n_params].value = value;
    ++u->n_params;
}

static void action(builder *b, sd_action_kind kind, int ms, const char *name, size_t length)
{
    sd_utterance *const u = b->u;
    sd_action *a;
    if (!grow((void **)&u->actions, &u->actions_room, u->n_actions + 1, sizeof *u->actions)) {
        u->failed = 1;
        return;
    }
    if (!b->open_group || b->group_at != u->count) {
        param(b, P_MARK, (int32_t)b->next_group++);
        b->open_group = 1;
        b->group_at = u->count;
    }
    a = &u->actions[u->n_actions++];
    a->group = b->next_group - 1;
    a->kind = kind;
    a->ms = ms;
    a->name = NULL;
    if (name) {
        a->name = (char *)malloc(length + 1);
        if (!a->name) {
            u->failed = 1;
            return;
        }
        memcpy(a->name, name, length);
        a->name[length] = 0;
    }
}

static void unit(builder *b, uint16_t c)
{
    sd_utterance *const u = b->u;
    if (!grow((void **)&u->text, &u->room, u->count + 1, sizeof *u->text)) {
        u->failed = 1;
        return;
    }
    u->text[u->count++] = c;
}

static void put(builder *b, uint32_t c)
{
    if (c >= 0x10000) {
        unit(b, (uint16_t)(0xD800 + ((c - 0x10000) >> 10)));
        unit(b, (uint16_t)(0xDC00 + ((c - 0x10000) & 0x3FF)));
    } else {
        unit(b, (uint16_t)c);
    }
}

/* the next character of UTF-8 text, a byte that is none as itself */
static uint32_t utf8_next(const char **s, const char *end)
{
    const unsigned char *const p = (const unsigned char *)*s;
    const int more = p[0] < 0xC2 ? 0 : p[0] < 0xE0 ? 1 : p[0] < 0xF0 ? 2 : p[0] < 0xF5 ? 3 : 0;
    uint32_t c = p[0];
    int k;
    if (more) c &= 0x3Fu >> more;
    for (k = 1; k <= more; ++k) {
        if (*s + k >= end || (p[k] & 0xC0) != 0x80) {
            ++*s;
            return p[0];
        }
        c = c << 6 | (p[k] & 0x3Fu);
    }
    *s += more + 1;
    return c;
}

static void put_words(builder *b, const char *s)
{
    const char *const end = s + strlen(s);
    while (s < end) put(b, utf8_next(&s, end));
}

/* ---- the voice and its settings ---- */

static int32_t scaled(double v, int least, int most)
{
    const long n = lround(v);
    return (int32_t)(n < least ? least : n > most ? most : n);
}

/* From a tenth of the normal speed to ten times it, in even steps of ratio:
 * all of the engine's range, 0 the normal speed. */
static int32_t speed_of(int rate) { return scaled(100 * pow(10, rate / 100.0), 10, 1000); }

/* From 50 to 500 Hz, all of the engine's range, in even steps of ratio on each
 * side of 0, the voice's own pitch. */
static int32_t pitch_of(const sd_voice *v, int pitch)
{
    const double own = v->pitch;
    return scaled(pitch < 0 ? own * pow(own / 50, pitch / 100.0) : own * pow(500 / own, pitch / 100.0), 50, 500);
}

/* From level to as lively as there is, 0 the voice's own way. */
static int32_t prosody_of(const sd_voice *v, int range)
{
    const double own = v->prosody;
    return scaled(range < 0 ? own * (100 + range) / 100 : own + (100 - own) * range / 100, 0, 100);
}

static void set_voice(builder *b, const sd_voice *v)
{
    b->voice = v;
    param(b, P_LANGUAGE, v->language_index);
    param(b, P_VOICE, v->index);
    /* after the voice, which sets its own */
    param(b, P_PITCH, pitch_of(v, b->set->pitch));
    param(b, P_PROSODY_SCALE, prosody_of(v, b->set->pitch_range));
}

static void set_spelling(builder *b, int on)
{
    if (b->spelling == on) return;
    b->spelling = on;
    param(b, P_SPELLING, on ? SPELL : 0);
}

/* ---- characters ---- */

static int is_letter(uint32_t c) { return c > 0x7F ? iswalpha((wint_t)c) != 0 : (c | 32) >= 'a' && (c | 32) <= 'z'; }
static int is_capital(uint32_t c) { return c > 0x7F ? iswupper((wint_t)c) != 0 : c >= 'A' && c <= 'Z'; }

/* A character of the text. A capital that starts a word, or any while letters
 * are read one at a time, is announced as the client asked: with the word for
 * it, or with the engine's own beep. */
static void character(builder *b, uint32_t c)
{
    const sd_words *words;
    if (c == '\r') return;
    if (c == '\n') {
        /* one line's end is a space, as text is often broken into lines; an
         * empty line ends what is before it */
        c = b->newline ? '\n' : ' ';
        b->newline = 1;
    } else if (c < ' ' || c == 0x7F) {
        c = ' ';
    } else if (c != ' ') {
        b->newline = 0;
    }
    if (b->set->capitals != SD_CAPITALS_NONE && is_capital(c) && (b->spelling || !is_letter(b->before))) {
        if (b->set->capitals == SD_CAPITALS_ICON) {
            param(b, P_SOUND, 0);
        } else {
            const int spelling = b->spelling;
            words = sd_language_words(b->voice->language);
            if (words->after) {
                if (spelling) {
                    put(b, c);
                    set_spelling(b, 0);
                    put(b, ' ');
                    put_words(b, words->capital);
                    put(b, ' ');
                    set_spelling(b, 1);
                    b->before = ' ';
                    return;
                }
            }
            set_spelling(b, 0);
            put_words(b, words->capital);
            put(b, ' ');
            set_spelling(b, spelling);
        }
    }
    put(b, c);
    b->before = c;
}

/* ---- SSML ---- */

/* an entity at s, after its &: its character, and s after its ; */
static int entity(const char **s, const char *end, uint32_t *c)
{
    static const struct {
        const char *name;
        uint32_t c;
    } names[] = {{"lt;", '<'}, {"gt;", '>'}, {"amp;", '&'}, {"quot;", '"'}, {"apos;", '\''}, {"nbsp;", 0xA0}};
    size_t k;
    for (k = 0; k < sizeof names / sizeof names[0]; ++k) {
        const size_t n = strlen(names[k].name);
        if ((size_t)(end - *s) >= n && !memcmp(*s, names[k].name, n)) {
            *c = names[k].c;
            *s += n;
            return 1;
        }
    }
    if (*s < end && **s == '#') {
        const char *p = *s + 1;
        const int hex = p < end && (*p == 'x' || *p == 'X');
        uint32_t v = 0;
        int digits = 0;
        if (hex) ++p;
        for (; p < end && *p != ';'; ++p, ++digits) {
            const char d = (char)(*p | 32);
            const int n = *p >= '0' && *p <= '9' ? *p - '0' : hex && d >= 'a' && d <= 'f' ? d - 'a' + 10 : -1;
            if (n < 0 || v > 0x10FFFF) return 0;
            v = v * (hex ? 16 : 10) + (uint32_t)n;
        }
        if (p < end && digits && v && v <= 0x10FFFF && (v < 0xD800 || v > 0xDFFF)) {
            *c = v;
            *s = p + 1;
            return 1;
        }
    }
    return 0;
}

/* an attribute's value in a tag, entities read, 0 when it has none by the name */
static int attribute(const char *s, const char *end, const char *name, char *out, size_t size)
{
    const size_t length = strlen(name);
    while (s < end) {
        const char *key, *key_end, *value;
        char quote;
        size_t n = 0;
        while (s < end && strchr(" \t\r\n/", *s)) ++s;
        key = s;
        while (s < end && !strchr(" \t\r\n=", *s)) ++s;
        key_end = s;
        while (s < end && strchr(" \t\r\n", *s)) ++s;
        if (s >= end || *s != '=') {
            if (s == key) return 0;
            continue;
        }
        ++s;
        while (s < end && strchr(" \t\r\n", *s)) ++s;
        if (s >= end || (*s != '"' && *s != '\'')) return 0;
        quote = *s++;
        value = s;
        while (s < end && *s != quote) ++s;
        if ((size_t)(key_end - key) == length && !strncasecmp(key, name, length)) {
            while (value < s && n + 5 < size) {
                uint32_t c;
                if (*value != '&') {
                    out[n++] = *value++;
                    continue;
                }
                ++value;
                if (!entity(&value, s, &c)) {
                    out[n++] = '&';
                } else if (c < 0x80) {
                    out[n++] = (char)c;
                } else if (c < 0x800) {
                    out[n++] = (char)(0xC0 | c >> 6);
                    out[n++] = (char)(0x80 | (c & 0x3F));
                } else if (c < 0x10000) {
                    out[n++] = (char)(0xE0 | c >> 12);
                    out[n++] = (char)(0x80 | (c >> 6 & 0x3F));
                    out[n++] = (char)(0x80 | (c & 0x3F));
                } else {
                    out[n++] = (char)(0xF0 | c >> 18);
                    out[n++] = (char)(0x80 | (c >> 12 & 0x3F));
                    out[n++] = (char)(0x80 | (c >> 6 & 0x3F));
                    out[n++] = (char)(0x80 | (c & 0x3F));
                }
            }
            out[n] = 0;
            return 1;
        }
        if (s < end) ++s;
    }
    return 0;
}

/* a break's length: its time, or its strength's */
static int break_ms(const char *s, const char *end)
{
    static const struct {
        const char *name;
        int ms;
    } strengths[] = {{"none", 0}, {"x-weak", 50}, {"weak", 100}, {"medium", 250}, {"strong", 500}, {"x-strong", 1000}};
    char value[32];
    size_t k;
    if (attribute(s, end, "time", value, sizeof value)) {
        char *unit_at;
        double v = strtod(value, &unit_at);
        if (!strcasecmp(unit_at, "s")) v *= 1000;
        return v > 0 ? v > MAX_BREAK ? MAX_BREAK : (int)v : 0;
    }
    if (attribute(s, end, "strength", value, sizeof value))
        for (k = 0; k < sizeof strengths / sizeof strengths[0]; ++k)
            if (!strcasecmp(value, strengths[k].name)) return strengths[k].ms;
    return 250;
}

typedef struct element {
    char name[16];
    const sd_voice *voice; /* as they were before it */
    int spelling;
} element;

static void ssml(builder *b, const char *s, const char *end)
{
    element stack[MAX_DEPTH];
    int depth = 0;

    while (s < end) {
        const char *tag, *stop;
        char name[16], value[256];
        size_t n;
        int closing, alone;
        uint32_t c;

        if (*s == '&') {
            ++s;
            character(b, entity(&s, end, &c) ? c : '&');
            continue;
        }
        if (*s != '<' || s + 1 == end || !(((s[1] | 32) >= 'a' && (s[1] | 32) <= 'z') || strchr("/!?", s[1]))) {
            character(b, utf8_next(&s, end));
            continue;
        }
        if (end - s >= 4 && !memcmp(s, "<!--", 4)) {
            for (s += 4; s < end && (end - s < 3 || memcmp(s, "-->", 3)); ++s) {
            }
            s = end - s < 3 ? end : s + 3;
            continue;
        }
        if (end - s >= 9 && !memcmp(s, "<![CDATA[", 9)) {
            for (s += 9; s < end && (end - s < 3 || memcmp(s, "]]>", 3));) character(b, utf8_next(&s, end));
            s = end - s < 3 ? end : s + 3;
            continue;
        }
        /* the tag's end, past any > within quotes */
        tag = ++s;
        for (stop = tag; stop < end && *stop != '>'; ++stop)
            if (*stop == '"' || *stop == '\'') {
                const char *const q = (const char *)memchr(stop + 1, *stop, (size_t)(end - stop - 1));
                if (q) stop = q;
            }
        s = stop < end ? stop + 1 : end;
        if (*tag == '?' || *tag == '!') continue;
        closing = *tag == '/';
        if (closing) ++tag;
        alone = stop > tag && stop[-1] == '/';
        for (n = 0; tag < stop && !strchr(" \t\r\n/", *tag); ++tag)
            if (n + 1 < sizeof name) name[n++] = *tag;
        name[n] = 0;

        if (closing) {
            /* back to how it was before the element, and those left open in it */
            int k = depth;
            while (k > 0 && strcasecmp(stack[k - 1].name, name)) --k;
            if (!k) continue;
            depth = k - 1;
            set_spelling(b, stack[depth].spelling);
            if (stack[depth].voice != b->voice) set_voice(b, stack[depth].voice);
            continue;
        }
        if (!strcasecmp(name, "mark")) {
            if (attribute(tag, stop, "name", value, sizeof value)) action(b, SD_MARK, 0, value, strlen(value));
            continue; /* the mark and the break have nothing in them */
        }
        if (!strcasecmp(name, "break")) {
            const int ms = break_ms(tag, stop);
            if (ms) action(b, SD_BREAK, ms, NULL, 0);
            continue;
        }
        if (alone || depth == MAX_DEPTH) continue;
        strcpy(stack[depth].name, name);
        stack[depth].voice = b->voice;
        stack[depth].spelling = b->spelling;
        ++depth;
        if (!strcasecmp(name, "say-as")) {
            if (attribute(tag, stop, "interpret-as", value, sizeof value) &&
                (!strcasecmp(value, "characters") || !strcasecmp(value, "spell-out") || !strcasecmp(value, "verbatim") ||
                 !strcasecmp(value, "tts:char") || !strcasecmp(value, "tts:digits") || !strcasecmp(value, "digits")))
                set_spelling(b, 1);
        } else if (attribute(tag, stop, "xml:lang", value, sizeof value)) {
            const int language = sd_language_match(value);
            if (language && language != b->voice->language) set_voice(b, sd_voice_in(b->user, language));
        }
    }
}

/* ---- the message ---- */

/* A key's name: "control_a" is said "control a", its last letter by its name. */
static void key(builder *b, const char *s, const char *end)
{
    static const struct {
        const char *name, *said;
    } names[] = {{"underscore", "_"}, {"double-quote", "\""}};
    size_t k;
    if (end - s == 1) set_spelling(b, 1);
    for (k = 0; k < sizeof names / sizeof names[0]; ++k)
        if ((size_t)(end - s) == strlen(names[k].name) && !memcmp(s, names[k].name, (size_t)(end - s))) {
            set_spelling(b, 1);
            put_words(b, names[k].said);
            return;
        }
    while (s < end) {
        uint32_t c = utf8_next(&s, end);
        if (c == '_' && s < end) {
            const char *after = s;
            character(b, ' ');
            utf8_next(&after, end);
            if (after == end) set_spelling(b, 1);
        } else {
            character(b, c);
        }
    }
}

sd_utterance *sd_utterance_new(const char *data, sd_type type, const sd_settings *set, uint32_t first)
{
    const char *end = data + strlen(data);
    const char *s = data;
    builder b;

    memset(&b, 0, sizeof b);
    b.set = set;
    b.next_group = first;
    b.before = ' ';
    b.user = sd_voice_choose(set->language[0] ? set->language : NULL, set->name[0] ? set->name : NULL,
                             set->type[0] ? set->type : NULL);
    if (!b.user) return NULL;
    b.u = (sd_utterance *)calloc(1, sizeof *b.u);
    if (!b.u) return NULL;
    set_voice(&b, b.user);
    param(&b, P_SPEED, speed_of(set->rate));
    param(&b, P_VOLUME, scaled((set->volume + 100) / 2.0, 0, 100));
    param(&b, P_SPELLING, 0);

    while (end > s && (end[-1] == '\n' || end[-1] == '\r')) --end;
    switch (type) {
    case SD_TEXT:
        if (set->spelling) set_spelling(&b, 1);
        while (s < end && strchr(" \t\r\n", *s)) ++s;
        if (end - s >= 6 && (!memcmp(s, "<speak", 6) || !memcmp(s, "<?xml", 5)))
            ssml(&b, s, end);
        else
            for (s = data; s < end;) character(&b, utf8_next(&s, end));
        break;
    case SD_CHAR:
        if (end - s == 1 && *s == ' ') {
            put_words(&b, sd_language_words(b.voice->language)->space);
            break;
        }
        set_spelling(&b, 1);
        while (s < end) character(&b, utf8_next(&s, end));
        break;
    case SD_KEY:
        if (end - s == 1 && *s == ' ')
            put_words(&b, sd_language_words(b.voice->language)->space);
        else
            key(&b, s, end);
        break;
    case SD_ICON:
        /* a sound the client has no file for: the engine's beep */
        param(&b, P_SOUND, 0);
        put(&b, ' ');
        break;
    }
    action(&b, SD_END, 0, NULL, 0);
    if (b.u->failed) {
        sd_utterance_free(b.u);
        return NULL;
    }
    return b.u;
}

void sd_utterance_free(sd_utterance *u)
{
    uint32_t k;
    if (!u) return;
    for (k = 0; k < u->n_actions; ++k) free(u->actions[k].name);
    free(u->actions);
    free(u->params);
    free(u->text);
    free(u);
}
