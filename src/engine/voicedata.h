/*
 * voicedata.h - the voice list and the engine's file caches: choosing a
 * voice, loading it and its language's files, and releasing them.
 * Decompiled from A3s.dll 3.06, except the voice list's making at
 * start-up.
 *
 * Three caches of 68 files each hold the voice files, the languages' .tts
 * files and the user's exception dictionaries (.exc, from the user's
 * Lexicon folder). A file is mapped into memory, or read into memory (the
 * .exc files), and counts its users. The voice list's entries count theirs
 * too; a voice in use holds its voice file and its language's two files.
 * A lock (the operating system's, src/platform.h) guards them.
 */
#ifndef OO_ENGINE_VOICEDATA_H
#define OO_ENGINE_VOICEDATA_H

#include <stdint.h>

#include "engine/channel.h"
#include "engine/voicefile.h"
#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OO_CACHED_FILES 68 /* entries in each cache */

/* A file mapped into memory (16 bytes on x86). */
typedef struct oo_file_view {
    void *file;    /* +0x0  file handle, OO_NO_HANDLE when none */
    void *mapping; /* +0x4  mapping handle, NULL or OO_NO_HANDLE when none */
    uint8_t *data; /* +0x8  the view */
    uint32_t size; /* +0xC  bytes */
} oo_file_view;

/* An entry of a file cache (0x224 bytes on x86). */
typedef struct oo_cached_file {
    uint16_t path[260]; /* +0x000  wide characters */
    oo_file_view view;  /* +0x208  view.data: the mapped view, or a copy in memory when not mapped */
    uint32_t users;     /* +0x218 */
    int32_t id;         /* +0x21C  the language, -1 when the entry is free */
    uint8_t mapped;     /* +0x220 */
    uint8_t unk221[3];
} oo_cached_file;

/* An entry of the voice list (0x11C bytes on x86). */
typedef struct oo_voice_entry {
    uint16_t f000;           /* +0x000 */
    int16_t lang;            /* +0x002  the language's id, which names its files (00001.tts) */
    int32_t users;           /* +0x004 */
    int32_t file;            /* +0x008  its voice file in the cache, -1 when none */
    int32_t idle;            /* +0x00C  other voices chosen since it was taken; -1 when released */
    int32_t index;           /* +0x010  its unit in the voice file */
    uint16_t name[42];       /* +0x014  the voice file, after the list's folder: 00001\Brad.vcx */
    uint16_t voice_name[64]; /* +0x068  the voice's name, as TTSGetVoices gives it: two of 32 in the
                                         voice files, VNAM and from +0x0A8 VBNM */
    uint32_t flags;          /* +0x0E8  (?) TTSGetVoices reports the bits 0x1070 */
    uint8_t unk0EC[0xF4 - 0xEC];
    oo_shape shape;          /* +0x0F4  the voice's settings, copied to the synthesiser */
    int32_t method;          /* +0x110  its synthesis method */
    oo_voice_header *header; /* +0x114  read from the voice file */
    oo_language_data *lang_data; /* +0x118  read from the language's .tts and .exc files */
} oo_voice_entry;

/* An entry's first 32-bit word, as the text objects keep it. */
static inline uint32_t oo_voice_entry_key(const oo_voice_entry *e)
{
    return (uint32_t)e->f000 | (uint32_t)(uint16_t)e->lang << 16;
}

/* An installed language (140 bytes): its folder's number and what its
 * .tts file's header says. */
typedef struct oo_language_rec {
    int32_t id;         /* +0x00  its folder's number, e.g. 1 for 00001 */
    uint16_t name[64];  /* +0x04  the header's description */
    int16_t version[2]; /* +0x84  the engine's, 3, and the language's major part */
    int16_t f88;        /* +0x88  the language's minor part (the header's +0x78) */
    uint8_t unk8A[2];
} oo_language_rec;

/* The installed languages (A3s.dll 0x234802E8), sorted by id: made when
 * the engine starts, kept while anything uses it. */
typedef struct oo_language_list {
    int32_t count;              /* +0x0 */
    int32_t users;              /* +0x4 */
    oo_language_rec recs[100];  /* +0x8 */
} oo_language_list;

/* The voice list (A3s.dll 0x2346E758, 0x224 bytes on x86), made at
 * start-up from the voice files in each language's folder. */
typedef struct oo_voice_list {
    int32_t users;           /* +0x000  (?) */
    int32_t count;           /* +0x004  entries */
    int32_t f008;            /* +0x008  the next key a voice added is given: 0x8000 at first (UVIX) */
    int32_t f00C;            /* +0x00C  -1 at first */
    int32_t f010;            /* +0x010  -1 at first */
    uint16_t folder[260];    /* +0x014  the languages' folder, <engine>\Language\ */
    oo_buffer *buf;          /* +0x21C  holds the entries */
    oo_voice_entry *entries; /* +0x220 */
} oo_voice_list;

/* Unmap the view and close both handles; clear the view. (0x234254A0) */
void oo_file_unmap(oo_file_view *v);

