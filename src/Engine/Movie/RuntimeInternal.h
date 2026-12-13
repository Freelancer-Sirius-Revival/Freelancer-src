// The declarations the parts of movie.dll's C runtime share: the small-block heaps' descriptors
// and the functions and data one part defines and another uses.
//
// Retail: movie.dll, the statically linked C runtime.

#pragma once

#include <stdint.h>
#include <windows.h>

// V6 tracks free size classes across 32 individually committed parts of a 1 MB region.
struct MovieSbhGroup
{
    uint32_t BitmapLo;
    uint32_t BitmapHi;
    uint32_t CommitMap; // set bits mark uncommitted parts
    uint8_t* Region;
    uint8_t* Header;
};

// V5 keeps one descriptor per 4 MB region in a circular list.
struct MovieOldSbhDesc
{
    MovieOldSbhDesc* Next;
    MovieOldSbhDesc* Prev;
    uint32_t* Rover;
    uint32_t* CommitCursor;
    uint8_t* Region;
    uint8_t* RegionLimit;
    uint32_t PageInfo[0x800]; // pairs of free unit count and smallest failed request per page
    uint32_t PastEnd[2];
};

// Slots in the runtime's lock table. The other slots are unused.
enum MovieLockIndex
{
    MOVIE_LOCK_SIGNAL = 1,
    MOVIE_LOCK_STREAMS = 2,
    MOVIE_LOCK_HEAP = 9,
    MOVIE_LOCK_ONEXIT = 0x0d,
    MOVIE_LOCK_TABLE = 0x11,
    MOVIE_LOCK_LOCALE = 0x13,
};

// RuntimeLocks.cpp
void MovieInitStaticLocks();
void MovieUnlock(int index);
void MovieLock(int index);
void MovieLockOnexit();
void MovieUnlockOnexit();

// RuntimeLocale.cpp
int MovieCrtStrtol(const char* text, char** end, int base);

// Sbh.cpp
extern unsigned int g_MovieSbhThreshold;
extern MovieSbhGroup* g_MovieSbhGroups;
extern int g_MovieSbhCount;
int MovieSbhInit(unsigned int threshold);
void* MovieSbhAlloc(unsigned int size);
MovieSbhGroup* MovieSbhFind(void* block);
void MovieSbhFree(MovieSbhGroup* group, void* block);

// OldSbh.cpp
extern MovieOldSbhDesc g_MovieOldSbhFirst;
void MovieOldSbhImage();
MovieOldSbhDesc* MovieOldSbhInit();
uint8_t* MovieOldSbhFind(void* block, MovieOldSbhDesc** outDesc, uint8_t** outPage);
void MovieOldSbhFree(MovieOldSbhDesc* desc, uint8_t* page, uint8_t* header);
uint8_t* MovieOldSbhAlloc(unsigned int classValue);

// Heap.cpp
extern HANDLE g_MovieCrtHeap;
int MovieHeapInit(int serializeFlag);
void MovieHeapShutdown();
void* MovieCrtCalloc(unsigned int count, unsigned int size);
void* MovieNhMalloc(unsigned int size, int nhFlag);
void MovieHeapFree(void* block);

// RuntimeExit.cpp
void MovieRuntimeError(unsigned int code);
void MovieExit(int code);
void MovieAmsgExit(int runtimeError);

// RuntimeSignals.cpp
extern LPTOP_LEVEL_EXCEPTION_FILTER g_MovieSavedFilter;
int MovieInitThreadData();
int* MovieErrnoSlot();
