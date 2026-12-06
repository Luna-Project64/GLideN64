// Force-included (via -include) portability shims for building the
// Windows-flavor GLideN64 sources natively on Linux against the DoWS
// Windows-compatibility environment.
#pragma once

//#include <math.h>

// The MSVC SDK headers used by the original project provide a `boolean`
// typedef; the DoWS headers do not.
#ifndef __boolean_defined
#define __boolean_defined
typedef unsigned char boolean;
#endif

#if defined(__clang__) || defined(__GNUC__)

// MSVC intrinsic used by gDP.cpp; not available outside MSVC targets.
static inline void __movsd(unsigned long *_Dst, const unsigned long *_Src, unsigned long _Count)
{
	__builtin_memcpy(_Dst, _Src, _Count * sizeof(unsigned long));
}

// MSVC secure-CRT helpers used by Log.cpp / CommonAPIImpl_windows.cpp.
#include <string.h>
#ifdef __cplusplus
template <size_t N>
static inline char *strcat_s(char (&dst)[N], const char *src)
{
	return strcat(dst, src);
}
#endif
static inline char *strcpy_s(char *dst, size_t sizeInBytes, const char *src)
{
	strncpy(dst, src, sizeInBytes - 1);
	dst[sizeInBytes - 1] = '\0';
	return dst;
}

// MSVC <fcntl.h>/<io.h> constants and low-I/O helpers not provided by the
// DoWS environment (used by CommonAPIImpl_windows.cpp).
#include <fcntl.h>
#include <unistd.h>
#ifndef _O_BINARY
#define _O_BINARY 0
#endif
#ifndef _O_WRONLY
#define _O_WRONLY O_WRONLY
#endif
#ifndef _O_CREAT
#define _O_CREAT O_CREAT
#endif
#ifndef _O_EXCL
#define _O_EXCL O_EXCL
#endif
#ifndef _close
#define _close close
#endif

#endif // __clang__ || __GNUC__
