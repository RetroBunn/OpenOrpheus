/*
 * files.c - src/platform.h's files, folders and settings on Linux.
 *
 * The engine names files as the original does: UTF-16, backslashes between
 * folders, and Windows's indifference to case. Here a name becomes UTF-8 with
 * slashes, and one that is not there as it is written is looked for without
 * regard to case. A folder's entries are given in the order Windows gives
 * them, by name, so that the voices come out in the same order.
 *
 * OpenOrpheus's own names, none of them a commercial Orpheus's: the data in
 * <prefix>/share/openorpheus, the user's settings in ~/.config/openorpheus.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "engine/settings.h"
#include "platform.h"

#include "linux_platform.h"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define OO_FOLDER "openorpheus"
#define DEVICE_NAME "Default output device"

/* ---- names ---- */

int oo_linux_to_utf16(const char *s, uint16_t *out, size_t size)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t n = 0;
    if (!size) return -1;
    while (*p) {
        uint32_t c = *p;
        int more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        int k;
        if (more > 0) {
            c &= 0x3Fu >> more;
            for (k = 1; k <= more; ++k) {
                if ((p[k] & 0xC0) != 0x80) break;
                c = c << 6 | (p[k] & 0x3Fu);
            }
            if (k <= more || (more == 2 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) ||
                (more == 3 && (c < 0x10000 || c > 0x10FFFF)))
                more = -1;
        }
        if (more < 0) {
            c = 0xDC00u + *p;
            more = 0;
        }
        if (n + (c >= 0x10000) + 1 >= size) return -1;
        if (c >= 0x10000) {
            out[n++] = (uint16_t)(0xD800u + ((c - 0x10000) >> 10));
            out[n++] = (uint16_t)(0xDC00u + ((c - 0x10000) & 0x3FF));
        } else {
            out[n++] = (uint16_t)c;
        }
        p += more + 1;
    }
    out[n] = 0;
    return (int)n;
}

