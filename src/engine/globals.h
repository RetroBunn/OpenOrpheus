/* A standalone engine's state (OpenOrpheus.dll): what the original's
 * runtime and DllMain do as the engine is loaded and unloaded. The
 * accessors of src/engine/pending.h come from here too; the hybrid has its
 * own, over the original's memory, so this is not part of oo_core. */
#ifndef OO_ENGINE_GLOBALS_H
#define OO_ENGINE_GLOBALS_H

#ifdef __cplusplus
extern "C" {
#endif

/* The state built and the engine's lock made; then let go of. */
void oo_engine_load(void);
void oo_engine_unload(void);

#ifdef __cplusplus
}
#endif

#endif