/* An empty cache entry, as the engine is loaded (0x23426F20), and an entry
 * let go as it is unloaded: its file unmapped (0x23426F60). */
void oo_cached_file_init(oo_cached_file *f);
void oo_cached_file_end(oo_cached_file *f);

/* Count one user fewer (none stays none); with none left, unmap the file
 * or free its copy, and free the entry. (0x23426EF0) */
void oo_cached_file_release(oo_cached_file *f);

/* The entry of the 68 whose id is `id`, or -1. (0x23425440, __cdecl) */
int32_t oo_cached_file_find(const oo_cached_file *table, int32_t id);

/* Count one user fewer of a voice in use; with none left, release its
 * voice file and its language's .tts and .exc files (the language is
 * looked up in the .tts cache, and the .exc file taken from the same
 * entry), and free its header and language data. (0x234232D0) */
void oo_voice_entry_release(oo_voice_entry *v);

/* oo_voice_entry_release under the lock. (0x23425220, __cdecl) */
void oo_voice_entry_release_locked(oo_voice_entry *v);

/* An entry copied, its header and language data with it (deep copies), its
 * users 0 and idle -1, its key replaced unless `key` is -1. (0x23423840;
 * the configuration program's own is oconfig.exe 0x231084E0) */
void oo_voice_entry_copy(oo_voice_entry *dst, const oo_voice_entry *src, int32_t key);

/* An empty entry: no file, no names, the settings' defaults (pitch 100,
 * intonation 50, age 4, voicing 100, method 2). (0x234231F0; the
 * configuration program's own is oconfig.exe 0x231080B0) */
void oo_voice_entry_template(oo_voice_entry *e);

/* The voice `voice` of the language `language` (parameters 7 and 12: the
 * language's place among those installed, and the voice's among its
 * language's), made the one in use in place of the entry `current` (-1 for
 * none): its entry, or -1 when there is none. (0x23427E90, __cdecl) */
int32_t oo_voice_lookup(int32_t language, int32_t voice, int32_t current, oo_voice_list *list);

/* The entry of the language's voice `nth` (0 the first); the language's
 * last one when it has fewer; -1 when it has none. (0x234244B0) */
int32_t oo_voice_list_find(const oo_voice_list *list, int32_t language, int32_t nth);

/* Make the entry `index` the one in use in place of `current`: count one
 * user more, or load it (its voice file, its language's files, its header
 * and language data), and release `current`. Returns `index`, or -1 when
 * there is no such entry or no room in the voice files' cache. Under the
 * lock. (0x23427CC0, __cdecl) */
int32_t oo_voice_select(int32_t current, int32_t index, oo_voice_list *list);

/* Load a voice: its voice file (`folder` and its name) into the entry
 * `file` of the cache, its language's .tts and .exc files, its header and
 * its language data. (0x23427B00, __cdecl) */
void oo_voice_entry_load(oo_voice_entry *v, const uint16_t *folder, int32_t file);

/* The entry of the 68 with the path `folder` + `name`, or -1.
 * (0x234252F0, __cdecl) */
int32_t oo_cached_file_find_path(const oo_cached_file *table, const uint16_t *folder, const uint16_t *name);

/* The first entry of the 68 nobody uses, or -1. (0x234253E0, __cdecl) */
int32_t oo_cached_file_free(const oo_cached_file *table);

/* Open a file into a cache entry: count one user more if it has any, or
 * map the file and, unless `map`, read it into memory and unmap it. 1 when
 * the file is there. (0x23426E10) */
uint8_t oo_cached_file_open(oo_cached_file *f, const uint16_t *path, int32_t id, uint8_t map);

/* Map a file into memory, read only. (0x23426D90) */
uint8_t oo_file_map(oo_file_view *v, const uint16_t *path);

/* A language's .tts or .exc file (`ext`) from its cache, opened if it is
 * not there yet: the data, or NULL. (0x234279A0, __cdecl) */
const uint8_t *oo_language_file_open(int32_t lang, oo_cached_file *table, const uint16_t *ext);

/* The entry whose first word (oo_voice_entry_key) is `key`, or -1.
 * (0x23424580) */
int32_t oo_voice_list_find_key(const oo_voice_list *list, uint32_t key);

/* An installed language's place by its id (1 for 00001.tts), or -1, and
 * for 0. (0x234230B0) */
int32_t oo_language_index(int32_t id);

/* An installed language's id by its place, 0 when there is none there.
 * (0x234027D0) */
int32_t oo_language_id(int32_t k);

/* The entry holding a voice file that was taken most recently (the fewest
 * others chosen since): the first when none holds one, -1 for an empty
 * list. (0x23424530) */
int32_t oo_voice_list_recent(const oo_voice_list *list);

/* That voice taken (one user more, never given back), its key stored:
 * its entry, or -1. Under the lock. (0x23427E10, __cdecl) */
int32_t oo_voice_take_recent(uint32_t *key, oo_voice_list *list);

