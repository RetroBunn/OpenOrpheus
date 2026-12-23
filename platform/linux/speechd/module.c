/*
 * module.c - sd_openorpheus, OpenOrpheus as an output module of Speech
 * Dispatcher's (0.11 and later), by which Orca and other programs speak on
 * Linux. The server runs it and gives it commands on its standard input, a line
 * each; replies, events and the sound go back on its standard output, and what
 * it writes to its error output is its log.
 *
 * The protocol is the one of the server's own modules (its src/modules, version
 * 0.12), written here anew: none of its code is used, nor its library, which
 * versions before 0.12 lack.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <locale.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "module.h"

#include "engine/openorpheus.h"

/* ---- to the server ---- */

static pthread_mutex_t g_out_lock = PTHREAD_MUTEX_INITIALIZER;

void sd_send_bytes(const void *data, size_t n)
{
    const char *p = (const char *)data;
    pthread_mutex_lock(&g_out_lock);
    while (n) {
        const ssize_t r = write(STDOUT_FILENO, p, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) _exit(0); /* the server is gone */
        p += r;
        n -= (size_t)r;
    }
    pthread_mutex_unlock(&g_out_lock);
}

void sd_send(const char *format, ...)
{
    char line[1024], *all = line;
    va_list ap;
    int n;
    va_start(ap, format);
    n = vsnprintf(line, sizeof line, format, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= sizeof line) {
        all = (char *)malloc((size_t)n + 1);
        if (!all) return;
        va_start(ap, format);
        vsnprintf(all, (size_t)n + 1, format, ap);
        va_end(ap);
    }
    sd_send_bytes(all, (size_t)n);
    if (all != line) free(all);
}

void sd_log(const char *format, ...)
{
    char line[1024];
    va_list ap;
    va_start(ap, format);
    vsnprintf(line, sizeof line, format, ap);
    va_end(ap);
    fprintf(stderr, "OpenOrpheus: %s\n", line);
}

/* ---- from the server ---- */

typedef struct text {
    char *s;
    size_t n, room;
} text;

static int text_add(text *t, const char *s, size_t n)
{
    if (t->n + n + 1 > t->room) {
        const size_t room = (t->n + n + 1) * 2 + 256;
        char *const p = (char *)realloc(t->s, room);
        if (!p) return 0;
        t->s = p;
        t->room = room;
    }
    memcpy(t->s + t->n, s, n);
    t->n += n;
    t->s[t->n] = 0;
    return 1;
}

/* The next line without its end, 0 when the server has closed its side. A NUL
 * in it, which nothing should send, ends it early. */
static int read_line(text *line)
{
    static char buffer[65536];
    static size_t at, have;
    line->n = 0;
    for (;;) {
        const char *end;
        if (at == have) {
            ssize_t r;
            do r = read(STDIN_FILENO, buffer, sizeof buffer);
            while (r < 0 && errno == EINTR);
            if (r <= 0) return 0;
            at = 0;
            have = (size_t)r;
        }
        end = (const char *)memchr(buffer + at, '\n', have - at);
        if (!text_add(line, buffer + at, (end ? (size_t)(end - buffer) : have) - at)) return 0;
        at = end ? (size_t)(end - buffer) + 1 : have;
        if (end) return 1;
    }
}

/* The lines up to a lone dot, one that starts with a dot having two: how many,
 * or -1 when the server is gone. */
static int read_data(text *data)
{
    static text line;
    int lines = 0;
    data->n = 0;
    if (!text_add(data, "", 0)) return -1;
    for (;;) {
        const char *s;
        if (!read_line(&line)) return -1;
        s = line.s;
        if (!strcmp(s, ".")) return lines;
        if (s[0] == '.') ++s;
        if (lines && !text_add(data, "\n", 1)) return -1;
        if (!text_add(data, s, strlen(s))) return -1;
        ++lines;
    }
}

/* ---- the commands ---- */

static sd_settings g_settings = {.volume = 100, .type = "male1"};

static int number(const char *s, int *out)
{
    char *end;
    const long v = strtol(s, &end, 10);
    if (end == s || *end || v < -100 || v > 100) return 0;
    *out = (int)v;
    return 1;
}

