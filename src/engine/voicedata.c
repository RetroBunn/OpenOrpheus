/*
 * voicedata.c - choosing, loading and releasing voices and their files.
 * See voicedata.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "engine/voicedata.h"

#include <stddef.h>
#include <string.h>

#include "common/coverage.h"
#include "common/crt.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "platform.h"

/* A3s.dll 0x234254A0 */
void oo_file_unmap(oo_file_view *v)
{
    OO_COVER("file_unmap");
    if (v->data) oo_plat_unmap(v->data);
    if (v->mapping && v->mapping != OO_NO_HANDLE) oo_plat_close(v->mapping);
    if (v->file != OO_NO_HANDLE) oo_plat_close(v->file); /* also a NULL one */
    v->data = NULL;
    v->mapping = OO_NO_HANDLE;
    v->file = OO_NO_HANDLE;
    v->size = 0;
}

/* A3s.dll 0x234254F0, the end of 0x23426EF0 */
static void close_file(oo_cached_file *f)
{
    if (f->mapped) {
        oo_file_unmap(&f->view);
    } else if (f->view.data) {
        OO_COVER("cached_file_release/copy");
        oo_plat_free(f->view.data);
        f->view.data = NULL;
    }
    f->path[0] = 0;
    f->id = -1;
    f->mapped = 0;
    f->users = 0;
}

/* A3s.dll 0x23426F20: an empty entry, as the runtime builds the three
 * caches' 68 each when the engine is loaded. */
void oo_cached_file_init(oo_cached_file *f)
{
    OO_COVER("cached_file_init");
    f->view.file = OO_NO_HANDLE;
    f->view.mapping = OO_NO_HANDLE;
    f->view.data = NULL;
    f->view.size = 0;
    f->path[0] = 0;
    f->users = 0;
    f->id = -1;
    f->mapped = 0;
}

/* A3s.dll 0x23426F60: an entry let go as the engine is unloaded. */
void oo_cached_file_end(oo_cached_file *f)
{
    OO_COVER("cached_file_end");
    oo_file_unmap(&f->view);
}

/* A3s.dll 0x23426EF0 */
void oo_cached_file_release(oo_cached_file *f)
{
    OO_COVER("cached_file_release");
    if (f->users > 0) f->users -= 1;
    if (f->users != 0) return;
    OO_COVER("cached_file_release/close");
    close_file(f);
}

/* A3s.dll 0x23425440 */
int32_t oo_cached_file_find(const oo_cached_file *table, int32_t id)
{
    int32_t i;

    OO_COVER("cached_file_find");
    for (i = 0; i < OO_CACHED_FILES; ++i)
        if (table[i].id == id) return i;
    return -1;
}

/* A3s.dll 0x234232D0 */
void oo_voice_entry_release(oo_voice_entry *v)
{
    int32_t k;

    OO_COVER("voice_entry_release");
    if (v->users == 0 || v->file == -1) return;
    v->users = oo_sub32(v->users, 1);
    if (v->users != 0) return;
    OO_COVER("voice_entry_release/last");
    oo_cached_file_release(oo_global_voice_files() + v->file);
    k = oo_cached_file_find(oo_global_tts_files(), v->lang);
    if (k != -1) {
        oo_cached_file_release(oo_global_tts_files() + k);
        oo_cached_file_release(oo_global_exc_files() + k);
    }
    if (v->header) {
        if (v->header->extra) {
            oo_plat_free(v->header->extra);
            v->header->extra = NULL;
        }
        oo_plat_free(v->header);
    }
    if (v->lang_data) oo_plat_free(v->lang_data);
    v->header = NULL;
    v->lang_data = NULL;
    v->file = -1;
    v->idle = -1;
}

/* A3s.dll 0x23425220 */
void oo_voice_entry_release_locked(oo_voice_entry *v)
{
    void *lock = oo_global_data_lock();

    OO_COVER("voice_entry_release_locked");
    if (lock) oo_plat_lock(lock);
    oo_voice_entry_release(v);
    lock = oo_global_data_lock();
    if (lock) oo_plat_unlock(lock);
}

/* Wide-character strings. The original copies paths with no bound; a path
 * longer than its buffer would overrun it. */
#define PATH_MAX_CHARS 260

static size_t wlen(const uint16_t *s)
{
    size_t n = 0;
    while (s[n]) ++n;
    return n;
}

static void wcopy(uint16_t *dst, const uint16_t *src)
{
    int i;
    for (i = 0; i < PATH_MAX_CHARS - 1 && src[i]; ++i) dst[i] = src[i];
    dst[i] = 0;
}

static void wcat(uint16_t *dst, const uint16_t *src)
{
    int i = 0, j;
    while (dst[i]) ++i;
    for (j = 0; i < PATH_MAX_CHARS - 1 && src[j]; ++i, ++j) dst[i] = src[j];
    dst[i] = 0;
}

static void wcat_ascii(uint16_t *dst, const char *src)
{
    while (*dst) ++dst;
    while ((*dst++ = (uint16_t)(uint8_t)*src++) != 0) {}
}

static int wsame(const uint16_t *a, const uint16_t *b)
{
    for (; *a == *b; ++a, ++b)
        if (!*a) return 1;
    return 0;
}