int oo_linux_to_utf8(const uint16_t *s, char *out, size_t size)
{
    size_t n = 0;
    if (!size) return -1;
    while (*s) {
        uint32_t c = *s++;
        if (c >= 0xD800 && c < 0xDC00 && *s >= 0xDC00 && *s < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (*s++ - 0xDC00u);
        if (n + 5 > size) return -1;
        if (c < 0x80) {
            out[n++] = (char)c;
        } else if (c >= 0xDC80 && c < 0xDD00) {
            out[n++] = (char)(c - 0xDC00); /* a byte that was no UTF-8 */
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
    return (int)n;
}

/* a character's capital, as far as a voice file's name goes */
static uint32_t upper(uint32_t c)
{
    if (c >= 'a' && c <= 'z') return c - 32;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;
    return c;
}

static int same_name(const uint16_t *a, const uint16_t *b)
{
    while (*a && upper(*a) == upper(*b)) {
        ++a;
        ++b;
    }
    return upper(*a) == upper(*b);
}

/* the order Windows lists a folder in: by the names' capitals */
static int by_name(const void *x, const void *y)
{
    const uint16_t *a = *(const uint16_t *const *)x, *b = *(const uint16_t *const *)y;
    while (*a && upper(*a) == upper(*b)) {
        ++a;
        ++b;
    }
    return (int)upper(*a) - (int)upper(*b);
}

/* * any characters, ? any one, or none at a name's end, as Windows has it */
static int matches(const uint16_t *pattern, const uint16_t *name)
{
    for (; *pattern; ++pattern) {
        if (*pattern == '*') {
            for (;; ++name) {
                if (matches(pattern + 1, name)) return 1;
                if (!*name) return 0;
            }
        }
        if (*pattern == '?') {
            if (*name) ++name;
            continue;
        }
        if (upper(*pattern) != upper(*name)) return 0;
        ++name;
    }
    return !*name;
}

/* A path's last part looked for in its folder without regard to case, the
 * folder first in the same way: path changed in place, 1 when it is there. */
static int find_case(char *path)
{
    struct stat st;
    char *slash;
    DIR *d;
    struct dirent *e;
    uint16_t want[260], got[260];
    int found = 0;

    if (lstat(path, &st) == 0) return 1;
    if (errno != ENOENT) return 0;
    slash = strrchr(path, '/');
    if (!slash || !slash[1]) return 0;
    if (slash != path) {
        *slash = 0;
        found = find_case(path);
        *slash = '/';
        if (!found) return 0;
        if (lstat(path, &st) == 0) return 1; /* the folder was the difference */
    }
    if (oo_linux_to_utf16(slash + 1, want, 260) < 0) return 0;
    if (slash == path) {
        d = opendir("/");
    } else {
        *slash = 0;
        d = opendir(path);
        *slash = '/';
    }
    if (!d) return 0;
    found = 0;
    while (!found && (e = readdir(d)) != NULL) {
        if (oo_linux_to_utf16(e->d_name, got, 260) < 0 || !same_name(want, got)) continue;
        if (strlen(e->d_name) != strlen(slash + 1)) continue; /* the same length: it goes in the same place */
        strcpy(slash + 1, e->d_name);
        found = 1;
    }
    closedir(d);
    return found;
}

/* The engine's path as the system's; 0 when it is too long. An existing
 * file's case is put right. */
static int host_path(const uint16_t *path, char out[PATH_MAX])
{
    char *p;
    if (oo_linux_to_utf8(path, out, PATH_MAX) < 0) return 0;
    for (p = out; *p; ++p)
        if (*p == '\\') *p = '/';
    find_case(out);
    return 1;
}

/* ---- handles: files, and mappings of them ---- */

typedef struct oo_handle {
    int mapping; /* 0 a file, 1 a mapping of one */
    int fd;
    size_t size;                  /* a mapping's */
    char *target, *temporary;     /* a file being written: its name, and the one it has until it is closed */
} oo_handle;

static oo_handle *handle_new(int mapping, int fd, size_t size)
{
    oo_handle *const h = (oo_handle *)calloc(1, sizeof *h);
    if (!h) {
        close(fd);
        return NULL;
    }
    h->mapping = mapping;
    h->fd = fd;
    h->size = size;
    return h;
}

void *oo_plat_open(const uint16_t *path)
{
    char p[PATH_MAX];
    struct stat st;
    oo_handle *h;
    int fd;
    if (!host_path(path, p)) return OO_NO_HANDLE;
    fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return OO_NO_HANDLE;
    if (fstat(fd, &st) || S_ISDIR(st.st_mode)) {
        close(fd);
        return OO_NO_HANDLE;
    }
    h = handle_new(0, fd, 0);
    return h ? (void *)h : OO_NO_HANDLE;
}

/* A file to write takes its name only when it is closed, so that another
 * program starting at the same moment reads the old one or the new one, never
 * half of one. */
void *oo_plat_create(const uint16_t *path)
{
    char p[PATH_MAX], temporary[PATH_MAX + 16];
    oo_handle *h;
    int fd;
    if (!host_path(path, p)) return OO_NO_HANDLE;
    snprintf(temporary, sizeof temporary, "%s.XXXXXX", p);
    fd = mkstemp(temporary);
    if (fd < 0) return OO_NO_HANDLE;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    h = handle_new(0, fd, 0);
    if (h) {
        h->target = strdup(p);
        h->temporary = strdup(temporary);
        if (h->target && h->temporary) return h;
        free(h->target);
        free(h->temporary);
        free(h);
        close(fd);
    }
    unlink(temporary);
    return OO_NO_HANDLE;
}

uint8_t oo_plat_read(void *file, void *buf, uint32_t n, uint32_t *got)
{
    uint32_t done = 0;
    *got = 0;
    while (done < n) {
        const ssize_t r = read(((oo_handle *)file)->fd, (char *)buf + done, n - done);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) return 0;
        if (r == 0) break;
        done += (uint32_t)r;
    }
    *got = done;
    return 1;
}

uint8_t oo_plat_write(void *file, const void *buf, uint32_t n, uint32_t *written)
{
    uint32_t done = 0;
    *written = 0;
    while (done < n) {
        const ssize_t r = write(((oo_handle *)file)->fd, (const char *)buf + done, n - done);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return 0;
        done += (uint32_t)r;
        *written = done;
    }
    return 1;
}

void *oo_plat_map(void *file)
{
    struct stat st;
    int fd;
    if (fstat(((oo_handle *)file)->fd, &st) || st.st_size <= 0) return NULL;
    fd = fcntl(((oo_handle *)file)->fd, F_DUPFD_CLOEXEC, 0);
    return fd < 0 ? NULL : handle_new(1, fd, (size_t)st.st_size);
}

/* The views, with their sizes, which munmap wants and the engine does not say. */
typedef struct oo_view {
    struct oo_view *next;
    void *data;
    size_t size;
} oo_view;

static oo_view *g_views;
static pthread_mutex_t g_views_lock = PTHREAD_MUTEX_INITIALIZER;

const void *oo_plat_view(void *mapping)
{
    const oo_handle *const h = (const oo_handle *)mapping;
    oo_view *const v = (oo_view *)malloc(sizeof *v);
    if (!v) return NULL;
    v->size = h->size;
    v->data = mmap(NULL, h->size, PROT_READ, MAP_PRIVATE, h->fd, 0);
    if (v->data == MAP_FAILED) {
        free(v);
        return NULL;
    }
    pthread_mutex_lock(&g_views_lock);
    v->next = g_views;
    g_views = v;
    pthread_mutex_unlock(&g_views_lock);
    return v->data;
}

void oo_plat_unmap(const void *view)
{
    oo_view **at, *v = NULL;
    pthread_mutex_lock(&g_views_lock);
    for (at = &g_views; *at; at = &(*at)->next)
        if ((*at)->data == view) {
            v = *at;
            *at = v->next;
            break;
        }
    pthread_mutex_unlock(&g_views_lock);
    if (!v) return;
    munmap(v->data, v->size);
    free(v);
}

void oo_plat_close(void *handle)
{
    oo_handle *const h = (oo_handle *)handle;
    if (!h || handle == OO_NO_HANDLE) return;
    if (h->temporary) {
        /* mkstemp made it the user's only: as any other file of theirs */
        const mode_t mask = umask(0);
        umask(mask);
        if (fchmod(h->fd, 0666 & ~mask) || rename(h->temporary, h->target)) unlink(h->temporary);
        free(h->temporary);
        free(h->target);
    }
    close(h->fd);
    free(h);
}

uint32_t oo_plat_file_size(void *file)
{
    struct stat st;
    return fstat(((oo_handle *)file)->fd, &st) ? 0xFFFFFFFFu : (uint32_t)st.st_size;
}

void oo_plat_delete(const uint16_t *path)
{
    char p[PATH_MAX];
    if (host_path(path, p)) unlink(p);
}

uint8_t oo_plat_file_exists(const uint16_t *path)
{
    char p[PATH_MAX];
    struct stat st;
    return (uint8_t)(host_path(path, p) && stat(p, &st) == 0);
}

/* ---- a folder's entries ---- */

typedef struct oo_find {
    char folder[PATH_MAX];
    uint16_t **names;
    size_t count, room, next;
} oo_find;

void oo_plat_find_close(void *find)
{
    oo_find *const f = (oo_find *)find;
    size_t k;
    if (!f || find == OO_NO_HANDLE) return;
    for (k = 0; k < f->count; ++k) free(f->names[k]);
    free(f->names);
    free(f);
}

uint8_t oo_plat_find_next(void *find, uint32_t *attributes, uint16_t name[260])
{
    oo_find *const f = (oo_find *)find;
    char path[2 * PATH_MAX], leaf[1040];
    struct stat st;
    while (f->next < f->count) {
        const uint16_t *const n = f->names[f->next++];
        size_t k = 0;
        if (oo_linux_to_utf8(n, leaf, sizeof leaf) < 0) continue;
        snprintf(path, sizeof path, "%s/%s", f->folder, leaf);
        if (stat(path, &st)) continue; /* gone, or a link to nothing */
        *attributes = S_ISDIR(st.st_mode) ? 0x10 : 0x80;
        do name[k] = n[k];
        while (n[k++]);
        return 1;
    }
    return 0;
}

void *oo_plat_find_first(const uint16_t *pattern, uint32_t *attributes, uint16_t name[260])
{
    char p[PATH_MAX], *slash;
    uint16_t want[260], got[260];
    struct dirent *e;
    oo_find *f;
    DIR *d;

    if (!host_path(pattern, p)) return OO_NO_HANDLE;
    slash = strrchr(p, '/');
    if (!slash || oo_linux_to_utf16(slash + 1, want, 260) < 0) return OO_NO_HANDLE;
    *slash = 0;
    if (!find_case(p) || (d = opendir(p[0] ? p : "/")) == NULL) return OO_NO_HANDLE;
    f = (oo_find *)calloc(1, sizeof *f);
    if (f) snprintf(f->folder, sizeof f->folder, "%s", p);
    while (f && (e = readdir(d)) != NULL) {
        uint16_t *copy;
        const int n = oo_linux_to_utf16(e->d_name, got, 260);
        if (n < 0 || !strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !matches(want, got)) continue;
        if (f->count == f->room) {
            const size_t room = f->room ? f->room * 2 : 32;
            uint16_t **const names = (uint16_t **)realloc(f->names, room * sizeof *names);
            if (!names) break;
            f->names = names;
            f->room = room;
        }
        copy = (uint16_t *)malloc(((size_t)n + 1) * sizeof *copy);
        if (!copy) break;
        memcpy(copy, got, ((size_t)n + 1) * sizeof *copy);
        f->names[f->count++] = copy;
    }
    closedir(d);
    if (!f) return OO_NO_HANDLE;
    if (f->count) qsort(f->names, f->count, sizeof *f->names, by_name);
    if (oo_plat_find_next(f, attributes, name)) return f;
    oo_plat_find_close(f);
    return OO_NO_HANDLE;
}

void *oo_plat_find(const uint16_t *path, uint8_t *is_dir)
{
    uint32_t attributes = 0;
    uint16_t name[260];
    void *const f = oo_plat_find_first(path, &attributes, name);
    *is_dir = (uint8_t)(f != OO_NO_HANDLE && (attributes & 0x10));
    return f;
}

/* The files are opened one after another: Linux has no antivirus between, and
 * all of them take some milliseconds. */
void oo_plat_languages_ahead(const uint16_t *folder) { (void)folder; }

/* ---- OpenOrpheus's folders ---- */

static int is_folder(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* <base><below> when it has a Language folder */
static int has_language(char out[PATH_MAX], const char *base, const char *below)
{
    char probe[PATH_MAX + 16];
    if ((size_t)snprintf(out, PATH_MAX, "%s%s", base, below) >= PATH_MAX) return 0;
    snprintf(probe, sizeof probe, "%s/Language", out);
    return is_folder(probe);
}

const char *oo_linux_module_file(void)
{
    static char file[PATH_MAX];
    static const char marker = 0;
    Dl_info info;
    ssize_t n;
    if (file[0]) return file;
    /* A library is found by its own name. A program's may have been found along
     * PATH, and a static program has none: the system says which file it is. */
    if (dladdr(&marker, &info) && info.dli_fname && strstr(info.dli_fname, ".so") && realpath(info.dli_fname, file))
        return file;
    n = readlink("/proc/self/exe", file, sizeof file - 1);
    file[n > 0 ? n : 0] = 0;
    return file;
}

/* Looked for in this order: OPENORPHEUS_DATA, the folder this code's file is
 * in, share/openorpheus in that folder and each one above it (so that a copy
 * in a folder of its own, in ~/.local, /usr/local or /usr finds its own
 * voices), and share/openorpheus where the system keeps programs' data. */
const char *oo_linux_data_folder(void)
{
    static char found[PATH_MAX];
    char base[PATH_MAX], *slash;
    const char *e = getenv("OPENORPHEUS_DATA");

    if (found[0]) return found;
    if (e && e[0]) {
        if (has_language(found, e, "")) return found;
        fprintf(stderr, "OpenOrpheus: OPENORPHEUS_DATA names %s, which has no Language folder\n", e);
    }
    snprintf(base, sizeof base, "%s", oo_linux_module_file());
    slash = strrchr(base, '/');
    if (slash) {
        *slash = 0;
        if (has_language(found, base, "")) return found;
        for (;;) {
            if (has_language(found, base, "/share/" OO_FOLDER)) return found;
            slash = strrchr(base, '/');
            if (!slash) break;
            *slash = 0;
        }
    }
    e = getenv("XDG_DATA_HOME");
    if (e && e[0] == '/' && has_language(found, e, "/" OO_FOLDER)) return found;
    e = getenv("HOME");
    if (e && e[0] == '/' && has_language(found, e, "/.local/share/" OO_FOLDER)) return found;
    e = getenv("XDG_DATA_DIRS");
    if (!e) e = "";
    while (*e) {
        const size_t n = strcspn(e, ":");
        if (n && n < sizeof base && e[0] == '/') {
            memcpy(base, e, n);
            base[n] = 0;
            if (has_language(found, base, "/" OO_FOLDER)) return found;
        }
        e += n + (e[n] == ':');
    }
    /* wherever XDG_DATA_DIRS leads, these two are always the system's */
    if (has_language(found, "/usr/local/share", "/" OO_FOLDER) || has_language(found, "/usr/share", "/" OO_FOLDER))
        return found;
    found[0] = 0;
    return NULL;
}

const char *oo_linux_user_folder(void)
{
    static char folder[PATH_MAX];
    const char *e = getenv("XDG_CONFIG_HOME");
    int n = -1;
    if (e && e[0] == '/') {
        n = snprintf(folder, sizeof folder, "%s/" OO_FOLDER, e);
    } else {
        e = getenv("HOME");
        if (e && e[0] == '/') n = snprintf(folder, sizeof folder, "%s/.config/" OO_FOLDER, e);
    }
    return n > 0 && (size_t)n < sizeof folder ? folder : NULL;
}

/* a folder made, with the ones above it that are missing */
static void make_folders(char *path)
{
    char *slash;
    if (is_folder(path)) return;
    slash = strrchr(path, '/');
    if (slash && slash != path) {
        *slash = 0;
        make_folders(path);
        *slash = '/';
    }
    mkdir(path, 0777);
}

/* The engine keeps paths in 260 characters: a longer one cannot be used. */
uint8_t oo_plat_engine_folder(uint16_t path[260])
{
    const char *const data = oo_linux_data_folder();
    uint16_t own[200]; /* room for \Language\NNNNN\name.vcx after it */
    if (!data) {
        fprintf(stderr, "OpenOrpheus: no voices: there is no share/openorpheus/Language near %s\n",
                oo_linux_module_file());
        return 0;
    }
    if (oo_linux_to_utf16(data, own, 200) < 0) {
        fprintf(stderr, "OpenOrpheus: the voices' folder has too long a name: %s\n", data);
        return 0;
    }
    memcpy(path, own, sizeof own);
    return 1;
}

uint8_t oo_plat_user_folder(uint16_t path[262])
{
    const char *const folder = oo_linux_user_folder();
    char made[PATH_MAX];
    uint16_t own[200];
    if (!folder || oo_linux_to_utf16(folder, own, 200) < 0) return 0;
    memcpy(path, own, sizeof own);
    snprintf(made, sizeof made, "%s", folder);
    make_folders(made);
    return 1;
}

void oo_plat_make_folder(const uint16_t *path)
{
    char p[PATH_MAX];
    if (host_path(path, p)) mkdir(p, 0777);
}

/* ---- the settings: <user folder>/settings.conf ---- */

/* Lines of `Name = value`, # and anything after it a comment when it starts
 * the line. The names are those of the values OpenOConfig writes on Windows,
 * in any case: "Sample Rate", "ExactSynthesis" (docs/linux.md). */
static struct {
    int read;
    int count;
    struct {
        char name[48], value[80];
    } values[32];
} g_settings;
static pthread_mutex_t g_settings_lock = PTHREAD_MUTEX_INITIALIZER;

static char *trim(char *s)
{
    char *end = s + strlen(s);
    while (*s == ' ' || *s == '\t') ++s;
    while (end > s && strchr(" \t\r\n", end[-1])) *--end = 0;
    return s;
}

static void settings_read_file(void)
{
    char path[PATH_MAX], line[512];
    const char *const folder = oo_linux_user_folder();
    FILE *f;
    g_settings.read = 1;
    g_settings.count = 0;
    if (!folder || (size_t)snprintf(path, sizeof path, "%s/settings.conf", folder) >= sizeof path) return;
    f = fopen(path, "re");
    if (!f) return;
    while (g_settings.count < 32 && fgets(line, sizeof line, f)) {
        char *const eq = strchr(line, '='), *name, *value;
        if (!eq || line[0] == '#') continue;
        *eq = 0;
        name = trim(line);
        value = trim(eq + 1);
        if (!name[0] || strlen(name) >= sizeof g_settings.values[0].name ||
            strlen(value) >= sizeof g_settings.values[0].value)
            continue;
        strcpy(g_settings.values[g_settings.count].name, name);
        strcpy(g_settings.values[g_settings.count].value, value);
        ++g_settings.count;
    }
    fclose(f);
}

void oo_linux_settings_forget(void)
{
    pthread_mutex_lock(&g_settings_lock);
    g_settings.read = 0;
    pthread_mutex_unlock(&g_settings_lock);
}

/* a setting's text, the last line's that names it; 0 when none does */
static int setting(const char *name, char value[80])
{
    int k, found = 0;
    pthread_mutex_lock(&g_settings_lock);
    if (!g_settings.read) settings_read_file();
    for (k = 0; k < g_settings.count; ++k)
        if (!strcasecmp(g_settings.values[k].name, name)) {
            strcpy(value, g_settings.values[k].value);
            found = 1;
        }
    pthread_mutex_unlock(&g_settings_lock);
    return found;
}

/* The engine reads its settings once, as it starts: the file is read then. */
void *oo_plat_settings_open(void)
{
    oo_linux_settings_forget();
    return &g_settings;
}

void oo_plat_settings_close(void *store) { (void)store; }

int32_t oo_plat_settings_query(void *store, const uint16_t *name, void *data, uint32_t *size)
{
    char wanted[64], value[80], *end;
    unsigned long n;
    uint16_t number;
    (void)store;
    if (oo_linux_to_utf8(name, wanted, sizeof wanted) < 0) return 2;
    if (*size != 2) {
        /* the output devices' names: there is the one, by the name the engine is told below */
        uint16_t device[32];
        const uint32_t room = *size;
        if (strcasecmp(wanted, "Wave Out Dev Name")) return 2;
        *size = (uint32_t)(oo_linux_to_utf16(DEVICE_NAME, device, 32) + 1) * 2;
        if (*size > room) return 234;
        memcpy(data, device, *size);
        return 0;
    }
    if (!setting(wanted, value)) return 2;
    n = strtoul(value, &end, 0);
    if (end == value || *end || n > 0xFFFF) return 2;
    number = (uint16_t)n;
    memcpy(data, &number, sizeof number);
    return 0;
}

uint8_t oo_plat_exact_synthesis(void)
{
    char value[80];
    return (uint8_t)(setting("ExactSynthesis", value) && strtoul(value, NULL, 0) != 0);
}

/* ---- the audio drivers' lists ---- */

/* The engine checks its settings against the devices there are. Sound goes to
 * the program that opened the channel (audio method 1), so there is one entry,
 * which plays every rate. */
uint8_t oo_plat_audio_driver_open(int32_t kind) { return (uint8_t)(kind == 0); }
void oo_plat_audio_driver_close(int32_t kind) { (void)kind; }

uint8_t oo_plat_audio_driver_list(int32_t kind, void *list)
{
    oo_device_list *const l = (oo_device_list *)list;
    (void)kind;
    l->count = 1;
    oo_linux_to_utf16(DEVICE_NAME, l->names[0], 256);
    l->caps[0] = 3; /* 8000 and 16000 Hz too */
    return 1;
}
