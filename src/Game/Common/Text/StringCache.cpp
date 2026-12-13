// The string cache: the static string pool, its case-insensitive intern index and the static
// owner whose destructor drops that index.
//
// Also StringAlloc, StringShutdown and CacheString::Clear, and the decomp's tally of the bytes each
// source (the game, a client) put into the pool, logged once when the pool is first found full
// (StringCacheSetSource). s_StringCacheOwner must be constructed (its atexit destructor
// registered) before the CacheString globals of the goods files (EquipDesc::CARGO_BAY_HP_NAME),
// so this file keeps INIReader.cpp's slot in Common.vcxproj, first among its siblings.
//
// Retail: Common.dll, Common\StringCache.cpp.

#include "Common/INIReader.h"
#include "Common/Archetype.h" // CacheString (Clear lives with the StringCache pool)

#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <stdio.h>
#include <string.h>

#include <map>
#include <utility>

// Types and helpers local to this file.
namespace
{
    const char STRING_CACHE_SOURCE_PATH[] = "E:\\FL\\Scratch\\Source\\Common\\StringCache.cpp";

    // One static pool of 0x180000 bytes (the overflow message prints it as 0x600 KB). Byte 0 is
    // the shared empty string: StringAlloc(null / "") and CacheString::Clear both hand it out.
    // Interned strings grow up from the bottom cursor, temporary ones down from the top cursor;
    // nothing is ever freed or moved, so every pointer stays valid until the process ends
    // (StringShutdown only drops the index).
    const unsigned int STRING_CACHE_POOL_BYTES = 0x180000;
    char s_StringCachePool[STRING_CACHE_POOL_BYTES];
    unsigned int s_StringCacheBottom = 1;
    unsigned int s_StringCacheTop = STRING_CACHE_POOL_BYTES;
    unsigned int s_StringCacheInternedCount = 1;
    unsigned int s_StringCacheTemporaryCount = 0;

    // The intern index: a unique map keyed by the pooled copy, ordered by DACOM stricmp, so
    // interning is case-insensitive. The mapped value is the pooled pointer itself.
    struct StringCacheLess
    {
        bool operator()(char const* left, char const* right) const
        {
            return CallDacomStricmp(left, right) < 0;
        }
    };

    typedef std::map<char const*, char*, StringCacheLess> StringCacheIndex;
    StringCacheIndex* s_StringCacheIndex = nullptr;

    // Creates the index the first time an interned string is requested.
    // Retail: 0x06333bb0
    void EnsureStringCacheIndex()
    {
        if (s_StringCacheIndex == nullptr)
            s_StringCacheIndex = new StringCacheIndex();
    }

    // Shared by StringShutdown and the destructor of s_StringCacheOwner. The pool and its
    // cursors stay.
    void DestroyStringCacheIndex()
    {
        if (s_StringCacheIndex == nullptr)
            return;
        delete s_StringCacheIndex;
        s_StringCacheIndex = nullptr;
    }

    // The static StringCache object; its destructor, run at exit, drops the index.
    struct StringCacheOwner
    {
        ~StringCacheOwner()
        {
            DestroyStringCacheIndex();
        }
    };

    StringCacheOwner s_StringCacheOwner;

    // Decomp-only: which source put the strings into the pool, for one log line when the pool is
    // found full. Source 0 is everything not attributed to a client (the game's own data, the
    // whole of single player, the client process); 1..128 are the ids RemoteClient gives its
    // 128 connections. Per source: the strings copied into the pool (interned or temporary)
    // and the bytes they took. The source is per thread: the server dispatches client packets
    // on its own thread, and FLServer's window thread must not be counted against a client.
    const unsigned int STRING_CACHE_SOURCE_COUNT = 129;

    struct StringCacheTally
    {
        unsigned int Strings;
        unsigned int Bytes;
    };

    StringCacheTally s_StringCacheTally[STRING_CACHE_SOURCE_COUNT];
    thread_local unsigned int s_StringCacheSource = 0;
    bool s_StringCacheFullReported = false;

    void CountStringCacheCopy(unsigned int bytes)
    {
        StringCacheTally& tally = s_StringCacheTally[s_StringCacheSource];
        tally.Strings += 1;
        tally.Bytes += bytes;
    }

