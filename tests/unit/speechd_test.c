/*
 * speechd_test.c - checks the Speech Dispatcher module's choices of voice
 * (platform/linux/speechd/voices.c) and what it makes of a message (text.c),
 * with the engine's own list of voices. Linux only: no sound, a second.
 *
 *     LANG=en_US.UTF-8 build/linux/speechd_test
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <locale.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine/globals.h"
#include "linux_platform.h"
#include "module.h"

void sd_send(const char *format, ...) { (void)format; }
void sd_send_bytes(const void *data, size_t n) { (void)data; (void)n; }
void sd_log(const char *format, ...) { (void)format; }

static int g_failed, g_checks;

static uint32_t OO_STDCALL no_audio(uint32_t channel, int16_t *pcm, uint32_t n, oo_mark *marks, uint32_t n_marks)
{
    (void)channel; (void)pcm; (void)n; (void)marks; (void)n_marks;
    return 0;
}

/* the voice for a client's settings, against its name and language's number */
static void voice(const char *language, const char *name, const char *type, int number, const char *expected)
{
    const sd_voice *const v = sd_voice_choose(language, name, type);
    const int ok = v && v->language == number && (!expected || !strcmp(v->name, expected));
    ++g_checks;
    if (!ok) ++g_failed;
    printf("%s  %s, %s, %s: %s (%d)\n", ok ? "pass" : "FAIL", language ? language : "no language",
           name ? name : "no name", type ? type : "no type", v ? v->name : "none", v ? v->language : 0);
}

static void listed(const char *system, int number, const char *expected)
{
    const char *got;
    setenv("LANG", system, 1);
    got = sd_language_listed(number);
    ++g_checks;
    if (strcmp(got, expected)) {
        ++g_failed;
        printf("FAIL  %d is listed as %s, not %s, with %s\n", number, got, expected, system);
    }
    setenv("LANG", "en_US.UTF-8", 1);
}

static void language(const char *tag, int expected)
{
    const int got = sd_language_match(tag);
    ++g_checks;
    if (got != expected) {
        ++g_failed;
        printf("FAIL  %s is %d, not %d\n", tag, got, expected);
    }
}

/* A message written out: its text, each parameter's change as <kind=value> at
 * its place (but those every message starts with), and its actions. */
static void message(sd_type type, const char *data, const char *expected, void (*with)(sd_settings *))
{
    sd_settings s;
    sd_utterance *u;
    char out[4096] = "";
    uint32_t at, p = 0, a;
    int ok;
    memset(&s, 0, sizeof s);
    s.volume = 100;
    strcpy(s.language, "en-US");
    if (with) with(&s);
    u = sd_utterance_new(data, type, &s, 100);
    if (u)
        for (at = 0; at <= u->count; ++at) {
            const size_t n = strlen(out);
            for (; p < u->n_params && u->params[p].text_index == at; ++p) {
                if (p < 7) continue;
                sprintf(out + strlen(out), "<%d=%d>", (int)u->params[p].kind, (int)u->params[p].value);
                if (u->params[p].kind == P_MARK)
                    for (a = 0; a < u->n_actions; ++a)
                        if (u->actions[a].group == (uint32_t)u->params[p].value)
                            sprintf(out + strlen(out), "[%s%.0d]",
                                    u->actions[a].kind == SD_MARK ? u->actions[a].name
                                    : u->actions[a].kind == SD_END ? "end" : "break ",
                                    u->actions[a].ms);
            }
            (void)n;
            if (at < u->count) {
                uint16_t c[3] = {u->text[at], 0, 0};
                if (c[0] >= 0xD800 && c[0] < 0xDC00) c[1] = u->text[++at];
                oo_linux_to_utf8(c, out + strlen(out), 8);
            }
        }
    ok = !strcmp(out, expected);
    ++g_checks;
    if (!ok) ++g_failed;
    printf("%s  %s\n", ok ? "pass" : "FAIL", data);
    if (!ok) printf("      got  %s\n      not  %s\n", out, expected);
    sd_utterance_free(u);
}

