// The string pool with its index, and the count of the bytes that each client puts into it.
//
// s_StringCacheOwner must be constructed before the CacheString globals of the goods files. This
// file therefore stands first among them in Common.vcxproj.
//
// Retail: Common.dll, Common\StringCache.cpp.

#include "Common/INIReader.h"
#include "Common/Archetype.h"

#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"
#include "Decomp/TextBuffer.h"

#include <string.h>

#include <map>
#include <utility>

// Types and helpers local to this file.
namespace
{
    // Strings that are shared grow from the start of the pool, temporary ones from its end. Nothing
    // is freed or moved. Byte 0 is the empty string.
    const unsigned int STRING_CACHE_POOL_BYTES = 0x180000;
    char s_StringCachePool[STRING_CACHE_POOL_BYTES];
    unsigned int s_StringCacheBottom = 1;
    unsigned int s_StringCacheTop = STRING_CACHE_POOL_BYTES;
    unsigned int s_StringCacheInternedCount = 1;
    unsigned int s_StringCacheTemporaryCount = 0;

    // Compares without case.
    struct StringCacheLess
    {
        bool operator()(char const* left, char const* right) const
        {
            return CallDacomStricmp(left, right) < 0;
        }
    };

    typedef std::map<char const*, char*, StringCacheLess> StringCacheIndex;
    StringCacheIndex* s_StringCacheIndex = nullptr;

    // Retail: 0x06333bb0
    void EnsureStringCacheIndex()
    {
        if (s_StringCacheIndex == nullptr)
            s_StringCacheIndex = new StringCacheIndex();
    }

    void DestroyStringCacheIndex()
    {
        if (s_StringCacheIndex == nullptr)
            return;
        delete s_StringCacheIndex;
        s_StringCacheIndex = nullptr;
    }

    // Drops the index at the end of the process.
    struct StringCacheOwner
    {
        ~StringCacheOwner()
        {
            DestroyStringCacheIndex();
        }
    };

    StringCacheOwner s_StringCacheOwner;

    // Strings and bytes per source: 0 for the game's own data and single player, 1 to 128 for the
    // connections of RemoteClient. The source is set per thread, because FLServer's window thread
    // also uses the pool.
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

    // Logs once per process: the game data, all clients together and the three clients with the
    // most bytes.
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

        // The longest text has 166 characters.
        char clients[192];
        clients[0] = '\0';
        for (unsigned int rank = 0; rank < TOP_CLIENT_COUNT && top[rank] != 0; ++rank)
        {
            char client[80];
            FormatToBuffer(client, "%s client %u: %u bytes in %u strings",
                           rank == 0 ? "; most from" : ",", top[rank], s_StringCacheTally[top[rank]].Bytes,
                           s_StringCacheTally[top[rank]].Strings);
            AppendToBuffer(clients, client);
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: StringCache full: game data %u bytes in %u strings, clients %u bytes "
              "in %u strings%s",
              __FILE__, line, s_StringCacheTally[0].Bytes, s_StringCacheTally[0].Strings, clientBytes,
              clientStrings, clients);
    }
} // namespace

void __cdecl StringCacheSetSource(GameClientID clientID)
{
    unsigned int const source = (unsigned int)clientID;
    s_StringCacheSource = source < STRING_CACHE_SOURCE_COUNT ? source : 0;
}

GameClientID __cdecl StringCacheGetSource()
{
    return (GameClientID)s_StringCacheSource;
}

// Retail: 0x06333ca0
char* __cdecl StringAlloc(char const* text, bool temporary)
{
    if (text == nullptr || *text == '\0')
        return s_StringCachePool;

    if (temporary)
    {
        unsigned int const length = (unsigned int)strlen(text);
        if (length + 1 > s_StringCacheTop - s_StringCacheBottom)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: StringCache overflow! (%d KB)", __FILE__, __LINE__,
                  STRING_CACHE_POOL_BYTES / 1024);
            ReportStringCacheFull(__LINE__);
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
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: StringCache overflow! (%d KB)", __FILE__, __LINE__,
                  STRING_CACHE_POOL_BYTES / 1024);
        ReportStringCacheFull(__LINE__);
        return s_StringCachePool;
    }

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
    Value = s_StringCachePool;
}

// Retail: 0x06333c70
void __cdecl StringShutdown()
{
    DestroyStringCacheIndex();
}
