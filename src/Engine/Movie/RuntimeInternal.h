// The declarations the parts of movie.dll's C runtime share: the functions and data one part
// defines and another uses.
//
// Retail: movie.dll, the statically linked C runtime.

#pragma once

#include <stdint.h>
#include <windows.h>

// RuntimeLocks.cpp
void MovieInitStaticLocks();
void MovieLockOnexit();

// Heap.cpp
extern HANDLE g_MovieCrtHeap;
int MovieHeapInit();
void MovieHeapShutdown();
void* MovieCrtCalloc(unsigned int count, unsigned int size);
void* MovieNhMalloc(unsigned int size);
void MovieHeapFree(void* block);

// RuntimeExit.cpp
void MovieRuntimeError(unsigned int code);
void MovieExit(int code);
void MovieAmsgExit(int runtimeError);

// RuntimeSignals.cpp
extern LPTOP_LEVEL_EXCEPTION_FILTER g_MovieSavedFilter;
int MovieInitThreadData();
