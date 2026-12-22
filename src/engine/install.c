/* The install description. The original's licence check fills it as the
 * engine thread starts; around the check it sets up the record, reads the
 * product's details and loads the prompts, which is what is here. The
 * licence itself is not modelled: OpenOrpheus is free, and its record says
 * what an activated copy's does. The system's parts (the module's file, the
 * installer's registry key) go through src/platform.h. */
#include "engine/install.h"

#include <string.h>

#include "common/coverage.h"
#include "common/crt.h"
#include "engine/pending.h"
#include "engine/prompts.h"
#include "platform.h"

static uint16_t *wlast(uint16_t *s, uint16_t c)
{
    uint16_t *last = NULL;
    for (; *s; ++s)
        if (*s == c) last = s;
    return last;
}

/* A3s.dll 0x23422570 */
void oo_install_desc_init(oo_install_desc *d, void *module)
{
    uint16_t *slash;
    OO_COVER("install_desc_init");
    d->module = module;
    d->mode = 0;
    d->status = 0;
    d->from_store = 0;
    d->flag0D = 0;
    d->evaluation = 0;
    d->flag0F = 0;
    d->beta = 0;
    d->expired = 0;
    oo_plat_module_path(module, d->folder);
    slash = wlast(d->folder, '\\');
    if (slash) slash[1] = 0;
    oo_plat_licence_reset();
}

/* A3s.dll 0x23401000 */
static void product_clear(oo_product *p)
{
    p->name[0] = 0;
    p->code[0] = 0;
    p->version[0] = 0;
    p->location[0] = 0;
    p->language = 0;
    p->activation_language = 0;
    p->build = 0;
    p->beta = 0;
    p->user[0] = 0;
    p->company[0] = 0;
}

/* The folder a path names, the path cut at its last backslash. The
 * original reads through a null pointer when there is none (an engine at
 * a drive's root, or a recorded location without one): here the path
 * stays as it is. */
static void cut_last(uint16_t *path)
{
    uint16_t *const slash = wlast(path, '\\');
    if (!slash) {
        OO_COVER("install_product/no_backslash");
        return;
    }
    *slash = 0;
}

/* A3s.dll 0x23422870 */
void oo_install_product(oo_install_desc *d)
{
    uint16_t own[262], above[262], recorded[262];
    size_t k;

    OO_COVER("install_product");
    oo_plat_module_path(d->module, own); /* the engine's folder, short */
    oo_plat_short_path(own);
    cut_last(own);
    for (k = 0; (above[k] = own[k]) != 0; ++k) { /* and the one above it */
    }
    cut_last(above);
    product_clear(&d->product);
    if (oo_plat_product_read(d->module, &d->product)) {
        OO_COVER("install_product/recorded");
        /* wsprintfW's "%s": at most 1024 characters; a location is shorter */
        for (k = 0; k < 261 && (recorded[k] = d->product.location[k]) != 0; ++k) {
        }
        recorded[261] = 0;
        cut_last(recorded);
        oo_plat_short_path(recorded);
        if (!oo_crt_wcsicmp(own, recorded) || !oo_crt_wcsicmp(above, recorded)) return; /* this engine's */
    }
    OO_COVER("install_product/defaults");
    memcpy(&d->product, oo_global_default_product(), sizeof d->product);
    d->product.language = oo_user_language_code();
    d->product.activation_language = oo_activation_language(d->product.language);
    if (d->folder[0])
        for (k = 0; (d->product.location[k] = d->folder[k]) != 0; ++k) {
        }
}

/* The licence check's outcome on an activated copy (A3s.dll 0x23422AC0,
 * through 0x23422760 for the licence's states 2 and 6). */
void oo_install_desc_activated(oo_install_desc *d, void *module)
{
    OO_COVER("install_desc_activated");
    oo_install_desc_init(d, module);
    oo_install_product(d);
    d->mode = 1; /* no pen drive */
    d->beta = (uint8_t)(d->product.beta != 0);
    oo_prompts_load(d->product.language);
    d->status = 3;
    d->mode = 1;
    d->flag0D = 1;
    d->evaluation = 0;
    d->from_store = 1;
}
