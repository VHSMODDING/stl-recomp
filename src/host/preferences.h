#pragma once
#include <stdio.h>
#include <unistd.h>

/* Replace an existing preference atomically. The Windows CRT's rename
 * rejects an existing destination, including on the second save. */
#ifdef _WIN32
__declspec(dllimport) int __stdcall MoveFileExA(const char *, const char *, unsigned long);
static inline int replace_preference(const char *tmp, const char *path) {
    return !MoveFileExA(tmp, path, 1 /* MOVEFILE_REPLACE_EXISTING */);
}
#else
#define replace_preference rename
#endif
