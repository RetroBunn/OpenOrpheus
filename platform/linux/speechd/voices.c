/*
 * voices.c - the engine's voices as Speech Dispatcher's clients ask for them:
 * by a language's tag, by a name, or by one of its eight kinds.
 *
 * A name is only sure within a language: Dave is Greek, Finnish, Polish and
 * Mandarin. The server gives the module the name and the language, so the two
 * are read together. Every client's settings come with each of its messages,
 * the last one's too if they have not changed.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "module.h"

#include "engine/voicedata.h"
#include "linux_platform.h"

#define VOICE_DEFAULT 0x1000 /* a voice's flags */
#define FIRST_VOICE 0x0200   /* the first formant voice (0 in Finnish) */
#define SECOND_VOICE 0x2000  /* the second */
#define OWN_VOICE 0x8000     /* from here on, voices a user made */

/* Each language's tag with the country most of its speakers' systems name, by
 * which clients match a voice to the system's language, and its words. */
static const struct {
    int language;
    const char *tag;
    sd_words words;
} LANGUAGES[] = {
    {1, "en-US", {"capital", 0, "space"}},
    {30, "el-GR", {"κεφαλαίο", 0, "κενό"}},
    {31, "nl-NL", {"hoofdletter", 0, "spatie"}},
    {33, "fr-FR", {"majuscule", 1, "espace"}},
    {34, "es-ES", {"mayúscula", 1, "espacio"}},
    {36, "hu-HU", {"nagy", 0, "szóköz"}},
    {38, "hr-HR", {"veliko", 0, "razmak"}},
    {39, "it-IT", {"maiuscola", 1, "spazio"}},
    {40, "ro-RO", {"majusculă", 1, "spațiu"}},
    {42, "cs-CZ", {"velké", 0, "mezera"}},
    {44, "en-GB", {"capital", 0, "space"}},
    {45, "da-DK", {"stort", 0, "mellemrum"}},
    {46, "sv-SE", {"stort", 0, "mellanslag"}},
    {47, "nb-NO", {"stor", 0, "mellomrom"}},
    {48, "pl-PL", {"wielkie", 0, "spacja"}},
    {49, "de-DE", {"groß", 0, "Leerzeichen"}},
    {52, "es-419", {"mayúscula", 1, "espacio"}},
    {55, "pt-BR", {"maiúscula", 1, "espaço"}},
    {60, "ms-MY", {"huruf besar", 0, "ruang"}},
    {86, "zh-CN", {"大写", 0, "空格"}},
    {91, "hi-IN", {"कैपिटल", 0, "स्पेस"}},
    {351, "pt-PT", {"maiúscula", 1, "espaço"}},
    {358, "fi-FI", {"iso", 0, "välilyönti"}},
    {370, "lt-LT", {"didžioji", 0, "tarpas"}},
    {10044, "cy-GB", {"priflythyren", 0, "bwlch"}},
    {10086, "zh-HK", {"大寫", 0, "空格"}},
};
enum { N_LANGUAGES = sizeof LANGUAGES / sizeof LANGUAGES[0] };

static sd_voice *g_voices;
static int g_count, g_languages;

/* ---- the list ---- */

/* The engine says the natural voices' gender. The formant voices' it does not:
 * the second one is a woman's in the languages where it has a woman's pitch
 * (Marija, Katka, Isabel, Anne, Megan), and French's Valérie is one of
 * Orpheus 1's. */
static int female(const oo_voice_info *v, int language, int kind)
{
    if (v->f88 == 1) return 1;
    if (v->f88 != 0) return 0;
    return (kind == SECOND_VOICE && v->pitch >= 160) || (language == 33 && kind == 0x4004);
}

int sd_voices_load(uint32_t channel)
{
    const oo_language_rec *languages = NULL;
    int32_t n = 0, k;
    g_count = g_languages = 0;
    if (oo_tts_get_langs(&n, (const void **)&languages) || !languages) return 0;
    for (k = 0; k < n; ++k) {
        oo_voice_info *infos = NULL;
        int32_t count = 0, i;
        sd_voice *more;
        if (oo_tts_get_voices(channel, languages[k].id, &count, &infos) || !infos || count <= 0) continue;
        more = (sd_voice *)realloc(g_voices, (size_t)(g_count + count) * sizeof *more);
        if (!more) break;
        g_voices = more;
        ++g_languages;
        for (i = 0; i < count; ++i) {
            sd_voice *const v = &g_voices[g_count];
            char *p;
            memset(v, 0, sizeof *v);
            v->language = languages[k].id;
            v->language_index = k;
            v->index = i;
            v->kind = (int)(infos[i].uid & 0xFFFF);
            if (!v->kind) v->kind = FIRST_VOICE;
            v->pitch = infos[i].pitch < 50 ? 50 : infos[i].pitch > 500 ? 500 : infos[i].pitch;
            v->prosody = infos[i].prosody_scale < 0 ? 0 : infos[i].prosody_scale > 100 ? 100 : infos[i].prosody_scale;
            v->is_default = (infos[i].flags & VOICE_DEFAULT) != 0;
            v->is_female = female(&infos[i], v->language, v->kind);
            if (oo_linux_to_utf8(infos[i].name, v->name, sizeof v->name) <= 0) continue;
            for (p = v->name; *p; ++p)
                if ((unsigned char)*p < ' ') *p = ' '; /* a tab ends a field of the list */
            ++g_count;
        }
    }
    return g_count;
}