/* The voice key (oo_voice_entry_key) of a language's voice, stored in
 * *key: for a language of -1 the key's own, for a voice of -1 the first.
 * Returns it, or -1 when there is no such voice (the key then stays).
 * (0x234184D0, __cdecl) */
uint32_t oo_voice_key_find(int32_t language, int32_t voice, uint32_t *key);

/* The folders of the .tts files (<engine>\Language\) and the .exc files
 * (the user's Lexicon folder). (0x23424F70) */
void oo_language_folders_init(void);

/* The installed languages, the first time: each folder of the languages'
 * folder whose name reads as a number (the runtime's wcstoul), whose .tts
 * file (00001\00001.tts) has an Orpheus header and which has a .vcx file,
 * sorted by number. Later times count one user more. Returns the count.
 * More than 100 overrun the list, as in the original. (0x234269C0, __cdecl) */
int32_t oo_language_list_build(oo_language_list *list);

/* One user fewer; with none left, the list emptied. (0x23423070, __thiscall) */
void oo_language_list_release(oo_language_list *list);

/* The voice lists the engine keeps in its settings folder, as
 * InstalledVoices.vcn (which 1) or UserVoices.vcn (which 0), each with an
 * older .ini of the same format. A file is a count of chunks (up to 200),
 * a directory of tag, offset and size, and the chunks: the number of
 * voices, a word of the list's, and one column for each field of the
 * voices' entries (docs/formats.md).
 *
 * Read one into the list, its entries made anew: 1, or 0 when there is no
 * file, it is empty, unreadable, or lacks one of the chunks. Strings run on
 * to their terminator, as in the original. (0x23425980, __cdecl) */
uint8_t oo_voice_list_read(int32_t which, oo_voice_list *list);

/* The voice list's own functions (all __thiscall in the original but
 * oo_voice_list_scan, _build and _end, which are __cdecl):
 *
 * empty, a new key at 0x8000 (0x23424160); */
oo_voice_list *oo_voice_list_init(oo_voice_list *l);
/* emptied, each entry's header and language data freed; returns -1
 * (0x23424630); */
int32_t oo_voice_list_clear(oo_voice_list *l);
/* one user fewer, emptied with none left (0x23424880); */
int32_t oo_voice_list_release(oo_voice_list *l);
/* a copy of e at the end, its header and language data copied, given a
 * new key when asked; the count (0x23424190); */
int32_t oo_voice_list_append(oo_voice_list *l, const oo_voice_entry *e, uint8_t new_key);
/* copies of src's header and language data for entry k (0x23424260); */
void oo_voice_list_copy_objects(oo_voice_list *l, int32_t k, const oo_voice_entry *src);
/* entry k's voice released (0x234243A0); */
uint8_t oo_voice_list_release_entry(oo_voice_list *l, int32_t k);
/* 1 when both have the same entries (0x234243D0); */
uint8_t oo_voice_list_same(const oo_voice_list *l, const oo_voice_list *other);
/* the entry of this language whose second name (+0xA8) is `name`, or -1
 * (0x234245B0); */
int32_t oo_voice_list_find_name(const oo_voice_list *l, const uint16_t *name, int32_t lang);
/* entry k released and taken out (0x23424700); */
uint8_t oo_voice_list_remove(oo_voice_list *l, int32_t k);
/* a copy of src, with new keys when asked: 1 when all were added
 * (0x234247D0); */
uint8_t oo_voice_list_copy(oo_voice_list *l, const oo_voice_list *src, uint8_t new_keys);
/* sorted, the voices flagged 0x1000 first, then by key (0x23424840). */
void oo_voice_list_sort(oo_voice_list *l);

/* The voices in the languages' folders: for each installed language, each
 * voice of each .vcx file in its folder, up to the first of another
 * language (or, when an Orpheus.dll beside the engine marks the
 * formant-only edition, the first natural voice). Later times count one
 * user more. Returns the count. (0x23426F70) */
int32_t oo_voice_list_scan(oo_voice_list *found, const oo_language_list *langs);

/* The engine's voice list at start-up, the users' voices (UserVoices.vcn)
 * kept to the installed ones: the voices found (in the engine's installed
 * list), InstalledVoices.vcn rewritten when they changed, each voice given
 * a copy of its installed one's header, the lists written back. 1, or 0
 * when no voice was found. Under the voice data's lock, made here.
 * (0x23427610) */
uint8_t oo_voice_list_build(oo_voice_list *list, const oo_language_list *langs);

/* The voice data let go at shut-down: the languages, the installed voices
 * and the list released, the three caches emptied when nothing uses the
 * installed voices, and the lock deleted. (0x23427A70) */
void oo_voice_list_end(oo_voice_list *list);

/* Every file of a cache of 68 let go. (0x23426CF0) */
void oo_cached_files_release_all(oo_cached_file *table);

/* Write the list to its .vcn file, the .ini deleted: 1 when all of it was
 * written. The bytes after each string in its column are left as the
 * allocator gave them, as in the original. (0x234261D0, __cdecl) */
uint8_t oo_voice_list_write(int32_t which, const oo_voice_list *list);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_VOICEDATA_H */
