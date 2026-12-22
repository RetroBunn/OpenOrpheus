/*
 * dllmain.c - OpenOrpheus.dll loaded and unloaded: what the original's
 * runtime and its DllMain (A3s.dll 0x23405E20) do. Loading builds the
 * engine's state as the runtime builds the original's globals, then
 * DllMain's attach makes the engine's lock; unloading runs DllMain's detach
 * first, then what the runtime registered for the exit (src/engine/state.c).
 */
#include "windows_platform.h"

#include <commctrl.h>

#include "engine/globals.h"

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        InitCommonControls();
        g_oo_module = module;
        oo_engine_load();
        break;
    case DLL_PROCESS_DETACH:
        oo_engine_unload();
        break;
    default:
        break;
    }
    return TRUE;
}