int sd_voices_count(void) { return g_count; }
int sd_voices_languages(void) { return g_languages; }
const sd_voice *sd_voices_get(int k) { return k >= 0 && k < g_count ? &g_voices[k] : NULL; }

/* ---- languages ---- */

const char *sd_language_tag(int language)
{
    int k;
    for (k = 0; k < N_LANGUAGES; ++k)
        if (LANGUAGES[k].language == language) return LANGUAGES[k].tag;
    return "none";
}

const sd_words *sd_language_words(int language)
{
    int k;
    for (k = 0; k < N_LANGUAGES; ++k)
        if (LANGUAGES[k].language == language) return &LANGUAGES[k].words;
    return &LANGUAGES[0].words;
}

static int installed(int language)
{
    int k;
    for (k = 0; k < g_count; ++k)
        if (g_voices[k].language == language) return 1;
    return 0;
}

/* The one asked for, else its near relative, else none. */
static int either(int wanted, int relative) { return installed(wanted) ? wanted : installed(relative) ? relative : 0; }

typedef struct tag_parts {
    char language[9], region[4];
    int cantonese; /* zh-yue */
} tag_parts;

/* "zh-Hant-HK", "en_GB.UTF-8" or "en-gb-scotland": the language, and the
 * first part after it that has a region's form. */
static tag_parts tag_read(const char *tag)
{
    tag_parts t;
    int part = 0;
    memset(&t, 0, sizeof t);
    while (*tag && !strchr(".@: ", *tag)) {
        const size_t n = strcspn(tag, "-_.@: ");
        size_t k;
        char low[9];
        for (k = 0; k < n && k < 8; ++k) low[k] = (char)tolower((unsigned char)tag[k]);
        low[k] = 0;
        if (part == 0)
            strcpy(t.language, n > 8 ? "" : low);
        else if (!strcmp(low, "yue"))
            t.cantonese = 1;
        else if (!t.region[0] && (n == 2 || (n == 3 && isdigit((unsigned char)low[0]))))
            strcpy(t.region, low);
        ++part;
        tag += n;
        if (*tag == '-' || *tag == '_') ++tag;
    }
    return t;
}