static void spelled(sd_settings *s) { s->spelling = 1; }
static void capitals(sd_settings *s) { s->capitals = SD_CAPITALS_SPELL; }
static void beeps(sd_settings *s) { s->capitals = SD_CAPITALS_ICON; }
static void spelled_capitals(sd_settings *s) { s->spelling = 1; s->capitals = SD_CAPITALS_SPELL; }
static void french_capitals(sd_settings *s) { strcpy(s->language, "fr-FR"); spelled_capitals(s); }

int main(void)
{
    uint32_t channel = 0;
    int k;
    setlocale(LC_CTYPE, "C.UTF-8");
    setenv("LANG", "en_US.UTF-8", 1);
    unsetenv("LC_ALL");
    unsetenv("LC_MESSAGES");
    oo_engine_load();
    if (oo_tts_open(&channel, 1, no_audio) || !sd_voices_load(channel)) {
        printf("FAIL  the engine did not start\n");
        return 1;
    }
    for (k = 0; k < sd_voices_count(); ++k) {
        const sd_voice *const v = sd_voices_get(k);
        ++g_checks;
        if (strcmp(sd_language_tag(v->language), "none") && sd_language_match(sd_language_tag(v->language)) == v->language) continue;
        ++g_failed;
        printf("FAIL  language %d has no tag of its own\n", v->language);
    }

    language("en", 1);
    language("en-us", 1);
    language("en_US.UTF-8", 1);
    language("en-CA", 1);
    language("en-GB", 44);
    language("en-gb-scotland", 44);
    language("en-AU", 44);
    language("es", 34);
    language("es-ES", 34);
    language("es-MX", 52);
    language("es-419", 52);
    language("es_AR.UTF-8", 52);
    language("pt", 55);
    language("pt-BR", 55);
    language("pt-PT", 351);
    language("pt-AO", 351);
    language("nb", 47);
    language("nn-NO", 47);
    language("no", 47);
    language("zh", 86);
    language("cmn", 86);
    language("zh-TW", 86);
    language("zh-Hant-HK", 10086);
    language("zh-yue", 10086);
    language("yue", 10086);
    language("de-AT", 49);
    language("fr-CA", 33);
    language("hi", 91);
    language("cy", 10044);
    language("ms", 60);
    language("lt", 370);
    language("ja", 0);
    language("fil", 0);
    language("e", 0);
    language("", 0);
    language("C", 0);
    language("averylonglanguagename-US", 0);
    setenv("LANG", "es_MX.UTF-8", 1);
    language("es", 52);
    language("en", 1);
    setenv("LANG", "en_GB.UTF-8", 1);
    language("en", 44);
    setenv("LANG", "en_US.UTF-8", 1);

    listed("en_US.UTF-8", 1, "en-US");
    listed("en_US.UTF-8", 52, "es-419");
    listed("es_MX.UTF-8", 52, "es-MX");
    listed("es_MX.UTF-8", 34, "es-ES");
    listed("en_AU.UTF-8", 44, "en-AU");
    listed("en_AU.UTF-8", 1, "en-US");
    listed("no_NO.UTF-8", 47, "no-NO");
    listed("C.UTF-8", 1, "en-US");
    listed("ja_JP.UTF-8", 1, "en-US");

    /* what a client gets without asking, and Speech Dispatcher's kinds */
    voice(NULL, NULL, NULL, 1, NULL);
    voice("en-US", NULL, "male1", 1, "Synthetic Dave");
    voice("en-US", NULL, "female1", 1, NULL);
    voice("en-GB", NULL, "male1", 44, "Alan");
    voice("en-GB", NULL, "female1", 44, "Carol");
    voice("fr", NULL, "male1", 33, NULL);
    voice("ja", NULL, "male1", 1, "Synthetic Dave"); /* no such language: the system's */
    for (k = 0; k < 8; ++k) {
        static const char *const types[] = {"male1", "male2", "male3", "female1", "female2", "female3", "child_male", "child_female"};
        voice("de-DE", NULL, types[k], 49, NULL);
    }
    voice("en-US", NULL, "robot", 1, "Synthetic Dave");
    /* names, in and out of their language */
    voice("en-US", "Synthetic Dave", NULL, 1, "Synthetic Dave");
    voice("en-US", "synthetic dave", NULL, 1, "Synthetic Dave");
    voice("en-GB", "Synthetic Dave", NULL, 44, NULL); /* the language changed: its voice there */
    voice("en-US", "Carol", NULL, 44, "Carol");       /* the name changed: the voice asked for */
    voice("en-US", "Carol", "female1", 44, "Carol");  /* the same pair again */
    voice("fr-FR", "Carol", "female1", 33, NULL);
    voice("en-US", "Nobody", "male1", 1, "Synthetic Dave");
    voice("ja", "Carol", NULL, 44, "Carol");

    message(SD_TEXT, "<speak>Hi.</speak>", "Hi.<14=100>[end]", NULL);
    message(SD_TEXT, "Hi <b> & co", "Hi <b> & co<14=100>[end]", NULL); /* no SSML: as it is */
    message(SD_TEXT, "<speak>a &lt;b&gt; &amp;amp; &#65;&#x42; &bad; c</speak>", "a <b> &amp; AB &bad; c<14=100>[end]", NULL);
    message(SD_TEXT, "<speak>1 < 2 > 0</speak>", "1 < 2 > 0<14=100>[end]", NULL);
    message(SD_TEXT, "<?xml version='1.0'?><speak version=\"1.0\" xml:lang='en-US'>Hi<!-- no --><![CDATA[<x>]]></speak>",
            "Hi<x><14=100>[end]", NULL);
    message(SD_TEXT, "<speak><mark name='a'/><mark name=\"b\"/>One<mark name='c>'/> two</speak>",
            "<14=100>[a][b]One<14=101>[c>] two<14=102>[end]", NULL);
    message(SD_TEXT, "<speak>One<break time='1.5s'/><break time='20ms'/><break/><break strength='none'/>two</speak>",
            "One<14=100>[break 1500][break 20][break 250]two<14=101>[end]", NULL);
    message(SD_TEXT, "<speak>a <say-as interpret-as='characters'>cat</say-as> b</speak>",
            "a <2=3>cat<2=0> b<14=100>[end]", NULL);
    message(SD_TEXT, "<speak><p><emphasis>One</emphasis> <prosody rate='2'>two</prosody></p></speak>",
            "One two<14=100>[end]", NULL);
    message(SD_TEXT, "<speak>One\r\ntwo\n\nthree\tfour</speak>", "One two \nthree four<14=100>[end]", NULL);
    message(SD_TEXT, "<speak>\xF0\x9F\x98\x80 \xC3\xB1 \xFF</speak>", "\xF0\x9F\x98\x80 \xC3\xB1 \xC3\xBF<14=100>[end]", NULL);
    message(SD_TEXT, "<speak>cat</speak>", "<2=3>cat<14=100>[end]", spelled);
    message(SD_TEXT, "<speak>The Cat iPhone</speak>", "capital The capital Cat iPhone<14=100>[end]", capitals);
    message(SD_TEXT, "<speak>The cat</speak>", "<13=0>The cat<14=100>[end]", beeps);
    message(SD_TEXT, "<speak>aB</speak>", "<2=3>a<2=0>capital <2=3>B<14=100>[end]", spelled_capitals);
    message(SD_TEXT, "<speak>aB</speak>", "<2=3>aB<2=0> majuscule <2=3><14=100>[end]", french_capitals);
    message(SD_CHAR, "a", "<2=3>a<14=100>[end]", NULL);
    message(SD_CHAR, "A", "<2=3><2=0>capital <2=3>A<14=100>[end]", capitals);
    message(SD_CHAR, "&", "<2=3>&<14=100>[end]", NULL);
    message(SD_CHAR, " ", "space<14=100>[end]", NULL);
    message(SD_KEY, "a", "<2=3>a<14=100>[end]", NULL);
    message(SD_KEY, "control_alt_a", "control alt <2=3>a<14=100>[end]", NULL);
    message(SD_KEY, "shift_Return", "shift Return<14=100>[end]", NULL);
    message(SD_KEY, "underscore", "<2=3>_<14=100>[end]", NULL);
    message(SD_KEY, "_", "<2=3>_<14=100>[end]", NULL);
    message(SD_ICON, "message", "<13=0> <14=100>[end]", NULL);

    oo_tts_close(channel);
    oo_tts_close_down();
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
