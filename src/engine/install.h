/* The install description: what TTSGetInstallDesc gives, filled as the
 * engine thread starts (A3s.dll 0x2347FAB8). */
#ifndef OO_ENGINE_INSTALL_H
#define OO_ENGINE_INSTALL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The product, as Meridian One's installer recorded it in the registry,
 * or the engine's defaults (A3s.dll 0x23451E70). 0x54C bytes. */
typedef struct oo_product {
    uint16_t name[128];          /* +0x000 "Product Name" ("Orpheus TTS ") */
    uint16_t code[16];           /* +0x100 "Product Code" ("ORP") */
    uint16_t version[10];        /* +0x120 "Version" ("3.06") */
    uint16_t location[260];      /* +0x134 "Location": the engine's folder */
    int32_t language;            /* +0x33C "LangID": the prompts' language number */
    int32_t activation_language; /* +0x340 "ActivationLangID" */
    int32_t build;               /* +0x344 "Build Number" (116) */
    int32_t beta;                /* +0x348 "Beta Number" (0) */
    uint16_t user[128];          /* +0x34C "User Name" ("User") */
    uint16_t company[128];       /* +0x44C "Company Name" */
} oo_product;

/* 0x76C bytes on x86. The licence's fields are what the original's check
 * leaves; OpenOrpheus has no licence, and fills them as an activated copy
 * (oo_install_desc_activated). */
typedef struct oo_install_desc {
    void *module;        /* +0x000 the engine's module */
    int32_t mode;        /* +0x004 1; 2 for the pen-drive edition (other settings folders) */
    int32_t status;      /* +0x008 the licence's state: 3 activated (1 invalid, 2 evaluation, 4 temporary,
                            5 timed out, 6 the evaluation over); the engine's start waits for it */
    uint8_t from_store;  /* +0x00C 1: the engine reads its settings store */
    uint8_t flag0D;      /* +0x00D */
    uint8_t evaluation;  /* +0x00E TTSVersion's flag 1, and the window's "Evaluation" title */
    uint8_t flag0F;      /* +0x00F */
    uint8_t beta;        /* +0x010 TTSVersion's flag 2: the product's beta number is not 0 */
    uint8_t expired;     /* +0x011 TTSOpen refuses with 16 (DEMO_EXPIRED) */
    uint16_t folder[261];/* +0x012 the engine's folder, ending in a backslash (oo_global_folder) */
    void *licence;       /* +0x21C the licence code's, freed as the engine is unloaded (0x23440510) */
    oo_product product;  /* +0x220 */
} oo_install_desc;

/* The record emptied for `module`: its folder from the module's file, the
 * licence's library let go. (0x23422570) */
void oo_install_desc_init(oo_install_desc *d, void *module);

/* The product: what the installer recorded, when it recorded this
 * engine's folder (or the folder above it); else the defaults, with the
 * user's locale's language and this engine's folder. (0x23422870) */
void oo_install_product(oo_install_desc *d);

/* What the original's licence check (0x23422AC0) leaves on an activated
 * copy, without the check: the record and the product, the mode 1, the
 * beta flag, the prompts in the product's language, and the activated
 * state (status 3, read the settings store). OpenOrpheus's own platforms
 * fill the record with it. */
void oo_install_desc_activated(oo_install_desc *d, void *module);

#ifdef __cplusplus
}
#endif

#endif
