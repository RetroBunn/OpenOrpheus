/* The engine's prompts. Its 160 messages (and 160 languages' names, for
 * its configuration program) start as the original's English texts, each
 * behind a marker character; a language's prompts file, orpNNNNN.ini in
 * the engine's folder, replaces them, and is made from them when it is not
 * there. The file goes through src/platform.h (the original's profile
 * functions); the texts are the original's (src/engine/pending.h). */
#include "engine/prompts.h"

#include <stddef.h>

#include "common/coverage.h"
#include "engine/pending.h"
#include "platform.h"

enum { PROMPTS = 160, PROMPT_BUDGET = 16000 };

/* A3s.dll 0x23450A58: Windows locales and their language numbers (the
 * original keeps each one's code page too, which nothing reads). */
static const struct {
    uint16_t lcid;
    int32_t code;
} g_locales[143] = {
    {0x0436, 27}, {0x041C, 0}, {0x0401, 20}, {0x0801, 20}, {0x0C01, 20}, {0x1001, 20},
    {0x1401, 20}, {0x1801, 20}, {0x1C01, 20}, {0x2001, 20}, {0x2401, 20}, {0x2801, 20},
    {0x2C01, 20}, {0x3001, 20}, {0x3401, 20}, {0x3801, 20}, {0x3C01, 20}, {0x4001, 20},
    {0x042B, 0}, {0x044D, 0}, {0x042C, 0}, {0x082C, 0}, {0x042D, 0}, {0x0445, 880},
    {0x0423, 0}, {0x0402, 359}, {0x0403, 10034}, {0x0404, 86}, {0x0804, 1086}, {0x0C04, 10086},
    {0x1004, 11086}, {0x1404, 11086}, {0x041A, 38}, {0x0405, 42}, {0x0406, 45}, {0x0413, 31},
    {0x0813, 31}, {0x0409, 1}, {0x0809, 44}, {0x0C09, 1}, {0x1009, 1}, {0x1409, 1},
    {0x1809, 44}, {0x1C09, 44}, {0x2009, 44}, {0x2409, 44}, {0x2809, 44}, {0x2C09, 44},
    {0x3009, 44}, {0x3409, 44}, {0x0425, 372}, {0x0438, 0}, {0x0429, 0}, {0x040B, 358},
    {0x040C, 33}, {0x080C, 33}, {0x100C, 33}, {0x0C0C, 33}, {0x140C, 33}, {0x180C, 33},
    {0x0437, 0}, {0x0407, 49}, {0x0807, 49}, {0x0C07, 49}, {0x1007, 49}, {0x1407, 49},
    {0x0408, 30}, {0x0447, 0}, {0x040D, 972}, {0x0439, 91}, {0x040E, 36}, {0x040F, 354},
    {0x0421, 62}, {0x0410, 39}, {0x0810, 39}, {0x0411, 81}, {0x044B, 0}, {0x0460, 0},
    {0x0860, 0}, {0x043F, 0}, {0x0457, 0}, {0x0412, 82}, {0x0000, 0}, {0x0426, 371},
    {0x0427, 370}, {0x042F, 0}, {0x043E, 60}, {0x083E, 60}, {0x044C, 0}, {0x0458, 0},
    {0x044E, 0}, {0x0461, 0}, {0x0861, 0}, {0x0414, 47}, {0x0814, 47}, {0x0448, 0},
    {0x0415, 48}, {0x0816, 351}, {0x0416, 55}, {0x0446, 10092}, {0x0418, 40}, {0x0419, 7},
    {0x044F, 0}, {0x041A, 38}, {0x081A, 38}, {0x0C1A, 38}, {0x0459, 0}, {0x041B, 10042},
    {0x0424, 386}, {0x040A, 34}, {0x080A, 52}, {0x0C0A, 52}, {0x100A, 52}, {0x140A, 52},
    {0x180A, 52}, {0x1C0A, 52}, {0x200A, 52}, {0x240A, 52}, {0x280A, 52}, {0x2C0A, 52},
    {0x300A, 52}, {0x340A, 52}, {0x380A, 52}, {0x3C0A, 52}, {0x400A, 52}, {0x440A, 52},
    {0x480A, 52}, {0x4C0A, 52}, {0x500A, 52}, {0x041D, 46}, {0x081D, 46}, {0x0449, 10091},
    {0x0444, 0}, {0x044A, 94}, {0x041E, 0}, {0x041F, 90}, {0x0422, 7}, {0x0420, 92},
    {0x0820, 92}, {0x0443, 0}, {0x0843, 0}, {0x042A, 0}, {0x0452, 10044},
};