    // The first time a StringAlloc fails in a process: the bytes and strings of the game's own
    // data, of all clients, and of the (at most) three clients that took the most bytes.
    void ReportStringCacheFull(int line)
    {
        if (s_StringCacheFullReported)
            return;
        s_StringCacheFullReported = true;

        unsigned int clientStrings = 0;
        unsigned int clientBytes = 0;
        const unsigned int TOP_CLIENT_COUNT = 3;
        unsigned int top[TOP_CLIENT_COUNT] = {0, 0, 0};
        for (unsigned int source = 1; source < STRING_CACHE_SOURCE_COUNT; ++source)
        {
            StringCacheTally const& tally = s_StringCacheTally[source];
            clientStrings += tally.Strings;
            clientBytes += tally.Bytes;
            if (tally.Strings == 0)
                continue;
            unsigned int candidate = source;
            for (unsigned int rank = 0; rank < TOP_CLIENT_COUNT; ++rank)
            {
                if (top[rank] != 0 && s_StringCacheTally[candidate].Bytes <= s_StringCacheTally[top[rank]].Bytes)
                    continue;

                unsigned int const displaced = top[rank];
                top[rank] = candidate;
                candidate = displaced;
                if (candidate == 0)
                    break;
            }
        }

        // At most 62 + 2 x 52 characters: "; most from client 128: 4294967295 bytes in 4294967295
        // strings", then two ", client ..." parts.
        char clients[192];
        clients[0] = '\0';
        for (unsigned int rank = 0; rank < TOP_CLIENT_COUNT && top[rank] != 0; ++rank)
        {
            sprintf(clients + strlen(clients), "%s client %u: %u bytes in %u strings",
                    rank == 0 ? "; most from" : ",", top[rank], s_StringCacheTally[top[rank]].Bytes,
                    s_StringCacheTally[top[rank]].Strings);
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: StringCache full: game data %u bytes in %u strings, clients %u bytes "
              "in %u strings%s",
              STRING_CACHE_SOURCE_PATH, line, s_StringCacheTally[0].Bytes, s_StringCacheTally[0].Strings, clientBytes,
              clientStrings, clients);
    }
} // namespace

void __cdecl StringCacheSetSource(unsigned int clientID)
{
    // Decomp-only (the original has no such function): RemoteClient.dll names the client whose
    // packet the server thread is handling, and 0 again afterwards; an id outside 1..128 counts
    // as 0.
    s_StringCacheSource = clientID < STRING_CACHE_SOURCE_COUNT ? clientID : 0;
}

unsigned int __cdecl StringCacheGetSource()
{
    // Server.dll reads the sender of the packet it is handling here.
    return s_StringCacheSource;
}

// Interns case-insensitively unless temporary. Overflow returns the shared empty string.
// Retail: 0x06333ca0
char* __cdecl StringAlloc(char const* text, bool temporary)
{
    if (text == nullptr || *text == '\0')
        return s_StringCachePool;

    if (temporary)
    {
        // Not interned: the copy goes directly below the top cursor.
        unsigned int const length = (unsigned int)strlen(text);
        if (length + 1 > s_StringCacheTop - s_StringCacheBottom)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: StringCache overflow! (%d KB)", STRING_CACHE_SOURCE_PATH,
                  0xb9, 0x600);
            ReportStringCacheFull(0xb9);
            return s_StringCachePool;
        }
        s_StringCacheTop -= length + 1;
        char* const copy = s_StringCachePool + s_StringCacheTop;
        memcpy(copy, text, length + 1);
        s_StringCacheTemporaryCount += 1;
        CountStringCacheCopy(length + 1);
        return copy;
    }

    EnsureStringCacheIndex();
    StringCacheIndex::iterator const found = s_StringCacheIndex->find(text);
    if (found != s_StringCacheIndex->end() && found->second != nullptr)
        return found->second;

    unsigned int const length = (unsigned int)strlen(text);
    if (length + 1 > s_StringCacheTop - s_StringCacheBottom)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: StringCache overflow! (%d KB)", STRING_CACHE_SOURCE_PATH,
              0xa9, 0x600);
        ReportStringCacheFull(0xa9);
        return s_StringCachePool;
    }

    // Unique insert of {copy, 0}: an existing key (with a null value) keeps its node.
    char* const copy = s_StringCachePool + s_StringCacheBottom;
    memcpy(copy, text, length + 1);
    std::pair<StringCacheIndex::iterator, bool> const inserted =
        s_StringCacheIndex->insert(StringCacheIndex::value_type(copy, nullptr));
    inserted.first->second = copy;
    s_StringCacheInternedCount += 1;
    s_StringCacheBottom = s_StringCacheBottom + length + 1;
    CountStringCacheCopy(length + 1);
    return copy;
}

// Retail: 0x06333e30
void CacheString::Clear()
{
    // The pool's shared empty string.
    Value = s_StringCachePool;
}

// Drops the index. Existing pointers stay valid and new strings keep using the remaining pool.
// Retail: 0x06333c70
void __cdecl StringShutdown()
{
    DestroyStringCacheIndex();
}