static void word(char *out, size_t size, const char *s) { snprintf(out, size, "%s", strcmp(s, "NULL") ? s : ""); }

/* one of SET's: 0 when its value is none it can have */
static int setting(const char *key, const char *value)
{
    if (!strcmp(key, "rate")) return number(value, &g_settings.rate);
    if (!strcmp(key, "pitch")) return number(value, &g_settings.pitch);
    if (!strcmp(key, "pitch_range")) return number(value, &g_settings.pitch_range);
    if (!strcmp(key, "volume")) return number(value, &g_settings.volume);
    if (!strcmp(key, "spelling_mode")) {
        g_settings.spelling = !strcmp(value, "on");
    } else if (!strcmp(key, "cap_let_recogn")) {
        g_settings.capitals = !strcmp(value, "spell")  ? SD_CAPITALS_SPELL
                              : !strcmp(value, "icon") ? SD_CAPITALS_ICON
                                                       : SD_CAPITALS_NONE;
    } else if (!strcmp(key, "voice")) {
        word(g_settings.type, sizeof g_settings.type, value);
    } else if (!strcmp(key, "language")) {
        word(g_settings.language, sizeof g_settings.language, value);
    } else if (!strcmp(key, "synthesis_voice")) {
        word(g_settings.name, sizeof g_settings.name, value);
    }
    /* punctuation_mode is the server's to do: it writes the signs' names into
     * the text. Settings of later versions are left alone. */
    return 1;
}

/* sound goes to the server only */
static int audio_setting(const char *key, const char *value)
{
    return !strcmp(key, "audio_output_method") && !strcmp(value, "server");
}

static int any_setting(const char *key, const char *value)
{
    (void)key;
    (void)value;
    return 1;
}

/* `name=value` lines, answered as they start and when they are read: -1 when
 * the server is gone */
static int settings(const char *receiving, const char *received, int (*set)(const char *, const char *))
{
    static text line;
    const char *wrong = NULL;
    sd_send("%s\n", receiving);
    for (;;) {
        char *eq;
        if (!read_line(&line)) return -1;
        if (!strcmp(line.s, ".")) break;
        eq = strchr(line.s, '=');
        if (!eq) {
            wrong = "302 ERROR BAD SYNTAX";
            continue;
        }
        *eq = 0;
        if (!set(line.s, eq + 1)) wrong = "303 ERROR INVALID PARAMETER OR VALUE";
    }
    sd_send("%s\n", wrong ? wrong : received);
    return 0;
}

static int speak(sd_type type)
{
    static text data;
    int lines;
    sd_send("202 OK RECEIVING MESSAGE\n");
    lines = read_data(&data);
    if (lines < 0) return -1;
    while (data.n && data.s[data.n - 1] == '\n') data.s[--data.n] = 0;
    if (!data.n) {
        sd_send("301 ERROR CANT SPEAK\n");
        return 0;
    }
    if (type != SD_TEXT && strchr(data.s, '\n')) {
        sd_send("305 DATA MORE THAN ONE LINE\n");
        return 0;
    }
    if ((type == SD_CHAR || type == SD_KEY) && !strcmp(data.s, "space")) strcpy(data.s, " ");
    if (sd_speaker_say(data.s, type, &g_settings)) {
        sd_send("301 ERROR CANT SPEAK\n");
        return 0;
    }
    sd_send("200 OK SPEAKING\n");
    sd_speaker_go();
    return 0;
}

/* LIST VOICES [language [variant]]: name, language and variant. A client that
 * asks for a country's language gets the voices there are for it under the tag
 * it asked for, as clients compare the two: Latin American Spanish's for es-MX. */
static void list_voices(const char *arguments)
{
    char language[64] = "", variant[64] = "";
    text all = {0};
    char line[400];
    int k, wanted;
    sscanf(arguments, "%63s %63s", language, variant);
    wanted = language[0] ? sd_language_match(language) : 0;
    for (k = 0; k < sd_voices_count(); ++k) {
        const sd_voice *const v = sd_voices_get(k);
        const char *tag = sd_language_listed(v->language);
        if (language[0]) {
            if (v->language != wanted) continue;
            tag = sd_language_tag(v->language);
            if (strpbrk(language, "-_") && strcasecmp(language, tag)) tag = language;
        }
        if (variant[0] && strcasecmp(variant, "none")) continue; /* no voice has one */
        snprintf(line, sizeof line, "200-%s\t%s\tnone\n", v->name, tag);
        text_add(&all, line, strlen(line));
    }
    if (all.n) {
        text_add(&all, "200 OK VOICE LIST SENT\n", 23);
        sd_send_bytes(all.s, all.n);
    } else {
        sd_send("304 CANT LIST VOICES\n");
    }
    free(all.s);
}

