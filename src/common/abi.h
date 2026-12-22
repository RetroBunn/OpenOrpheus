/*
 * abi.h - calling conventions of the original's public interface.
 *
 * The original API and its client audio callback use __stdcall (WINAPI) on
 * 32-bit Windows. Engine code that calls a client function pointer must use
 * the same convention there; everywhere else the macro is empty.
 */
#ifndef OO_COMMON_ABI_H
#define OO_COMMON_ABI_H

#if defined(_WIN32) && (defined(_M_IX86) || defined(__i386__))
#define OO_STDCALL __stdcall
#else
#define OO_STDCALL
#endif

#endif /* OO_COMMON_ABI_H */
