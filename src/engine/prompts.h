/* The engine's prompts: its messages in the user's language, read from a
 * language's prompts file, and the language numbers that choose it. */
#ifndef OO_ENGINE_PROMPTS_H
#define OO_ENGINE_PROMPTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A Windows locale's language number (its country's telephone code, as
 * 44 for the UK, 1 for the US): the locale's own entry in the engine's
 * table, or the first of its language's, or 44. (0x234078C0) */
int32_t oo_language_code(uint32_t lcid);

/* The user's locale's language number. (0x23407970) */
int32_t oo_user_language_code(void);

/* A language number's activation language: 1 French (33), 2 German (49),
 * 3 Italian (39), 0 any other. (0x23422840) */
int32_t oo_activation_language(int32_t code);

/* The prompts file of language number `number` (0: the default, 44):
 * orpNNNNN.ini in the engine's folder. (0x234227B0) */
void oo_prompts_path(uint16_t path[262], int32_t number);

/* Read the prompts from a prompts file's section into the engine's
 * messages; when the file is not there, make it from the messages and the
 * languages' names first. (0x23405B20) */
int32_t oo_prompts_read(const uint16_t *path, const uint16_t *section);

/* Read the prompts of language number `number`, or the default
 * language's when it has no file. (0x23422A40) */
int32_t oo_prompts_load(int32_t number);

/* The k-th message's text (0 to 159). */
const uint16_t *oo_prompt_text(int32_t k);

#ifdef __cplusplus
}
#endif

#endif
