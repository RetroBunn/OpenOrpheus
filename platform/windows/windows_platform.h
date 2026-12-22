/* What the Windows platform's files share (OpenOrpheus.dll). */
#ifndef OO_WINDOWS_PLATFORM_H
#define OO_WINDOWS_PLATFORM_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* The DLL's own module, set as it is loaded. */
extern HINSTANCE g_oo_module;

#endif
