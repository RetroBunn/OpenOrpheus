/*
 * linux_platform.h - what the files of the Linux layer share: names as UTF-8
 * and as the engine's UTF-16, OpenOrpheus's own folders, and the state built
 * and let go of. src/platform.h itself is in linux.c and files.c.
 */
#ifndef OO_LINUX_PLATFORM_H
#define OO_LINUX_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* UTF-8 to UTF-16 and back, `size` units of room with the terminator; the
 * units written without it, or -1 when it does not fit. A byte that is no
 * UTF-8 becomes the lone surrogate 0xDC00 + byte and comes back as that byte,
 * so that any file name survives. */
int oo_linux_to_utf16(const char *s, uint16_t *out, size_t size);
int oo_linux_to_utf8(const uint16_t *s, char *out, size_t size);

/* The folder that holds Language (the voices and the languages' rules), or
 * NULL when there is none: docs/linux.md says where it is looked for. */
const char *oo_linux_data_folder(void);

/* OpenOrpheus's folder for the user's settings, or NULL when the user has no
 * home. Not made here. */
const char *oo_linux_user_folder(void);

/* The file this code is in: the program, or libopenorpheus.so. */
const char *oo_linux_module_file(void);

/* The settings file read again at the next question (files.c). */
void oo_linux_settings_forget(void);

/* 1 while the engine's thread runs (linux.c). */
int oo_linux_engine_running(void);

#ifdef __cplusplus
}
#endif

#endif
