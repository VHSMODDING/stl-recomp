#pragma once
#include "posix.h"
#include <limits.h>
/* win32hle's realpath implementation expects a 4096-byte destination. */
#undef PATH_MAX
#define PATH_MAX 4096

#if defined(__clang__) && __clang_major__ < 19
/* Skip the unused helper. Older Clang plus MinGW intrin.h
 * otherwise emits a global __cpuidex in every SDL translation unit. */
#define __INTRINSIC_DEFINED___cpuidex
#endif