/* A3s.dll 0x234078C0 */
int32_t oo_language_code(uint32_t lcid)
{
    const uint32_t full = lcid & 0xFFFFFu;
    int32_t found = -1, k;
    OO_COVER("language_code");
    /* the locale itself, else the first locale of its language (the
     * original's first pass also notes an entry for the language alone,
     * which the second always finds before it would be used) */
    for (k = 0; k < 143 && found < 0; ++k)
        if (g_locales[k].lcid && g_locales[k].lcid == full) found = k;
    for (k = 0; k < 143 && found < 0; ++k)
        if (g_locales[k].lcid && ((full ^ g_locales[k].lcid) & 0x3FFu) == 0) found = k;
    if (found < 0 || !g_locales[found].code) {
        OO_COVER("language_code/default");
        return 44;
    }
    return g_locales[found].code;
}

/* A3s.dll 0x23407970 */
int32_t oo_user_language_code(void)
{
    OO_COVER("user_language_code");
    return oo_language_code(oo_plat_user_locale());
}

/* A3s.dll 0x23422840 */
int32_t oo_activation_language(int32_t code)
{
    OO_COVER("activation_language");
    if (code == 33) return 1;
    if (code == 39) return 3;
    return code != 49 ? 0 : 2;
}

static size_t wlen(const uint16_t *s)
{
    size_t n = 0;
    while (s[n]) ++n;
    return n;
}

/* A3s.dll 0x234227B0 (wsprintfW's "orp%05d.ini") */
void oo_prompts_path(uint16_t path[262], int32_t number)
{
    uint16_t name[24];
    char digits[12];
    uint32_t v;
    size_t at = 0, nd = 0, i;
    const uint16_t *folder = oo_global_folder();
    OO_COVER("prompts_path");
    for (i = 0; (path[i] = folder[i]) != 0; ++i) {
    }
    if (!number) number = oo_global_prompt_language() ? oo_global_prompt_language() : 44;
    v = number < 0 ? 0u - (uint32_t)number : (uint32_t)number;
    do {
        digits[nd++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    name[at++] = 'o';
    name[at++] = 'r';
    name[at++] = 'p';
    if (number < 0) name[at++] = '-';
    for (i = nd + (number < 0); i < 5; ++i) name[at++] = '0'; /* the sign counts in the width */
    while (nd) name[at++] = (uint16_t)digits[--nd];
    name[at++] = '.';
    name[at++] = 'i';
    name[at++] = 'n';
    name[at++] = 'i';
    name[at] = 0;
    at = wlen(path);
    for (i = 0; (path[at + i] = name[i]) != 0; ++i) {
    }
}

/* A3s.dll 0x23405B20: each message read with its text as the default, the
 * texts packed one after another in the engine's buffer; once the
 * characters read pass the budget less 100, the rest keep the texts they
 * had. A message without a key still takes the next text in the buffer,
 * whatever it holds. */
int32_t oo_prompts_read(const uint16_t *path, const uint16_t *section)
{
    static const uint16_t language[] = {'l', 'a', 'n', 'g', 'u', 'a', 'g', 'e', 0};
    oo_prompt *const p = oo_global_prompts();
    uint16_t *at = oo_global_prompt_buffer();
    int32_t read = 0, k;

    OO_COVER("prompts_read");
    if (!path || !section) return 0;
    if (!oo_plat_file_exists(path)) {
        OO_COVER("prompts_read/new");
        oo_plat_profile_new(path);
        for (k = 0; k < PROMPTS; ++k)
            if (p[k].key && p[k].key[0]) oo_plat_profile_write(section, p[k].key, p[k].text + 1, path);
        for (k = PROMPTS; k < 2 * PROMPTS; ++k)
            if (p[k].key && p[k].key[0]) oo_plat_profile_write(language, p[k].key, p[k].text + 1, path);
        oo_plat_profile_done(path);
    }
    for (k = 0; k < PROMPTS; ++k) {
        if (p[k].key && p[k].key[0]) read += (int32_t)oo_plat_profile_read(section, p[k].key, p[k].text, at, 0x400, path);
        p[k].text = at;
        at += wlen(at) + 1;
        if (read + 100 > PROMPT_BUDGET) {
            OO_COVER("prompts_read/full");
            break;
        }
    }
    return 0;
}

/* A3s.dll 0x23422A40 */
int32_t oo_prompts_load(int32_t number)
{
    static const uint16_t prompts[] = {'p', 'r', 'o', 'm', 'p', 't', 's', 0};
    uint16_t path[262];
    OO_COVER("prompts_load");
    oo_prompts_path(path, number);
    if (number && !oo_plat_file_exists(path)) {
        OO_COVER("prompts_load/default");
        oo_prompts_path(path, 0);
    }
    return oo_prompts_read(path, prompts);
}

const uint16_t *oo_prompt_text(int32_t k) { return oo_global_prompts()[k].text; }
