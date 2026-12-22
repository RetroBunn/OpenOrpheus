/*
 * oosapi.h - OpenOrpheus's SAPI 5 server: its class ids and the names it
 * writes, none of them Meridian One's (docs/sapi.md).
 */
#pragma once

#include <windows.h>

/* {948735F2-E9A7-4844-B2B2-4BB7FA50C65F}: the engine, one class for every voice */
static const CLSID CLSID_OpenOrpheusEngine = {0x948735f2, 0xe9a7, 0x4844, {0xb2, 0xb2, 0x4b, 0xb7, 0xfa, 0x50, 0xc6, 0x5f}};
/* {E4D07890-738F-4F39-8599-F546137A8697}: the Settings button, which opens OpenOConfig */
static const CLSID CLSID_OpenOrpheusEngineUI = {0xe4d07890, 0x738f, 0x4f39, {0x85, 0x99, 0xf5, 0x46, 0x13, 0x7a, 0x86, 0x97}};

/* A token's value naming its voice: the engine's uid, in hexadecimal */
#define TOKEN_VOICE_VALUE L"OpenOrpheusVoice"
/* The start of every token's key name; the uid follows */
#define TOKEN_PREFIX L"OpenOrpheus_"
/* The voices' Vendor attribute (the user's choice) */
#define TOKEN_VENDOR L"RetroBunn"
/* The start of every voice's name in SAPI's lists */
#define VOICE_NAME_PREFIX L"OpenOrpheus "

namespace oosapi {
/* DllRegisterServer and DllUnregisterServer. With the environment variable
 * OPENORPHEUS_SAPI_TEST_ROOT set to a key's path, everything goes below
 * HKEY_CURRENT_USER\<that path> instead of HKEY_LOCAL_MACHINE: for the tests,
 * which SAPI never reads. */
HRESULT register_server(bool add);
} // namespace oosapi