/* DEBUG ON file, DEBUG OFF: the server asks for its log's fullest level. There
 * is nothing more to say than what the log already has. */
static void debug(const char *arguments)
{
    sd_send("200 OK DEBUGGING %s\n", strncmp(arguments, "ON", 2) ? "OFF" : "ON");
}

/* INIT: 299 lines, or 399 and the reason */
static int init(void)
{
    const char *const failed = sd_speaker_open();
    if (failed) {
        sd_log("%s", failed);
        sd_send("399-%s\n399 ERR CANT INIT MODULE\n", failed);
        return -1;
    }
    sd_send("299-OpenOrpheus %d.%02d: %d voices in %d languages\n299 OK LOADED SUCCESSFULLY\n", OO_OPENORPHEUS_MAJOR,
            OO_OPENORPHEUS_MINOR, sd_voices_count(), sd_voices_languages());
    return 0;
}

int main(int argc, char **argv)
{
    static text line;
    int ready = 0;
    (void)argc;
    (void)argv; /* its configuration file, of which it has none (docs/linux.md) */

    signal(SIGPIPE, SIG_IGN);
    /* which letters are capitals: the C library's tables, not the user's locale */
    if (!setlocale(LC_CTYPE, "C.UTF-8") && !setlocale(LC_CTYPE, "C.utf8") && !setlocale(LC_CTYPE, "en_US.UTF-8"))
        setlocale(LC_CTYPE, "");
    if (isatty(STDIN_FILENO)) {
        printf("This is OpenOrpheus's output module for Speech Dispatcher, which runs it: spd-say -o openorpheus Hello\n");
        return 0;
    }

    while (read_line(&line)) {
        const char *const s = line.s;
        int r = 0;
        if (!strcmp(s, "INIT")) {
            if (ready)
                sd_send("299 OK LOADED SUCCESSFULLY\n");
            else if (init())
                return 1;
            ready = 1;
        } else if (!strcmp(s, "QUIT")) {
            sd_speaker_close();
            sd_send("210 OK QUIT\n");
            return 0;
        } else if (!ready) {
            sd_send("300 ERR UNKNOWN COMMAND\n"); /* nothing comes before INIT */
        } else if (!strcmp(s, "SPEAK")) {
            r = speak(SD_TEXT);
        } else if (!strcmp(s, "CHAR")) {
            r = speak(SD_CHAR);
        } else if (!strcmp(s, "KEY")) {
            r = speak(SD_KEY);
        } else if (!strcmp(s, "SOUND_ICON")) {
            r = speak(SD_ICON);
        } else if (!strcmp(s, "STOP")) {
            sd_speaker_stop();
        } else if (!strcmp(s, "PAUSE")) {
            sd_speaker_pause();
        } else if (!strcmp(s, "SET")) {
            r = settings("203 OK RECEIVING SETTINGS", "203 OK SETTINGS RECEIVED", setting);
        } else if (!strcmp(s, "AUDIO")) {
            r = settings("207 OK RECEIVING AUDIO SETTINGS", "203 OK AUDIO INITIALIZED", audio_setting);
        } else if (!strcmp(s, "LOGLEVEL")) {
            r = settings("207 OK RECEIVING LOGLEVEL SETTINGS", "203 OK LOGLEVEL SET", any_setting);
        } else if (!strncmp(s, "LIST VOICES", 11)) {
            list_voices(s + 11);
        } else if (!strncmp(s, "DEBUG ", 6)) {
            debug(s + 6);
        } else {
            sd_send("300 ERR UNKNOWN COMMAND\n");
        }
        if (r < 0) break;
    }
    sd_speaker_close();
    return 0;
}
