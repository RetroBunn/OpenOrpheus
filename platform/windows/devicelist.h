/* The output devices, as the original's audio drivers list them (OrpABF.dll's
 * and OrpDSF.dll's AudioEnum): for OpenOrpheus.dll's settings check and audio
 * device (audio.c) and for OpenOConfig.exe's Audio page, on WASAPI. */
#ifndef OO_WIN_DEVICELIST_H
#define OO_WIN_DEVICELIST_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>

#include "engine/settings.h"

#define OO_WIN_NAME_CHARS 256

extern const GUID oo_win_clsid_enumerator;
extern const GUID oo_win_iid_enumerator;

/* The default device as each output type's list gives it first, and the
 * engine takes it for the settings' default: "Default output device" for
 * both, since both play through WASAPI. The original's drivers give their
 * own: OrpABF.dll Wave Out's mapper's ("Microsoft Sound Mapper"), OrpDSF.dll
 * DirectSound's primary driver's ("Primary Sound Driver"). */
extern const WCHAR *const oo_win_default_device[2];

/* An output device's Windows name, cut to fit n characters: 0 when it has
 * none. */
int oo_win_device_name(IMMDevice *device, WCHAR *name, int n);

/* The list of output type `kind` (0 Wave Out, 1 DirectSound): the default
 * first, then up to nine active output
 * devices by their Windows names, each able to play 8000 and 16000 Hz
 * (WASAPI converts any rate). A thread of its own lists them, so that COM
 * never meets the caller's apartment. */
void oo_win_device_list(int kind, oo_device_list *list);

#endif
