/* Keep the C core independent of desktop CRT headers on RXDK. This header
 * belongs to the standalone core translation units only, never to xtl.h. */
#pragma once
#if defined(_XBOX) && defined(_MSC_VER)
#if !defined(_M_IX86)
#error The RXDK host is 32-bit x86.
#endif
typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef __int64 int64_t;
typedef unsigned __int64 uint64_t;
#define UINT64_MAX (~(uint64_t)0)
#ifndef _SIZE_T_DEFINED
#define _SIZE_T_DEFINED
typedef unsigned int size_t;
#endif
#ifndef offsetof
#define offsetof(type, member) ((size_t)&((type *)0)->member)
#endif
#ifndef NULL
#define NULL 0
#endif
#ifdef __cplusplus
extern "C" {
#else
#define bool _Bool
#define true 1
#define false 0
#endif
void *__cdecl memcpy(void *, const void *, size_t);
void *__cdecl memset(void *, int, size_t);
int __cdecl memcmp(const void *, const void *, size_t);
#ifdef __cplusplus
}
#endif
#else
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif
#endif
