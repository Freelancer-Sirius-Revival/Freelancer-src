// The petal database.
//
// Retail: Common.dll, Common\PetalDB.cpp.

#include "Common/PetalInterfaceDatabase.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DALib/DALib.h"
#include "DACOM/CallDacomStricmp.h"

#include <algorithm>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Helpers local to this file.
namespace
{
    const unsigned PETAL_NAME_CHARS = 0x400;
    const int MAX_PETAL_EXTRAS = 0x10;
    const unsigned PETAL_PATH_CHARS = 0x400;

    PetalInterfaceDatabase s_PetalDB;

    // Cuts the text to the buffer.
    void CopyZ(char* dest, unsigned destChars, const char* src)
    {
        unsigned index = 0;
        for (; index + 1 < destChars && src[index] != '\0'; ++index)
            dest[index] = src[index];
        dest[index] = '\0';
    }

    // The keys of an [ObjectTable].
    PetalCategory ObjectTableCategory(const char* valueName)
    {
        if (CallDacomStricmp(valueName, "room") == 0)
            return PETAL_CATEGORY_ROOM;
        if (CallDacomStricmp(valueName, "cart") == 0)
            return PETAL_CATEGORY_EQUIPMENT_CART;
        if (CallDacomStricmp(valueName, "prop") == 0)
            return PETAL_CATEGORY_PROP;
        return PETAL_CATEGORY_NONE;
    }
} // namespace

PetalInterfaceDatabase::PetalInterfaceDatabase()
{
}

// Retail: 0x0631c040
PetalInterfaceDatabase::~PetalInterfaceDatabase()
{
    Destroy();
}

// Retail: 0x0631c150
void PetalInterfaceDatabase::Destroy()
{
    unsigned category = 0;
    for (; category < PETAL_CATEGORY_COUNT; ++category)
        m_Categories[category].clear();
}

// Retail: 0x0631c750
PetalCategory __cdecl PetalInterfaceDatabase::GetCategory(const char* name)
{
    if (name == nullptr || name[0] == '\0')
        return PETAL_CATEGORY_NONE;
    if (std::strcmp(name, "Room") == 0)
        return PETAL_CATEGORY_ROOM;
    if (std::strcmp(name, "Spaceship") == 0)
        return PETAL_CATEGORY_SPACESHIP;
    if (std::strcmp(name, "Solar") == 0)
        return PETAL_CATEGORY_SOLAR;
    if (std::strcmp(name, "Asteroid") == 0)
        return PETAL_CATEGORY_ASTEROID;
    if (std::strcmp(name, "Equipment") == 0)
        return PETAL_CATEGORY_EQUIPMENT;
    if (std::strcmp(name, "Equipment Cart") == 0)
        return PETAL_CATEGORY_EQUIPMENT_CART;
    if (std::strcmp(name, "Prop") == 0)
        return PETAL_CATEGORY_PROP;

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown Petal category name %s\n", __FILE__, __LINE__,
          name);
    return PETAL_CATEGORY_NONE;
}

// The first record with a nickname stays.
// Retail: 0x0631c870
void PetalInterfaceDatabase::AddRecord(PetalCategory category, const char* nickname, const char* mesh,
                                       char** extraNames, int extraCount)
{
    PetalRecord record;
    record.NicknameID = CreateID(nickname);
    record.Mesh.assign(mesh, strlen(mesh));

    for (int extraIndex = 0; extraIndex < extraCount; ++extraIndex)
        record.Extras.push_back(StringAlloc(extraNames[extraIndex], true));

    m_Categories[category].insert(
        std::pair<const unsigned, PetalRecord>(record.NicknameID, record));
}

// category must not be PETAL_CATEGORY_NONE.
// Retail: 0x0631cb40
const PetalInterfaceDatabase::PetalRecord* PetalInterfaceDatabase::FindRecord(
    PetalCategory category, unsigned long nicknameID) const
{
    std::map<unsigned, PetalRecord>::const_iterator it =
        m_Categories[category].find(nicknameID);
    if (it == m_Categories[category].end())
        return nullptr;
    return &it->second;
}

// A line without a nickname or a mesh is logged and added.
// Retail: 0x0631c210
void PetalInterfaceDatabase::LoadFromINI(const char* relPath)
{
    char fullPath[PETAL_PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (!reader.Open(fullPath, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open petal database file %s\n", __FILE__, __LINE__, fullPath);
        return;
    }

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("ObjectTable"))
            continue;
        while (reader.ReadValue())
        {
            const char* valueName = reader.GetNamePtr();
            const PetalCategory category = ObjectTableCategory(valueName);
            if (category == PETAL_CATEGORY_NONE)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid category '%s' in petal database file %s\n",
                      __FILE__, __LINE__, valueName, fullPath);
            }

            if (reader.IsValueEmpty(0) || reader.IsValueEmpty(1))
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Invalid PetalDB entry %s in .ini file %s, cannot find nickname and mesh\n",
                      __FILE__, __LINE__, reader.GetValueString(), fullPath);
            }

            char nicknameBuf[PETAL_NAME_CHARS];
            char meshBuf[PETAL_NAME_CHARS];
            char extraBufs[MAX_PETAL_EXTRAS][PETAL_NAME_CHARS];
            char* extraPtrs[MAX_PETAL_EXTRAS];

            CopyZ(nicknameBuf, PETAL_NAME_CHARS, reader.GetValueString(0));
            CopyZ(meshBuf, PETAL_NAME_CHARS, reader.GetValueString(1));

            // More than MAX_PETAL_EXTRAS names are ignored.
            int extraCount = 0;
            unsigned paramIndex = 2;
            while (!reader.IsValueEmpty(paramIndex) && extraCount < MAX_PETAL_EXTRAS)
            {
                CopyZ(extraBufs[extraCount], PETAL_NAME_CHARS, reader.GetValueString(paramIndex));
                extraPtrs[extraCount] = extraBufs[extraCount];
                extraCount += 1;
                paramIndex += 1;
            }

            if (category != PETAL_CATEGORY_NONE)
                AddRecord(category, nicknameBuf, meshBuf, extraPtrs, extraCount);
        }
    }

    reader.Close();
}

void __cdecl PetalDBLoad(const char* relPath)
{
    s_PetalDB.LoadFromINI(relPath);
}

void __cdecl PetalDBDestroy()
{
    s_PetalDB.Destroy();
}

const PetalInterfaceDatabase* __cdecl PetalDBGet()
{
    return &s_PetalDB;
}