/* wsprintfW's "%5.5d": at least five digits, zero-padded, after the sign. */
static void wcat_5d(uint16_t *dst, int32_t v)
{
    char digits[12], text[16];
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    int n = 0, i = 0;
    do {
        digits[n++] = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    if (v < 0) text[i++] = '-';
    while (n < 5) digits[n++] = '0';
    while (n) text[i++] = digits[--n];
    text[i] = 0;
    wcat_ascii(dst, text);
}

static const uint16_t k_tts[] = {'t', 't', 's', 0};
static const uint16_t k_exc[] = {'e', 'x', 'c', 0};

/* A3s.dll 0x23424F70 */
void oo_language_folders_init(void)
{
    uint16_t *tts = oo_global_tts_folder(), *exc = oo_global_exc_folder();

    OO_COVER("language_folders_init");
    wcopy(tts, oo_global_install_folder());
    wcat_ascii(tts, "\\Language\\");
    wcopy(exc, oo_global_lexicon_folder());
    wcat_ascii(exc, "\\");
}

/* A3s.dll 0x234250E0: the .tts file's path, <engine>\Language\00001\00001.tts,
 * or the .exc file's, <lexicons>\00001.exc. */
static void language_file_path(uint16_t *out, int32_t lang, const uint16_t *ext)
{
    if (!oo_global_tts_folder()[0]) oo_language_folders_init();
    if (wsame(ext, k_tts)) {
        wcopy(out, oo_global_tts_folder());
        wcat_5d(out, lang);
        wcat_ascii(out, "\\");
    } else {
        wcopy(out, oo_global_exc_folder());
    }
    wcat_5d(out, lang);
    wcat_ascii(out, ".");
    wcat(out, ext);
}

/* A3s.dll 0x23426D90 */
uint8_t oo_file_map(oo_file_view *v, const uint16_t *path)
{
    OO_COVER("file_map");
    oo_file_unmap(v);
    v->file = oo_plat_open(path);
    if (v->file == OO_NO_HANDLE) return 0;
    v->mapping = oo_plat_map(v->file);
    if (v->mapping && v->mapping != OO_NO_HANDLE) {
        v->data = (uint8_t *)oo_plat_view(v->mapping);
        if (v->data) {
            v->size = oo_plat_file_size(v->file);
            return 1;
        }
    }
    OO_COVER("file_map/fail");
    oo_file_unmap(v);
    return 0;
}

/* A3s.dll 0x23426E10. A copy in memory keeps a size of 0, and when the
 * file is empty there is no copy and the result is 0, though the entry
 * counts its user. */
uint8_t oo_cached_file_open(oo_cached_file *f, const uint16_t *path, int32_t id, uint8_t map)
{
    uint8_t *copy = NULL, ok = 0;

    OO_COVER("cached_file_open");
    if (f->users != 0) {
        OO_COVER("cached_file_open/again");
        f->users += 1;
        return 1;
    }
    oo_file_unmap(&f->view);
    if (!oo_file_map(&f->view, path)) return 0;
    wcopy(f->path, path);
    f->id = id;
    f->users = 1;
    f->mapped = 1;
    if (map) return 1;
    OO_COVER("cached_file_open/copy");
    if (f->view.size) {
        copy = (uint8_t *)oo_plat_new(f->view.size);
        if (copy) {
            memcpy(copy, f->view.data, f->view.size);
            ok = 1;
        }
    }
    oo_file_unmap(&f->view);
    f->view.data = copy;
    f->mapped = 0;
    return ok;
}

/* A3s.dll 0x234252F0 */
int32_t oo_cached_file_find_path(const oo_cached_file *table, const uint16_t *folder, const uint16_t *name)
{
    uint16_t path[PATH_MAX_CHARS];
    int32_t k;

    OO_COVER("cached_file_find_path");
    wcopy(path, folder);
    wcat(path, name);
    for (k = 0; k < OO_CACHED_FILES; ++k)
        if (wsame(table[k].path, path)) return k;
    return -1;
}

/* A3s.dll 0x234253E0 */
int32_t oo_cached_file_free(const oo_cached_file *table)
{
    int32_t k;

    OO_COVER("cached_file_free");
    for (k = 0; k < OO_CACHED_FILES; ++k)
        if (table[k].users == 0) return k;
    return -1;
}

/* A3s.dll 0x234279A0. The .exc files are read into memory, the others
 * mapped. */
const uint8_t *oo_language_file_open(int32_t lang, oo_cached_file *table, const uint16_t *ext)
{
    uint16_t path[PATH_MAX_CHARS];
    int32_t k;

    OO_COVER("language_file_open");
    k = oo_cached_file_find(table, lang);
    if (k == -1) {
        k = oo_cached_file_free(table);
        if (k == -1) {
            OO_COVER("language_file_open/full");
            return NULL;
        }
    }
    language_file_path(path, lang, ext);
    oo_cached_file_open(&table[k], path, lang, (uint8_t)!wsame(ext, k_exc));
    return table[k].view.data;
}

/* A3s.dll 0x23427B00. The original reads the unit's offset from a copy of
 * the file's first 160 bytes: an index above 7 would read its stack. The
 * header and the language data are not checked for NULL, and their
 * parsers' results are not looked at. */
void oo_voice_entry_load(oo_voice_entry *v, const uint16_t *folder, int32_t file)
{
    uint16_t path[PATH_MAX_CHARS];
    const int32_t lang = v->lang;
    const uint8_t *tts, *exc, *data, *p;
    oo_voice_header *h;
    oo_language_data *d;
    uint32_t off;

    OO_COVER("voice_entry_load");
    v->file = file;
    wcopy(path, folder);
    wcat(path, v->name);
    oo_cached_file_open(oo_global_voice_files() + file, path, lang, 1);
    tts = oo_language_file_open(lang, oo_global_tts_files(), k_tts);
    exc = oo_language_file_open(lang, oo_global_exc_files(), k_exc);
    data = oo_global_voice_files()[v->file].view.data;
    p = data + 4 * (32 + (ptrdiff_t)v->index);
    off = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    h = (oo_voice_header *)oo_plat_new((uint32_t)sizeof *h);
    if (h) oo_voice_header_init(h);
    v->header = h;
    oo_voice_header_parse(h, data + off, 0);
    d = (oo_language_data *)oo_plat_new((uint32_t)sizeof *d);
    v->lang_data = d;
    oo_language_data_parse(d, tts, exc);
    v->idle = 0;
}

/* A3s.dll 0x23425250: the voices with a file have one more selection of
 * another voice behind them. */
static void list_age(oo_voice_list *list)
{
    oo_voice_entry *e = list->entries;
    int32_t k;
    for (k = 0; k < list->count; ++k)
        if (e[k].file != -1) e[k].idle = oo_add32(e[k].idle, 1);
}

/* A3s.dll 0x23427CC0 */
int32_t oo_voice_select(int32_t current, int32_t index, oo_voice_list *list)
{
    void *lock = oo_global_data_lock();
    oo_voice_entry *v, *cur = NULL;
    int32_t file;

    OO_COVER("voice_select");
    if (lock) {
        oo_plat_lock(lock);
        lock = oo_global_data_lock();
    }
    if (index < 0 || index >= list->count) {
        OO_COVER("voice_select/none");
        if (lock) oo_plat_unlock(lock);
        return -1;
    }
    v = list->entries + index;
    if (current != -1) cur = list->entries + current;
    if (cur == v) {
        OO_COVER("voice_select/same");
        if (lock) oo_plat_unlock(lock);
        return index;
    }
    list_age(list);
    if (v->users != 0) {
        OO_COVER("voice_select/in_use");
        v->users = oo_add32(v->users, 1);
        v->idle = 0;
        if (cur) oo_voice_entry_release_locked(cur);
        lock = oo_global_data_lock();
        if (lock) oo_plat_unlock(lock);
        return index;
    }
    OO_COVER("voice_select/load");
    file = oo_cached_file_find_path(oo_global_voice_files(), list->folder, v->name);
    if (file == -1 && (file = oo_cached_file_free(oo_global_voice_files())) == -1) {
        OO_COVER("voice_select/full");
        lock = oo_global_data_lock();
        if (lock) oo_plat_unlock(lock);
        return -1;
    }
    if (cur) oo_voice_entry_release_locked(cur);
    oo_voice_entry_load(v, list->folder, file);
    v->users = 1;
    lock = oo_global_data_lock();
    if (lock) oo_plat_unlock(lock);
    return index;
}

/* A3s.dll 0x234244B0 */
int32_t oo_voice_list_find(const oo_voice_list *list, int32_t language, int32_t nth)
{
    int32_t id, left, k, found = -1;

    OO_COVER("voice_list_find");
    if (language < 0 || language >= oo_global_language_count()) return -1;
    id = oo_global_language_id(language);
    if (!id) return -1;
    left = oo_add32(nth, 1);
    for (k = 0; k < list->count && left > 0; ++k) {
        if (list->entries[k].lang == id) {
            left -= 1;
            found = k;
        }
    }
    return found;
}

/* A3s.dll 0x234230B0 (a method of the language table, which there is
 * one of). */
int32_t oo_language_index(int32_t id)
{
    const int32_t count = oo_global_language_count();
    int32_t k;

    OO_COVER("language_index");
    if (!id || count <= 0) return -1;
    for (k = 0; k < count; ++k)
        if (oo_global_language_id(k) == id) return k;
    return -1;
}

/* A3s.dll 0x234027D0 (a method of the language table) */
int32_t oo_language_id(int32_t k)
{
    OO_COVER("language_id");
    if (k < 0 || k >= oo_global_language_count()) return 0;
    return oo_global_language_id(k);
}

/* A3s.dll 0x23424530 */
int32_t oo_voice_list_recent(const oo_voice_list *list)
{
    const int32_t count = list->count;
    int32_t k, best = 0, fewest = 0x7FFFFFFF;

    OO_COVER("voice_list_recent");
    if (!count) return -1;
    for (k = 0; k < count; ++k) {
        const oo_voice_entry *e = &list->entries[k];
        if (e->file != -1 && e->idle < fewest) {
            fewest = e->idle;
            best = k;
        }
    }
    return best;
}

/* A3s.dll 0x23427E10 */
int32_t oo_voice_take_recent(uint32_t *key, oo_voice_list *list)
{
    void *lock = oo_global_data_lock();
    int32_t k, v;

    OO_COVER("voice_take_recent");
    if (lock) oo_plat_lock(lock);
    k = oo_voice_list_recent(list);
    if (k == -1) {
        lock = oo_global_data_lock();
        if (lock) oo_plat_unlock(lock);
        return -1;
    }
    v = oo_voice_select(-1, k, list);
    if (v != -1) *key = oo_voice_entry_key(&list->entries[v]);
    lock = oo_global_data_lock();
    if (lock) oo_plat_unlock(lock);
    return v;
}

/* A3s.dll 0x234184D0 */
uint32_t oo_voice_key_find(int32_t language, int32_t voice, uint32_t *key)
{
    int32_t k;

    OO_COVER("voice_key_find");
    if (language == -1) {
        if (voice == -1) return 0xFFFFFFFFu;
        language = oo_language_index((uint16_t)(*key >> 16));
        if (language == -1) return 0xFFFFFFFFu;
    } else if (voice == -1) {
        voice = 0;
    }
    k = oo_voice_list_find(oo_global_voice_list(), language, voice);
    if (k == -1) return 0xFFFFFFFFu;
    OO_COVER("voice_key_find/found");
    *key = oo_voice_entry_key(oo_global_voices() + k);
    return *key;
}

/* A3s.dll 0x23427E90 */
int32_t oo_voice_lookup(int32_t language, int32_t voice, int32_t current, oo_voice_list *list)
{
    int32_t k;

    OO_COVER("voice_lookup");
    k = oo_voice_list_find(list, language, voice);
    if (k == -1) return -1;
    return oo_voice_select(current, k, list);
}

/* A3s.dll 0x23424580. A negative count gives 0. */
int32_t oo_voice_list_find_key(const oo_voice_list *list, uint32_t key)
{
    const int32_t count = list->count;
    int32_t k = 0;

    OO_COVER("voice_list_find_key");
    if (count > 0)
        for (; k < count; ++k)
            if (oo_voice_entry_key(&list->entries[k]) == key) break;
    return k == count ? -1 : k;
}

/* ---- the installed languages ---- */

static const uint16_t k_orpheus[] = {'O', 'r', 'p', 'h', 'e', 'u', 's', 0};

/* A3s.dll 0x23425280: a file's first 124 bytes, its header: 1 when all of
 * them were read. When the read fails the original leaves the file open. */
static uint8_t read_head(const uint16_t *path, oo_file_header *h)
{
    void *f = oo_plat_open(path);
    uint32_t got = 0;
    if (f == OO_NO_HANDLE) return 0;
    if (!oo_plat_read(f, h, 0x7C, &got)) return 0;
    oo_plat_close(f);
    return got == 0x7C;
}

/* A3s.dll 0x23425020: 1 when something in `folder` matches `pattern`. The
 * original's path has room for 260 characters: longer ones overrun its
 * stack. It closes the search even when there is none. */
static uint8_t pattern_exists(const uint16_t *folder, const uint16_t *pattern)
{
    uint16_t path[520];
    uint8_t is_dir;
    void *f;
    wcopy(path, folder);
    wcat(path, pattern);
    f = oo_plat_find(path, &is_dir);
    oo_plat_find_close(f);
    return f != OO_NO_HANDLE;
}

/* A3s.dll 0x23423100: the next record, with no check on the 100. Its name
 * is up to 64 characters from `text`, padded with zeros (wcsncpy), and
 * ends at the 64th. */
static int32_t language_add(oo_language_list *list, const uint16_t *text, int32_t id, int16_t v0, int16_t v1,
                            int16_t f88)
{
    oo_language_rec *r = &list->recs[list->count];
    int k = 0;
    r->id = id;
    for (; k < 64 && text[k]; ++k) r->name[k] = text[k];
    for (; k < 64; ++k) r->name[k] = 0;
    r->name[63] = 0;
    r->version[0] = v0;
    r->version[1] = v1;
    r->f88 = f88;
    return ++list->count;
}

/* A3s.dll 0x234230E0: by id, unsigned */
static int language_compare(const void *a, const void *b)
{
    const uint32_t x = (uint32_t)((const oo_language_rec *)a)->id, y = (uint32_t)((const oo_language_rec *)b)->id;
    return y <= x ? y < x : -1;
}

/* A3s.dll 0x234237B0 */
static void language_sort(oo_language_list *list)
{
    if (list->count >= 2) oo_crt_qsort(list->recs, (uint32_t)list->count, sizeof list->recs[0], language_compare);
}

/* A3s.dll 0x234269C0 */
int32_t oo_language_list_build(oo_language_list *list)
{
    static const uint16_t k_vcx[] = {'*', '.', 'v', 'c', 'x', 0};
    uint16_t pattern[520], path[520], name[260];
    oo_file_header head;
    uint32_t attributes = 0;
    size_t folder;
    void *find;

    OO_COVER("language_list_build");
    if (list->users) {
        OO_COVER("language_list_build/again");
        ++list->users;
        return list->count;
    }
    list->users = 1;
    if (!oo_global_tts_folder()[0]) oo_language_folders_init();
    oo_plat_languages_ahead(oo_global_tts_folder()); /* OpenOrpheus's own */
    wcopy(pattern, oo_global_tts_folder());
    wcopy(path, oo_global_tts_folder());
    folder = wlen(path);
    wcat_ascii(pattern, "?????");
    list->count = 0;
    find = oo_plat_find_first(pattern, &attributes, name);
    if (find != OO_NO_HANDLE) {
        do {
            const uint16_t dot[] = {'.', 0}, dots[] = {'.', '.', 0};
            uint32_t id;
            size_t at;
            if (!(attributes & 0x10) || wsame(name, dot) || wsame(name, dots)) continue;
            id = oo_crt_wcstoul(name, NULL, 10);
            if (!id) continue;
            /* <folder>00001\00001.tts */
            path[folder] = 0;
            wcat_5d(path, (int32_t)id);
            wcat_ascii(path, "\\");
            at = wlen(path);
            wcat_5d(path, (int32_t)id);
            wcat_ascii(path, ".tts");
            if (!read_head(path, &head) || !oo_file_header_check(&head, k_orpheus)) continue;
            path[at] = 0;
            if (pattern_exists(path, k_vcx)) {
                /* The name comes from the header's description, which the
                 * original reads on into the version, the word at +0x78 and
                 * then, on its stack, the entry's attributes, when it finds
                 * no terminator before them. */
                uint16_t text[64] = {0};
                memcpy(text, head.description, sizeof head.description);
                text[32] = (uint16_t)head.version[0];
                text[33] = (uint16_t)head.version[1];
                text[34] = (uint16_t)head.f78;
                text[35] = (uint16_t)(head.f78 >> 16);
                text[36] = (uint16_t)attributes;
                text[37] = (uint16_t)(attributes >> 16);
                OO_COVER("language_list_build/add");
                language_add(list, text, (int32_t)id, (int16_t)head.version[0], (int16_t)head.version[1],
                             (int16_t)head.f78);
            }
        } while (oo_plat_find_next(find, &attributes, name));
        oo_plat_find_close(find);
    }
    language_sort(list);
    return list->count;
}

/* A3s.dll 0x23423070. The records are emptied from 0x23480228, a record
 * nothing writes: zeros. */
void oo_language_list_release(oo_language_list *list)
{
    OO_COVER("language_list_release");
    if (list->users) --list->users;
    if (!list->users) {
        memset(list->recs, 0, sizeof list->recs);
        list->count = 0;
    }
}

/* ---- the voice lists in the settings folder (InstalledVoices.vcn, UserVoices.vcn) ---- */

#define VTAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* A3s.dll 0x23424E30: the chunks of a voice list file, in the order the
 * original writes them, with the bytes each voice takes in them; the
 * original lists VCDP twice, and so writes it twice. The original fills
 * this table in at 0x23483E38 before each read and write; nothing else
 * reads it. */
static const struct vcn_chunk {
    uint32_t tag, width;
} k_vcn_chunks[22] = {
    {VTAG('U', 'N', 'M', 'V'), 4},  {VTAG('U', 'V', 'I', 'X'), 4},  {VTAG('V', 'U', 'I', 'D'), 4},
    {VTAG('V', 'L', 'D', 'D'), 4},  {VTAG('V', 'S', 'W', 'T'), 4},  {VTAG('V', 'B', 'I', 'X'), 4},
    {VTAG('V', 'F', 'I', 'L'), 84}, {VTAG('V', 'N', 'A', 'M'), 64}, {VTAG('V', 'B', 'N', 'M'), 64},
    {VTAG('V', 'C', 'S', 'F'), 4},  {VTAG('V', 'C', 'A', 'H'), 4},  {VTAG('V', 'C', 'A', 'T'), 4},
    {VTAG('V', 'C', 'D', 'P'), 4},  {VTAG('V', 'C', 'D', 'P'), 4},  {VTAG('V', 'C', 'I', 'N'), 4},
    {VTAG('V', 'C', 'G', 'E'), 4},  {VTAG('V', 'C', 'A', 'G'), 4},  {VTAG('V', 'C', 'H', 'Z'), 4},
    {VTAG('V', 'C', 'V', 'C'), 4},  {VTAG('V', 'C', 'P', 'L'), 4},  {VTAG('V', 'C', 'M', 'T'), 4},
    {0, 0}};

/* An entry's field for a column of words, or its string's start and
 * width for a column of strings; NULL for neither. */
static int32_t *vcn_word(oo_voice_entry *e, uint32_t tag)
{
    uint8_t *const base = (uint8_t *)e;
    switch (tag) {
    case VTAG('V', 'L', 'D', 'D'): return &e->file;
    case VTAG('V', 'S', 'W', 'T'): return &e->idle;
    case VTAG('V', 'B', 'I', 'X'): return &e->index;
    case VTAG('V', 'C', 'M', 'T'): return &e->method;
    /* the flags, two more words and the voice's settings, all 32-bit */
    case VTAG('V', 'C', 'S', 'F'): return (int32_t *)(void *)(base + 0x0E8);
    case VTAG('V', 'C', 'A', 'H'): return (int32_t *)(void *)(base + 0x0EC);
    case VTAG('V', 'C', 'A', 'T'): return (int32_t *)(void *)(base + 0x0F0);
    case VTAG('V', 'C', 'D', 'P'): return (int32_t *)(void *)(base + 0x0F4);
    case VTAG('V', 'C', 'I', 'N'): return (int32_t *)(void *)(base + 0x0F8);
    case VTAG('V', 'C', 'G', 'E'): return (int32_t *)(void *)(base + 0x0FC);
    case VTAG('V', 'C', 'A', 'G'): return (int32_t *)(void *)(base + 0x100);
    case VTAG('V', 'C', 'H', 'Z'): return (int32_t *)(void *)(base + 0x104);
    case VTAG('V', 'C', 'V', 'C'): return (int32_t *)(void *)(base + 0x108);
    case VTAG('V', 'C', 'P', 'L'): return (int32_t *)(void *)(base + 0x10C);
    default: return NULL;
    }
}

static uint16_t *vcn_text(oo_voice_entry *e, uint32_t tag, uint32_t *width)
{
    switch (tag) {
    case VTAG('V', 'F', 'I', 'L'): *width = 42; return e->name;
    case VTAG('V', 'N', 'A', 'M'): *width = 32; return e->voice_name;
    case VTAG('V', 'B', 'N', 'M'): *width = 32; return e->voice_name + 32;
    default: return NULL;
    }
}

/* the list's two files in the settings folder */
static uint8_t vcn_paths(int32_t which, uint16_t *vcn, uint16_t *ini)
{
    const char *const name = which == 1 ? "\\InstalledVoices" : "\\UserVoices";
    if (which != 0 && which != 1) return 0;
    wcopy(vcn, oo_global_settings_folder());
    wcopy(ini, oo_global_settings_folder());
    wcat_ascii(vcn, name);
    wcat_ascii(vcn, ".vcn");
    wcat_ascii(ini, name);
    wcat_ascii(ini, ".ini");
    return 1;
}

/* A3s.dll 0x23425940: 1 when the directory has every chunk of the table */
static uint8_t vcn_has_chunks(const uint8_t *dir, uint32_t count, const struct vcn_chunk *t)
{
    uint8_t found = 1;
    do {
        uint32_t k;
        if (!t->tag) break;
        found = 0;
        for (k = 0; k < count && !found; ++k)
            if (get32(dir + 12 * (size_t)k) == t->tag) found = 1;
        ++t;
    } while (found);
    return found;
}

/* A3s.dll 0x23425980 */
uint8_t oo_voice_list_read(int32_t which, oo_voice_list *list)
{
    uint16_t vcn[540], ini[540];
    uint8_t *data;
    uint32_t size, got = 0;
    int32_t chunks, c, k;
    void *f;

    OO_COVER("voice_list_read");
    if (!vcn_paths(which, vcn, ini)) return 0;
    f = oo_plat_open(vcn);
    if (f == OO_NO_HANDLE) {
        OO_COVER("voice_list_read/ini");
        f = oo_plat_open(ini);
        if (f == OO_NO_HANDLE) return 0;
    }
    size = oo_plat_file_size(f);
    if (size == 0xFFFFFFFFu || !size) return 0; /* the original leaves the file open */
    data = (uint8_t *)oo_plat_new(size);
    if (!oo_plat_read(f, data, size, &got) || got != size) {
        OO_COVER("voice_list_read/short");
        oo_plat_free(data);
        oo_plat_close(f);
        return 0;
    }
    oo_plat_close(f);
    /* the original keeps the copy from here when it gives up */
    chunks = (int32_t)get32(data);
    if (!chunks || chunks > 200) return 0;
    if (!vcn_has_chunks(data + 4, (uint32_t)chunks, k_vcn_chunks)) {
        OO_COVER("voice_list_read/incomplete");
        return 0;
    }
    for (c = 0; c < chunks; ++c) {
        const uint8_t *const dir = data + 4 + 12 * (size_t)c;
        const uint32_t tag = get32(dir), off = get32(dir + 4), len = get32(dir + 8);
        const uint8_t *const col = data + off;
        if (off > size || off + len > size) {
            OO_COVER("voice_list_read/outside");
            continue;
        }
        if (tag == VTAG('U', 'N', 'M', 'V')) {
            oo_buffer *b = list->buf;
            list->count = (int32_t)get32(col);
            if (b) {
                oo_buffer_release(b);
                oo_plat_free(b);
            }
            b = (oo_buffer *)oo_plat_new((uint32_t)sizeof(oo_buffer));
            list->buf = b ? oo_buffer_init(b, 1, (int32_t)sizeof(oo_voice_entry)) : NULL;
            list->entries = (oo_voice_entry *)oo_buffer_reserve(list->buf, list->count);
        } else if (tag == VTAG('U', 'V', 'I', 'X')) {
            list->f008 = (int32_t)get32(col);
        } else if (tag == VTAG('V', 'U', 'I', 'D')) {
            for (k = 0; k < list->count; ++k) {
                const uint32_t key = get32(col + 4 * (size_t)k);
                list->entries[k].f000 = (uint16_t)key;
                list->entries[k].lang = (int16_t)(key >> 16);
            }
        } else {
            for (k = 0; k < list->count; ++k) {
                uint32_t width;
                int32_t *word = vcn_word(&list->entries[k], tag);
                uint16_t *text = vcn_text(&list->entries[k], tag, &width);
                if (word) {
                    *word = (int32_t)get32(col + 4 * (size_t)k);
                } else if (text) {
                    /* to the terminator, however long, as in the original */
                    const uint8_t *src = col + 2 * (size_t)width * (size_t)k;
                    do {
                        *text = (uint16_t)(src[0] | src[1] << 8);
                        src += 2;
                    } while (*text++);
                } else {
                    break;
                }
            }
        }
    }
    oo_plat_free(data);
    for (k = 0; k < list->count; ++k) {
        list->entries[k].header = NULL;
        list->entries[k].lang_data = NULL;
        list->entries[k].users = 0;
    }
    list->users = 1;
    return 1;
}

/* A3s.dll 0x234261D0 */
uint8_t oo_voice_list_write(int32_t which, const oo_voice_list *list)
{
    uint16_t vcn[540], ini[540];
    uint8_t *dir, *buf;
    uint32_t off, written = 0;
    int32_t c, k;
    void *f;

    OO_COVER("voice_list_write");
    if (!vcn_paths(which, vcn, ini)) return 0;
    f = oo_plat_create(vcn);
    if (f == OO_NO_HANDLE) return 0;
    oo_plat_delete(ini);
    /* the directory: the count and the list's word, then a column each */
    dir = (uint8_t *)oo_plat_new(21 * 12);
    put32(dir, k_vcn_chunks[0].tag);
    put32(dir + 4, 256);
    put32(dir + 8, k_vcn_chunks[0].width);
    off = 256 + k_vcn_chunks[0].width;
    put32(dir + 12, k_vcn_chunks[1].tag);
    put32(dir + 16, off);
    put32(dir + 20, k_vcn_chunks[1].width);
    off += k_vcn_chunks[1].width;
    for (c = 2; c < 21; ++c) {
        const uint32_t len = (uint32_t)oo_imul32(list->count, (int32_t)k_vcn_chunks[c].width);
        put32(dir + 12 * c, k_vcn_chunks[c].tag);
        put32(dir + 12 * c + 4, off);
        put32(dir + 12 * c + 8, len);
        off += len;
    }
    buf = (uint8_t *)oo_plat_new(off); /* not cleared */
    put32(buf, 21);
    memcpy(buf + 4, dir, 21 * 12);
    for (c = 0; c < 21; ++c) {
        const uint32_t tag = get32(dir + 12 * c);
        uint8_t *const col = buf + get32(dir + 12 * c + 4);
        if (tag == VTAG('U', 'N', 'M', 'V')) {
            put32(col, (uint32_t)list->count);
        } else if (tag == VTAG('U', 'V', 'I', 'X')) {
            put32(col, (uint32_t)list->f008);
        } else if (tag == VTAG('V', 'U', 'I', 'D')) {
            for (k = 0; k < list->count; ++k) put32(col + 4 * (size_t)k, oo_voice_entry_key(&list->entries[k]));
        } else {
            for (k = 0; k < list->count; ++k) {
                uint32_t width;
                const int32_t *word = vcn_word(&list->entries[k], tag);
                const uint16_t *text = vcn_text(&list->entries[k], tag, &width);
                if (word) {
                    put32(col + 4 * (size_t)k, (uint32_t)*word);
                } else if (text) {
                    uint8_t *dst = col + 2 * (size_t)width * (size_t)k;
                    do {
                        dst[0] = (uint8_t)*text;
                        dst[1] = (uint8_t)(*text >> 8);
                        dst += 2;
                    } while (*text++);
                }
            }
        }
    }
    oo_plat_write(f, buf, off, &written);
    oo_plat_close(f);
    oo_plat_free(dir);
    oo_plat_free(buf);
    return written == off;
}

/* ---- the voice list as the engine makes it at start-up ---- */

/* A3s.dll 0x23422E90: the header's extra table freed */
static void header_free_extra(oo_voice_header *h)
{
    if (h->extra) {
        oo_plat_free(h->extra);
        h->extra = NULL;
    }
}

/* A3s.dll 0x23422F60: a header copied, its extra table with it */
static void header_copy(oo_voice_header *dst, const oo_voice_header *src)
{
    memcpy(dst, src, sizeof *dst);
    if (src->extra) {
        dst->extra = oo_plat_new(4 * dst->unit_count);
        memcpy(dst->extra, src->extra, 4 * (size_t)dst->unit_count);
    }
}

/* A3s.dll 0x23424160 */
oo_voice_list *oo_voice_list_init(oo_voice_list *l)
{
    OO_COVER("voice_list_init");
    l->users = 0;
    l->count = 0;
    l->f008 = 0x8000;
    l->f00C = -1;
    l->f010 = -1;
    l->folder[0] = 0;
    l->buf = NULL;
    l->entries = NULL;
    return l;
}

/* A3s.dll 0x23424630 */
int32_t oo_voice_list_clear(oo_voice_list *l)
{
    int32_t k;
    OO_COVER("voice_list_clear");
    for (k = 0; k < l->count; ++k) {
        oo_voice_entry *const e = l->entries ? &l->entries[k] : NULL;
        if (!e) continue;
        if (e->header) {
            oo_voice_header *const h = e->header;
            header_free_extra(h);
            oo_plat_free(h);
            l->entries[k].header = NULL;
        }
        if (l->entries[k].lang_data) {
            oo_plat_free(l->entries[k].lang_data);
            l->entries[k].lang_data = NULL;
        }
    }
    if (l->buf) {
        oo_buffer *const b = l->buf;
        oo_buffer_release(b);
        oo_plat_free(b);
    }
    l->users = 0;
    l->count = 0;
    l->buf = NULL;
    l->entries = NULL;
    l->f008 = 0x8000;
    l->f00C = -1;
    l->f010 = -1;
    return -1;
}

/* A3s.dll 0x23424880 */
int32_t oo_voice_list_release(oo_voice_list *l)
{
    OO_COVER("voice_list_release");
    if (l->users) --l->users;
    if (!l->users) return oo_voice_list_clear(l);
    return l->users;
}

/* the list's buffer the first time, as append and copy_objects make it */
static void list_open(oo_voice_list *l)
{
    if (!l->users) {
        oo_buffer *b = (oo_buffer *)oo_plat_new((uint32_t)sizeof(oo_buffer));
        l->users = 1;
        l->buf = b ? oo_buffer_init(b, 1, (int32_t)sizeof(oo_voice_entry)) : NULL;
    }
}

/* A3s.dll 0x23423840: an entry copied, its header and language data with
 * it; its key replaced unless `key` is -1 */
void oo_voice_entry_copy(oo_voice_entry *dst, const oo_voice_entry *src, int32_t key)
{
    memcpy(dst, src, sizeof *dst);
    dst->users = 0;
    dst->idle = -1;
    if (key != -1) {
        dst->f000 = (uint16_t)key;
        dst->lang = (int16_t)((uint32_t)key >> 16);
    }
    if (src->header) {
        oo_voice_header *h = (oo_voice_header *)oo_plat_new((uint32_t)sizeof(oo_voice_header));
        if (h) {
            oo_voice_header_defaults(h);
            oo_voice_header_reset(h);
        }
        dst->header = h;
        header_copy(h, src->header);
    }
    if (src->lang_data) {
        dst->lang_data = (oo_language_data *)oo_plat_new((uint32_t)sizeof(oo_language_data));
        memcpy(dst->lang_data, src->lang_data, sizeof(oo_language_data));
    }
}

/* A3s.dll 0x23424190 */
int32_t oo_voice_list_append(oo_voice_list *l, const oo_voice_entry *e, uint8_t new_key)
{
    int32_t key = -1;
    OO_COVER("voice_list_append");
    list_open(l);
    if (new_key) {
        OO_COVER("voice_list_append/key");
        key = (int32_t)((uint32_t)l->f008 + (oo_voice_entry_key(e) & 0xFFFF0000u));
        ++l->f008;
    }
    l->entries = (oo_voice_entry *)oo_buffer_reserve(l->buf, l->count + 1);
    oo_voice_entry_copy(&l->entries[l->count], e, key);
    return ++l->count;
}

/* A3s.dll 0x23424260 */
void oo_voice_list_copy_objects(oo_voice_list *l, int32_t k, const oo_voice_entry *src)
{
    OO_COVER("voice_list_copy_objects");
    list_open(l);
    if (src->header) {
        oo_voice_header *h = (oo_voice_header *)oo_plat_new((uint32_t)sizeof(oo_voice_header));
        l->entries[k].header = h ? oo_voice_header_init(h) : NULL;
        header_copy(l->entries[k].header, src->header);
    }
    if (src->lang_data) {
        l->entries[k].lang_data = (oo_language_data *)oo_plat_new((uint32_t)sizeof(oo_language_data));
        memcpy(l->entries[k].lang_data, src->lang_data, sizeof(oo_language_data));
    }
}

/* A3s.dll 0x234243A0 */
uint8_t oo_voice_list_release_entry(oo_voice_list *l, int32_t k)
{
    OO_COVER("voice_list_release_entry");
    if (!l->users) return 0;
    oo_voice_entry_release(&l->entries[k]);
    return 1;
}

/* A3s.dll 0x23423190: two entries' settings, from +0xE8: three words, then
 * eight */
static uint8_t settings_same(const uint8_t *a, const uint8_t *b)
{
    int k;
    if (get32(a) != get32(b) || get32(a + 4) != get32(b + 4) || get32(a + 8) != get32(b + 8)) return 0;
    for (k = 0; k < 8; ++k)
        if (get32(a + 12 + 4 * k) != get32(b + 12 + 4 * k)) return 0;
    return 1;
}

/* A3s.dll 0x234234B0 */
static uint8_t entry_same(const oo_voice_entry *a, const oo_voice_entry *b)
{
    if (oo_voice_entry_key(a) != oo_voice_entry_key(b) || a->index != b->index) return 0;
    if (!wsame(a->name, b->name) || !wsame(a->voice_name, b->voice_name) || !wsame(a->voice_name + 32, b->voice_name + 32))
        return 0;
    return settings_same((const uint8_t *)a + 0xE8, (const uint8_t *)b + 0xE8);
}

/* A3s.dll 0x234243D0: entry by entry. (With no entries the original reads
 * through NULL; this one does not get that far.) */
uint8_t oo_voice_list_same(const oo_voice_list *l, const oo_voice_list *other)
{
    uint8_t same = 1;
    int32_t k;
    OO_COVER("voice_list_same");
    if (!other || l->count != other->count) return 0;
    for (k = 0; k < l->count && same; ++k)
        if (!l->entries || !other->entries || !entry_same(&l->entries[k], &other->entries[k])) same = 0;
    return same;
}

/* A3s.dll 0x234245B0: by its second name (+0xA8) and language */
int32_t oo_voice_list_find_name(const oo_voice_list *l, const uint16_t *name, int32_t lang)
{
    int32_t k;
    OO_COVER("voice_list_find_name");
    for (k = 0; k < l->count; ++k)
        if (lang == l->entries[k].lang && wsame(name, l->entries[k].voice_name + 32)) break;
    return k == l->count ? -1 : k;
}

/* A3s.dll 0x23424700. The slot the last entry moved out of has its header
 * and language data cleared, so that the entry it was copied to keeps
 * them. */
uint8_t oo_voice_list_remove(oo_voice_list *l, int32_t k)
{
    int32_t i;
    OO_COVER("voice_list_remove");
    if (!l->users) return 0;
    oo_voice_entry_release(&l->entries[k]);
    for (i = k + 1; i < l->count; ++i) memcpy(&l->entries[i - 1], &l->entries[i], sizeof l->entries[0]);
    if (--l->count <= 0) {
        oo_voice_list_clear(l);
    } else {
        l->entries[l->count].header = NULL;
        l->entries[l->count].lang_data = NULL;
        l->entries = (oo_voice_entry *)oo_buffer_reserve(l->buf, l->count);
    }
    return 1;
}

/* A3s.dll 0x234247D0 */
uint8_t oo_voice_list_copy(oo_voice_list *l, const oo_voice_list *src, uint8_t new_keys)
{
    uint8_t all = 1;
    int32_t k;
    OO_COVER("voice_list_copy");
    if (!src) return 0;
    oo_voice_list_clear(l);
    for (k = 0; k < src->count; ++k) {
        const int32_t n = oo_voice_list_append(l, &src->entries[k], new_keys);
        all = (uint8_t)(all && n == k + 1);
    }
    return all;
}

/* A3s.dll 0x23424460: flagged 0x1000 first, then by key */
static int entry_compare(const void *a, const void *b)
{
    const oo_voice_entry *x = (const oo_voice_entry *)a, *y = (const oo_voice_entry *)b;
    const uint32_t fx = get32((const uint8_t *)x + 0xE8), fy = get32((const uint8_t *)y + 0xE8);
    const uint32_t kx = oo_voice_entry_key(x), ky = oo_voice_entry_key(y);
    if ((fx & 0x1000) && !(fy & 0x1000)) return -1;
    if (!(fx & 0x1000) && (fy & 0x1000)) return 1;
    if (kx < ky) return -1;
    return kx > ky;
}

/* A3s.dll 0x23424840 */
void oo_voice_list_sort(oo_voice_list *l)
{
    OO_COVER("voice_list_sort");
    if (l->count >= 2) oo_crt_qsort(l->entries, (uint32_t)l->count, (uint32_t)sizeof l->entries[0], entry_compare);
}

/* A3s.dll 0x234231F0: the scan's template entry */
void oo_voice_entry_template(oo_voice_entry *e)
{
    uint8_t *const base = (uint8_t *)e;
    static const int32_t settings[11] = {0, 0, 0, 100, 50, 0, 4, 0, 100, 0, 2}; /* +0xE8 to +0x110 */
    int k;
    e->file = -1;
    e->idle = -1;
    e->f000 = 0;
    e->lang = 0;
    e->users = 0;
    e->index = 0;
    e->name[0] = 0; /* from 0x234441C8: empty */
    e->voice_name[0] = 0;
    e->voice_name[32] = 0;
    for (k = 0; k < 11; ++k) put32(base + 0xE8 + 4 * k, (uint32_t)settings[k]);
    e->header = NULL;
    e->lang_data = NULL;
}

/* A3s.dll 0x234233B0: an entry from a voice's header */
static void entry_from_header(oo_voice_entry *e, oo_voice_header *h, oo_language_data *lang_data)
{
    uint8_t *const base = (uint8_t *)e;
    int k;
    e->f000 = (uint16_t)h->uid;
    e->lang = (int16_t)((uint32_t)h->uid >> 16);
    e->users = 0;
    e->file = -1;
    e->idle = -1;
    /* the header's name twice, padded with zeros (wcsncpy) */
    for (k = 0; k < 32 && h->name[k]; ++k) e->voice_name[k] = e->voice_name[32 + k] = h->name[k];
    for (; k < 32; ++k) e->voice_name[k] = e->voice_name[32 + k] = 0;
    put32(base + 0xEC, 0);
    put32(base + 0xF0, 0);
    put32(base + 0xE8, h->flags);
    put32(base + 0xF4, (uint32_t)h->pitch);
    put32(base + 0xF8, (uint32_t)h->f118);
    put32(base + 0xFC, h->gender);
    put32(base + 0x100, h->age);
    put32(base + 0x104, (uint32_t)h->f120);
    put32(base + 0x108, (uint32_t)h->f11C);
    put32(base + 0x10C, 0);
    e->method = 2;
    if (h->flags & 0x20) e->method = 1;
    e->header = h;
    if (h->flags & 0x10) e->method = 0;
    e->lang_data = lang_data;
}

/* A3s.dll 0x234237D0: the template let go */
static void entry_template_end(oo_voice_entry *e)
{
    oo_voice_entry_release(e);
    if (e->users) {
        oo_voice_header *const h = e->header;
        e->users = 0;
        if (h) {
            header_free_extra(h);
            oo_plat_free(h);
        }
        if (e->lang_data) oo_plat_free(e->lang_data);
    }
    e->header = NULL;
    e->lang_data = NULL;
}

/* A3s.dll 0x23426F70 */
int32_t oo_voice_list_scan(oo_voice_list *found, const oo_language_list *langs)
{
    static const uint16_t k_unit[] = {'O', 'r', 'p', 'h', 'e', 'u', 's', 'U', 'n', 'i', 't', 0};
    static const uint16_t k_vcx[] = {'*', '.', 'v', 'c', 'x', 0};
    oo_cached_file file;
    oo_voice_entry tmpl;
    oo_voice_header *h;
    oo_language_data *lang_data;
    int32_t count, k;

    OO_COVER("voice_list_scan");
    memset(&tmpl, 0, sizeof tmpl); /* the original's is on its stack: only what its constructor sets is set */
    memset(&file, 0, sizeof file);
    file.view.file = OO_NO_HANDLE;
    file.view.mapping = OO_NO_HANDLE;
    file.id = -1;
    oo_voice_entry_template(&tmpl);
    if (found->users) {
        OO_COVER("voice_list_scan/again");
        ++found->users;
        count = found->count;
        entry_template_end(&tmpl);
        oo_file_unmap(&file.view);
        return count;
    }
    oo_voice_list_clear(found);
    /* 0 when an Orpheus.dll beside the engine marks the formant-only edition;
     * kept where TTSVersion reads it (its flag 4) */
    *oo_global_without_orpheus_dll() = oo_plat_all_voices();
    if (!oo_global_tts_folder()[0]) oo_language_folders_init();
    wcopy(found->folder, oo_global_tts_folder());
    h = (oo_voice_header *)oo_plat_new((uint32_t)sizeof(oo_voice_header));
    h = h ? oo_voice_header_init(h) : NULL;
    lang_data = (oo_language_data *)oo_plat_new((uint32_t)sizeof(oo_language_data));
    for (k = 0; k < langs->count; ++k) {
        const int32_t id = k < 0 || k >= langs->count ? 0 : langs->recs[k].id;
        uint16_t sub[16], folder[540], path[540], name[260];
        uint32_t attributes = 0;
        void *find;
        sub[0] = 0;
        wcat_5d(sub, id);
        wcat_ascii(sub, "\\");
        wcopy(folder, oo_global_tts_folder());
        wcat(folder, sub);
        wcopy(path, folder);
        wcat(path, k_vcx);
        find = oo_plat_find_first(path, &attributes, name);
        if (find == OO_NO_HANDLE) continue;
        do {
            const uint16_t dot[] = {'.', 0}, dots[] = {'.', '.', 0};
            oo_file_header head;
            uint8_t first[160];
            if ((attributes & 0x10) || wsame(name, dot) || wsame(name, dots)) goto next;
            wcopy(path, folder);
            wcat(path, name);
            oo_cached_file_open(&file, path, id, 1);
            /* the file's header, or the blank one at 0x23483DB8, which nothing writes */
            memset(first, 0, sizeof first);
            if (file.view.data) memcpy(first, file.view.data, sizeof first);
            memcpy(&head, first, sizeof head);
            if (head.size && wsame(k_unit, head.format) && head.version[0] == 3) {
                const int32_t units = (int32_t)get32(first + 0x7C);
                int32_t u;
                OO_COVER("voice_list_scan/file");
                /* the original copies room for 8 units' offsets: more read past its copy */
                for (u = 0; u < units && u < 8; ++u) {
                    const uint8_t *const unit = (const uint8_t *)file.view.data + get32(first + 0x80 + 4 * u);
                    oo_voice_header_reset(h);
                    oo_voice_header_parse(h, unit, 0);
                    if ((uint32_t)(uint16_t)((uint32_t)h->uid >> 16) != (uint32_t)id) break;
                    if (!*oo_global_without_orpheus_dll() && (h->flags & 0x30)) break;
                    OO_COVER("voice_list_scan/voice");
                    entry_from_header(&tmpl, h, lang_data);
                    wcopy(tmpl.name, sub);
                    wcat(tmpl.name, name);
                    tmpl.index = u;
                    tmpl.file = -1;
                    tmpl.header = NULL;
                    tmpl.lang_data = NULL;
                    oo_voice_list_append(found, &tmpl, 0);
                }
            }
            /* the file let go: unmapped and closed, or its copy freed */
            if (file.users == 0 || file.users == 1) {
                if (file.mapped) {
                    if (file.view.data) oo_plat_unmap(file.view.data);
                    if (file.view.mapping && file.view.mapping != OO_NO_HANDLE) oo_plat_close(file.view.mapping);
                    if (file.view.file != OO_NO_HANDLE) oo_plat_close(file.view.file);
                } else if (file.view.data) {
                    oo_plat_free((void *)file.view.data);
                }
            }
        next:
            file.view.data = NULL;
            file.view.size = 0;
            file.users = 0;
            file.mapped = 0;
            file.view.file = OO_NO_HANDLE;
            file.view.mapping = OO_NO_HANDLE;
            file.id = -1;
        } while (oo_plat_find_next(find, &attributes, name));
        oo_plat_find_close(find);
    }
    if (h) {
        header_free_extra(h);
        oo_plat_free(h);
    }
    if (lang_data) oo_plat_free(lang_data);
    count = found->count;
    entry_template_end(&tmpl);
    return count;
}

/* A3s.dll 0x23426CF0: every file of a cache let go */
void oo_cached_files_release_all(oo_cached_file *table)
{
    int k;
    OO_COVER("cached_files_release_all");
    for (k = 0; k < OO_CACHED_FILES; ++k) {
        oo_cached_file *const f = &table[k];
        if (f->mapped) {
            if (f->view.data) oo_plat_unmap(f->view.data);
            if (f->view.mapping && f->view.mapping != OO_NO_HANDLE) oo_plat_close(f->view.mapping);
            if (f->view.file != OO_NO_HANDLE) oo_plat_close(f->view.file);
            f->view.mapping = OO_NO_HANDLE;
            f->view.file = OO_NO_HANDLE;
            f->view.size = 0;
            f->view.data = NULL;
        } else if (f->view.data) {
            oo_plat_free(f->view.data);
            f->view.data = NULL;
        }
        f->path[0] = 0;
        f->users = 0;
        f->id = -1;
        f->mapped = 0;
    }
}

/* Not the original's: OpenOrpheus changes some voices' defaults (its voice
 * files in data/, docs/languages.md), which the original never had to. When the voices installed differ from those the last start saved,
 * each voice of the users' list whose settings are still the defaults it
 * saved then takes the new defaults; a voice whose settings the user changed
 * keeps them, as the original keeps every voice's. With the original's voice
 * files the defaults never change, and this changes nothing. */
static void follow_new_defaults(oo_voice_list *list, const oo_voice_list *was, const oo_voice_list *now)
{
    int32_t k;
    OO_COVER("voice_list_build/new_defaults");
    for (k = 0; k < list->count; ++k) {
        oo_voice_entry *const e = &list->entries[k];
        const int32_t i = oo_voice_list_find_name(was, e->voice_name + 32, e->lang);
        const int32_t j = oo_voice_list_find_name(now, e->voice_name + 32, e->lang);
        if (i == -1 || j == -1) continue;
        if (!memcmp(&e->shape, &was->entries[i].shape, sizeof e->shape)) {
            OO_COVER("voice_list_build/new_defaults/taken");
            memcpy(&e->shape, &now->entries[j].shape, sizeof e->shape);
        }
    }
}

/* Not the original's: an installed voice's number (its key) given back to it
 * in the users' list. The original's configuration program numbers every voice
 * anew, from 0x8000, whenever a voice is made or edited, the installed ones
 * too, and nothing of the original's minds; but what a program keeps of a voice
 * is its number (NVDA's settings, the SAPI voices' tokens), and it says which
 * voice is the same one in another language. An installed voice's number that
 * the list has not goes to the voice of its name, or else to the first based on
 * it (renamed). A voice made by the user keeps its own. */
static void restore_keys(oo_voice_list *list, const oo_voice_list *installed)
{
    int32_t i, k;
    OO_COVER("voice_list_build/keys");
    for (i = 0; i < installed->count; ++i) {
        const oo_voice_entry *const v = &installed->entries[i];
        int32_t found = -1;
        if (oo_voice_list_find_key(list, oo_voice_entry_key(v)) != -1) continue;
        for (k = 0; k < list->count; ++k) {
            const oo_voice_entry *const e = &list->entries[k];
            if (e->lang != v->lang || e->f000 < 0x8000 || !wsame(e->voice_name + 32, v->voice_name + 32)) continue;
            if (found == -1) found = k;
            if (wsame(e->voice_name, v->voice_name)) {
                found = k;
                break;
            }
        }
        if (found == -1) continue;
        OO_COVER("voice_list_build/keys/restored");
        list->entries[found].f000 = v->f000;
    }
}

/* A3s.dll 0x23427610. OpenOrpheus adds follow_new_defaults where what is
 * installed changed, and restore_keys. */
uint8_t oo_voice_list_build(oo_voice_list *list, const oo_language_list *langs)
{
    void **const lock = oo_global_data_lock_slot();
    oo_voice_list *const installed = oo_global_installed_voices();
    oo_voice_list *tmp;
    int32_t k;

    OO_COVER("voice_list_build");
    if (!*lock) *lock = oo_plat_lock_new();
    if (*lock) oo_plat_lock(*lock);
    if (installed->users) {
        OO_COVER("voice_list_build/again");
        ++installed->users;
        ++list->users;
        if (*lock) oo_plat_unlock(*lock);
        return 1;
    }
    tmp = (oo_voice_list *)oo_plat_new((uint32_t)sizeof(oo_voice_list));
    if (tmp) tmp = oo_voice_list_init(tmp);
    if (tmp) {
        if (!oo_global_tts_folder()[0]) oo_language_folders_init();
        oo_voice_list_read(0, list);
        wcopy(list->folder, oo_global_tts_folder());
        oo_voice_list_read(1, tmp);
        wcopy(tmp->folder, oo_global_tts_folder());
        if (oo_voice_list_scan(installed, langs)) {
            if (!list->count) oo_voice_list_copy(list, installed, 0);
            if (oo_plat_keeps_voice_keys()) restore_keys(list, installed);
            oo_voice_list_sort(list);
            oo_voice_list_sort(installed);
            oo_voice_list_sort(tmp);
            if (!oo_voice_list_same(tmp, installed)) {
                /* what is installed changed: the file anew, the users' list kept to it */
                OO_COVER("voice_list_build/changed");
                follow_new_defaults(list, tmp, installed);
                oo_voice_list_copy(tmp, installed, 0);
                oo_voice_list_write(1, tmp);
                for (k = 0; k < list->count;) {
                    const oo_voice_entry *const e = &list->entries[k];
                    if (oo_voice_list_find_name(tmp, e->voice_name + 32, e->lang) == -1) oo_voice_list_remove(list, k);
                    else ++k;
                }
                for (k = 0; k < tmp->count; ++k) {
                    const oo_voice_entry *const e = &tmp->entries[k];
                    const int32_t i = oo_voice_list_find_name(list, e->voice_name + 32, e->lang);
                    if (i == -1) {
                        oo_voice_list_append(list, e, 0);
                    } else {
                        uint8_t *const d = (uint8_t *)&list->entries[i];
                        const uint8_t *const from = (const uint8_t *)e;
                        put32(d + 0xE8, get32(from + 0xE8));
                        put32(d + 0xEC, get32(from + 0xEC));
                        put32(d + 0xF0, get32(from + 0xF0));
                        wcopy(list->entries[i].name, e->name);
                    }
                }
                oo_voice_list_sort(list);
            }
            /* each voice with its installed one's header and language data, or gone */
            for (k = 0; k < list->count;) {
                const oo_voice_entry *const e = &list->entries[k];
                const int32_t i = oo_voice_list_find_name(installed, e->voice_name + 32, e->lang);
                if (i == -1) oo_voice_list_remove(list, k);
                else oo_voice_list_copy_objects(list, k++, &installed->entries[i]);
            }
            for (k = 0; k < installed->count; ++k) oo_voice_list_release_entry(installed, k);
            oo_voice_list_sort(list);
            oo_voice_list_write(0, list);
            oo_voice_list_clear(tmp);
            oo_plat_free(tmp);
            if (*lock) oo_plat_unlock(*lock);
            return 1;
        }
        oo_voice_list_clear(tmp);
        oo_plat_free(tmp);
    }
    if (*lock) oo_plat_unlock(*lock);
    return 0;
}

/* A3s.dll 0x23427A70 */
void oo_voice_list_end(oo_voice_list *list)
{
    void **const lock = oo_global_data_lock_slot();
    oo_voice_list *const installed = oo_global_installed_voices();

    OO_COVER("voice_list_end");
    if (*lock) oo_plat_lock(*lock);
    oo_language_list_release(oo_global_language_list());
    oo_voice_list_release(installed);
    oo_voice_list_release(list);
    if (!installed->users) {
        OO_COVER("voice_list_end/files");
        oo_cached_files_release_all(oo_global_voice_files());
        oo_cached_files_release_all(oo_global_tts_files());
        oo_cached_files_release_all(oo_global_exc_files());
    }
    if (*lock) {
        oo_plat_unlock(*lock);
        oo_plat_lock_delete(*lock);
        *lock = NULL;
    }
}
