/* OpenOrpheus's own details, which its standalone engine (src/engine/globals.c)
 * and its configuration program (platform/windows/openoconfig) give in place
 * of the original's: its version and build, and a few prompts. Only window
 * titles and message captions name OpenOrpheus, and Edit Voice's test text
 * is Orpheus 2's; every other text stays the original's. */
#ifndef OO_ENGINE_OPENORPHEUS_H
#define OO_ENGINE_OPENORPHEUS_H

#include <stdint.h>

#include "engine/pending.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Its version, 1.1, as TTSVersion gives it, and its build. The minor part has
 * two digits, as the original's has (3.06 is 3 and 6), so 1.1 is 1 and 10. */
#define OO_OPENORPHEUS_MAJOR 1
#define OO_OPENORPHEUS_MINOR 10
#define OO_OPENORPHEUS_BUILD 1

/* The version as a text, and as the product's details write it. */
#define OO_OPENORPHEUS_VERSION "1.1"
extern const uint16_t oo_openorpheus_version[4];

/* The prompts (src/engine/data.c's oo_data_prompts: the 160 prompts, then
 * the 160 languages' names), with OpenOrpheus's texts in place of those of
 * the titles and captions that name the product: the configuration
 * program's title (config_title, and config_plus_title for the original's
 * Plus edition), and the error and warning captions (err_title,
 * warn_title); and Edit Voice's test text (edit_voice_testbox) as Orpheus 2
 * had it, "Testing the edited voice.", where 3.06 has "1, 2, 3, 4. 1234.".
 * The texts keep the prompts' leading "x". */
void oo_openorpheus_prompts(oo_prompt prompts[320]);

#ifdef __cplusplus
}
#endif

#endif
