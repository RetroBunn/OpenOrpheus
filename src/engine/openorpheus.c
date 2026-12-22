/* OpenOrpheus's own details (src/engine/openorpheus.h). */
#include "engine/openorpheus.h"

#include <string.h>

#include "engine/data.h"

const uint16_t oo_openorpheus_version[5] = {'1', '.', '0', '0', 0};

/* "xOpenOrpheus Configuration", "xOpenOrpheus Error", "xOpenOrpheus Warning" */
static const uint16_t k_config[] = {'x', 'O', 'p', 'e', 'n', 'O', 'r', 'p', 'h', 'e', 'u', 's', ' ', 'C', 'o', 'n',
                                    'f', 'i', 'g', 'u', 'r', 'a', 't', 'i', 'o', 'n', 0};
static const uint16_t k_error[] = {'x', 'O', 'p', 'e', 'n', 'O', 'r', 'p', 'h', 'e', 'u', 's', ' ', 'E', 'r', 'r',
                                   'o', 'r', 0};
static const uint16_t k_warning[] = {'x', 'O', 'p', 'e', 'n', 'O', 'r', 'p', 'h', 'e', 'u', 's', ' ', 'W', 'a', 'r',
                                     'n', 'i', 'n', 'g', 0};
/* "xTesting the edited voice.": Orpheus 2's test text, which 3.06 made "1, 2, 3, 4. 1234." */
static const uint16_t k_test[] = {'x', 'T', 'e', 's', 't', 'i', 'n', 'g', ' ', 't', 'h', 'e', ' ', 'e', 'd', 'i',
                                  't', 'e', 'd', ' ', 'v', 'o', 'i', 'c', 'e', '.', 0};

static int same(const uint16_t *key, const char *name)
{
    for (; *key && *key == (uint16_t)(uint8_t)*name; ++key, ++name) {
    }
    return *key == 0 && *name == 0;
}

void oo_openorpheus_prompts(oo_prompt prompts[320])
{
    static const struct {
        const char *key;
        const uint16_t *text;
    } names[5] = {{"config_title", k_config}, {"config_plus_title", k_config}, {"err_title", k_error},
                  {"warn_title", k_warning}, {"edit_voice_testbox", k_test}};
    int k, n;
    memcpy(prompts, oo_data_prompts, sizeof oo_data_prompts);
    for (k = 0; k < 160; ++k)
        for (n = 0; n < 5; ++n)
            if (prompts[k].key && same(prompts[k].key, names[n].key)) prompts[k].text = names[n].text;
}