/* The system's own language, from the environment Speech Dispatcher runs in. */
static tag_parts system_tag(void)
{
    static const char *const names[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    int k;
    for (k = 0; k < 3; ++k) {
        const char *const e = getenv(names[k]);
        if (e && e[0]) return tag_read(e);
    }
    return tag_read("");
}

static int one_of(const char *region, const char *list)
{
    const char *const at = strstr(list, region);
    return region[0] && at != NULL;
}

int sd_language_match(const char *tag)
{
    tag_parts t;
    int k;
    if (!tag) return 0;
    t = tag_read(tag);
    if (!t.language[0]) return 0;
    if (!t.region[0]) {
        /* a language alone is as the system has it, if that is its language */
        const tag_parts s = system_tag();
        if (!strcmp(s.language, t.language)) strcpy(t.region, s.region);
    }
    if (!strcmp(t.language, "en"))
        return !t.region[0] || one_of(t.region, "us ca ph") ? either(1, 44) : either(44, 1);
    if (!strcmp(t.language, "es")) return !t.region[0] || !strcmp(t.region, "es") ? either(34, 52) : either(52, 34);
    if (!strcmp(t.language, "pt")) return !t.region[0] || !strcmp(t.region, "br") ? either(55, 351) : either(351, 55);
    if (!strcmp(t.language, "yue")) return either(10086, 10086);
    if (!strcmp(t.language, "cmn")) return either(86, 86);
    if (!strcmp(t.language, "zh"))
        return t.cantonese || one_of(t.region, "hk mo") ? either(10086, 10086) : either(86, 86);
    if (!strcmp(t.language, "no") || !strcmp(t.language, "nn")) return either(47, 47);
    for (k = 0; k < N_LANGUAGES; ++k) {
        const size_t n = strcspn(LANGUAGES[k].tag, "-");
        if (strlen(t.language) == n && !strncmp(LANGUAGES[k].tag, t.language, n))
            return either(LANGUAGES[k].language, LANGUAGES[k].language);
    }
    return 0;
}

const char *sd_language_listed(int language)
{
    static char tag[16];
    const tag_parts s = system_tag();
    char *p;
    if (strlen(s.region) < 2) return sd_language_tag(language);
    snprintf(tag, sizeof tag, "%s-%s", s.language, s.region);
    if (sd_language_match(tag) != language) return sd_language_tag(language);
    for (p = strchr(tag, '-'); *p; ++p) *p = (char)toupper((unsigned char)*p);
    return tag;
}

/* The language to speak when a client's has no voice: the system's, else US
 * English, else the first there is. */
static int fallback_language(void)
{
    static const char *const names[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    int k, language = 0;
    for (k = 0; k < 3 && !language; ++k) {
        const char *const e = getenv(names[k]);
        if (e && e[0]) {
            language = sd_language_match(e);
            break;
        }
    }
    if (!language) language = either(1, 44);
    return language ? language : g_count ? g_voices[0].language : 0;
}

/* ---- voices ---- */

static const sd_voice *of_kind(int language, int kind)
{
    int k;
    for (k = 0; k < g_count; ++k)
        if (g_voices[k].language == language && g_voices[k].kind == kind) return &g_voices[k];
    return NULL;
}

static const sd_voice *default_of(int language)
{
    const sd_voice *first = NULL;
    int k;
    for (k = 0; k < g_count; ++k) {
        if (g_voices[k].language != language) continue;
        if (g_voices[k].is_default) return &g_voices[k];
        if (!first) first = &g_voices[k];
    }
    return first;
}

static const sd_voice *first_of(int language, int is_female)
{
    int k;
    for (k = 0; k < g_count; ++k)
        if (g_voices[k].language == language && g_voices[k].is_female == is_female) return &g_voices[k];
    return NULL;
}

/* Speech Dispatcher's kinds. "male1" is what a client that asks for nothing
 * gets, so it is the language's default voice, but for a woman's (UK English's
 * Carol). A woman's voice, where a language has none, is its highest, Orpheus
 * 1's Mike. */
static const sd_voice *of_type(int language, const char *type)
{
    const sd_voice *v = NULL;
    if (!type) type = "";
    if (!strncasecmp(type, "female", 6)) {
        v = of_kind(language, 0x1001);
        if (!v) v = first_of(language, 1);
        if (!v) v = of_kind(language, 0x4007);
    } else if (!strcasecmp(type, "child_female")) {
        v = of_kind(language, 0x4007);
    } else if (!strcasecmp(type, "child_male")) {
        v = of_kind(language, 0x4008);
    } else if (!strcasecmp(type, "male2")) {
        v = of_kind(language, SECOND_VOICE);
        if (v && v->is_female) v = NULL;
        if (!v) v = of_kind(language, 0x4002);
    } else if (!strcasecmp(type, "male3")) {
        v = of_kind(language, 0x4001);
    } else if (!strcasecmp(type, "male1")) {
        v = default_of(language);
        if (v && v->is_female) v = of_kind(language, 0x1000);
        if (!v) v = first_of(language, 0);
    }
    return v ? v : default_of(language);
}

static const sd_voice *named(const char *name, int language)
{
    int k;
    for (k = 0; k < g_count; ++k)
        if ((!language || g_voices[k].language == language) && !strcasecmp(g_voices[k].name, name)) return &g_voices[k];
    return NULL;
}

const sd_voice *sd_voice_in(const sd_voice *v, int language)
{
    const sd_voice *same;
    if (v->language == language) return v;
    same = v->kind < OWN_VOICE ? of_kind(language, v->kind) : NULL;
    return same ? same : default_of(language);
}

const sd_voice *sd_voice_choose(const char *language, const char *name, const char *type)
{
    static char last_language[64], last_name[200], last_type[32];
    static const sd_voice *last;
    const int wanted = sd_language_match(language);
    const sd_voice *v = NULL;
    if (!language) language = "";
    if (!name) name = "";
    if (!type) type = "";
    if (name[0]) type = ""; /* a name says it all */
    if (last && !strcmp(language, last_language) && !strcmp(name, last_name) && !strcmp(type, last_type)) return last;
    if (name[0]) {
        if (wanted) v = named(name, wanted);
        if (!v) {
            /* A name of another language's. When only the language is new, it is
             * what the client changed: the same voice in that language. Otherwise
             * the client asks for the voice, whatever language it left set. */
            v = named(name, 0);
            if (v && wanted && !strcmp(name, last_name)) v = sd_voice_in(v, wanted);
        }
    }
    if (!v) v = of_type(wanted ? wanted : fallback_language(), type);
    snprintf(last_language, sizeof last_language, "%s", language);
    snprintf(last_name, sizeof last_name, "%s", name);
    snprintf(last_type, sizeof last_type, "%s", type);
    last = v;
    return v;
}
