// The shortest paths between the systems: search, files and lookup.
//
// Retail: Content.dll.

#include "SystemConnections.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/GateLocks.h"
#include "Core/StaticIDs.h"
#include "SystemInfo.h"
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "ReadFile/ReadFile.h"

#include <cstdio>
#include <iterator>
#include <stdlib.h>
#include <vector>

// Variables and helpers local to this file.
namespace
{
// The shortest paths over all connections, over jump gates and over jump holes.
SystemPathTable s_SystemPathsAll;
SystemPathTable s_SystemPathsGate;
SystemPathTable s_SystemPathsHole;

// Null for any other type.
SystemPathTable* GetSystemPathTable(int type)
{
    switch (type)
    {
    case CONN_TYPE_ALL: return &s_SystemPathsAll;
    case CONN_TYPE_JUMP_GATE: return &s_SystemPathsGate;
    case CONN_TYPE_JUMP_HOLE: return &s_SystemPathsHole;
    default: return nullptr;
    }
}

// The enumerator has no constructor.
void ResetConnectionEnumerator(pub::System::ConnectionEnumerator& enumerator)
{
    for (unsigned int index = 0; index < pub::System::ConnectionEnumerator::CAPACITY; ++index)
    {
        enumerator.Object[index].Clear();
    }
    enumerator.Count = 0;
}

bool s_SystemPathTablesBuilt = false;

// Stands for a gate that is locked for every player.
GameClientID const ANY_PLAYER_ID = NO_CLIENT_ID;

// The paths from one system. A path to a system without a CSystemInfo is dropped.
void BuildSystemPathsFrom(StarSystemID sourceSystemID, ConnectionType type, SystemPathTable* table)
{
    std::list<std::list<StarSystemID>> queue;
    std::list<StarSystemID> neighbours;
    CollectOpenConnectionSystems(sourceSystemID, &neighbours, type);
    for (StarSystemID neighbourID : neighbours)
    {
        std::list<StarSystemID> path;
        path.push_back(sourceSystemID);
        path.push_back(neighbourID);
        queue.push_back(path);
    }

    while (!queue.empty())
    {
        std::list<StarSystemID> path;
        CopyShortestPath(&queue, &path);
        StarSystemID const lastSystemID = path.back();

        queue.remove(path);
        if (type != CONN_TYPE_ALL && FindSystemInfo(lastSystemID) == nullptr)
            continue;

        SystemPathsFrom& paths = (*table)[sourceSystemID];
        // The path from the system to itself.
        paths.insert(SystemPathsFrom::value_type(sourceSystemID,
                                                 std::list<StarSystemID>(1, sourceSystemID)));

        int const knownLength = GetSystemPathLength(sourceSystemID, lastSystemID, type);
        if (knownLength >= 0 && knownLength <= (int)path.size())
            continue;
        paths[lastSystemID] = path;

        std::list<StarSystemID> next;
        CollectOpenConnectionSystems(lastSystemID, &next, type);
        for (StarSystemID nextID : next)
        {
            std::list<StarSystemID> longer(path);
            longer.push_back(nextID);
            queue.push_back(longer);
        }
    }
}

// Null when the table has no path between the systems.
std::list<StarSystemID> const* FindSystemPath(StarSystemID fromSystemID, StarSystemID toSystemID,
                                              int type)
{
    SystemPathTable const* table = GetSystemPathTable(type);
    if (table == nullptr)
        return nullptr;
    SystemPathTable::const_iterator const from = table->find(fromSystemID);
    if (from == table->end())
        return nullptr;
    SystemPathsFrom::const_iterator const to = from->second.find(toSystemID);
    if (to == from->second.end())
        return nullptr;
    return &to->second;
}

// -1 when the system has no such connection object.
int FindConnection(StarSystemID systemID, WorldObjectID objectID,
                   pub::System::ConnectionEnumerator* enumerator)
{
    ResetConnectionEnumerator(*enumerator);
    if (pub::System::EnumerateConnections(systemID, *enumerator, CONN_TYPE_ALL) != 0)
        return -1;
    for (int index = 0; index < (int)enumerator->Count; ++index)
    {
        if (enumerator->ObjectID[index] == objectID)
            return index;
    }
    return -1;
}

void LoadSystemPathTable(char const* fileName, SystemPathTable* table)
{
    table->clear();
    INIReader reader;
    OpenContentDataINI(fileName, &reader);
    reader.WarnUnknownNames();
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("SystemConnections"))
            LoadSystemPathSection(&reader, table);
    }
    reader.Close();
}

bool HasSystemPathNames(std::list<StarSystemID> const& path,
                        std::map<StarSystemID, FixedString<0x10>> const& names)
{
    for (StarSystemID systemID : path)
    {
        if (names.find(systemID) == names.end())
            return false;
    }
    return true;
}

// Leaves out a path with a system that names does not have: a jump object can name a system
// that universe.ini does not define, and a nickname of more than 15 characters is cut. Without
// writePathSystems the lines have only the first and the last system.
void WriteSystemPathFile(FILE* file, bool writePathSystems, SystemPathTable const& table,
                         std::map<StarSystemID, FixedString<0x10>> const& names)
{
    for (auto const& [fromID, pathsFrom] : table)
    {
        fprintf(file, "[SystemConnections]\n\n");
        for (auto const& [toID, path] : pathsFrom)
        {
            if (!HasSystemPathNames(path, names))
                continue;
            fprintf(file, "Path = %s, %s", names.find(fromID)->second.Data,
                    names.find(toID)->second.Data);
            if (writePathSystems)
            {
                for (StarSystemID pathSystemID : path)
                    fprintf(file, ", %s", names.find(pathSystemID)->second.Data);
            }
            fprintf(file, "\n");
        }
        fprintf(file, "\n");
    }
}
} // namespace

// Retail: 0x06f29b20
int GetSystemPathLength(StarSystemID fromSystemID, StarSystemID toSystemID, ConnectionType type)
{
    std::list<StarSystemID> const* path = FindSystemPath(fromSystemID, toSystemID, type);
    return path != nullptr ? (int)path->size() : -1;
}

// The first connection object that leads to the second system of the path.
// Retail: 0x06f29c10
WorldObjectID GetNextHopConnectionObject(StarSystemID fromSystemID, StarSystemID toSystemID, int type)
{
    std::list<StarSystemID> const* path = FindSystemPath(fromSystemID, toSystemID, type);
    if (path == nullptr || path->size() < 2)
        return NO_OBJECT_ID;
    StarSystemID const nextSystemID = *std::next(path->begin());
    if (!IsSetID(fromSystemID) || !IsSetID(nextSystemID))
        return NO_OBJECT_ID;

    pub::System::ConnectionEnumerator enumerator;
    ResetConnectionEnumerator(enumerator);
    if (pub::System::EnumerateConnections(fromSystemID, enumerator, (ConnectionType)type) != 0)
        return NO_OBJECT_ID;
    for (int index = 0; index < (int)enumerator.Count; ++index)
    {
        if (enumerator.GotoSystemID[index] == nextSystemID)
            return enumerator.ObjectID[index];
    }
    return NO_OBJECT_ID;
}

// Retail: 0x06f29d80
std::list<StarSystemID> GetSystemPath(StarSystemID fromSystemID, StarSystemID toSystemID, int type)
{
    std::list<StarSystemID> const* path = FindSystemPath(fromSystemID, toSystemID, type);
    return path != nullptr ? *path : std::list<StarSystemID>();
}

// Retail: 0x06f2a190
int GetConnectionPosition(StarSystemID systemID, WorldObjectID objectID, Vector* outPosition)
{
    pub::System::ConnectionEnumerator enumerator;
    int const index = FindConnection(systemID, objectID, &enumerator);
    if (index < 0)
        return PUB_RESULT_NOT_FOUND;
    *outPosition = enumerator.Pos[index];
    return 0;
}

// Retail: 0x06f2a240
int GetConnectionGotoSystem(StarSystemID systemID, WorldObjectID objectID, StarSystemID* outGotoSystemID)
{
    pub::System::ConnectionEnumerator enumerator;
    int const index = FindConnection(systemID, objectID, &enumerator);
    if (index < 0)
        return PUB_RESULT_NOT_FOUND;
    *outGotoSystemID = enumerator.GotoSystemID[index];
    return 0;
}

// The first path between two systems counts, and the first section of a system.
// Retail: 0x06f29320
void __cdecl LoadSystemPathSection(INIReader* reader, SystemPathTable* table)
{
    StarSystemID toSystemID = NO_SYSTEM_ID;
    StarSystemID fromSystemID = NO_SYSTEM_ID;
    StarSystemID pathSystemID = NO_SYSTEM_ID;      // a name that is not found repeats the system before it
    std::list<StarSystemID> path;
    SystemPathsFrom paths;
    while (reader->ReadValue())
    {
        if (reader->IsValue("Path"))
        {
            // From, to, then the systems of the path.
            pub::GetSystemID(fromSystemID, reader->GetValueString(0));
            pub::GetSystemID(toSystemID, reader->GetValueString(1));
            for (unsigned int index = 2; !reader->IsValueEmpty(index); ++index)
            {
                pub::GetSystemID(pathSystemID, reader->GetValueString(index));
                path.push_back(pathSystemID);
            }
        }
        paths.insert(SystemPathsFrom::value_type(toSystemID, path));
        path.clear();
    }
    if (IsSetID(fromSystemID))
        table->insert(SystemPathTable::value_type(fromSystemID, paths));
}

// Retail: 0x06f29750
void __cdecl LoadSystemPathTables()
{
    LoadSystemPathTable("Universe\\systems_shortest_path.ini", &s_SystemPathsAll);
    LoadSystemPathTable("Universe\\shortest_legal_path.ini", &s_SystemPathsGate);
    LoadSystemPathTable("Universe\\shortest_illegal_path.ini", &s_SystemPathsHole);
}

// Retail: 0x06f29a90
void __cdecl InitSystemPathTables()
{
    char dataDir[MAX_PATH];
    char fullPath[MAX_PATH];
    IFileSystem* dataFileSystem = pub::GetDataPath();
    dataFileSystem->GetFileSysPath(dataDir, MAX_PATH);
    _makepath(fullPath, nullptr, dataDir, "Universe\\systems_shortest_path.ini", nullptr);
    FILE* file = fopen(fullPath, "r");
    if (file == nullptr)
    {
        BuildSystemPathTables(true);
        return;
    }
    LoadSystemPathTables();
    fclose(file);
}

// Retail: 0x06f2a0b0
void __cdecl CollectOpenConnectionSystems(StarSystemID systemID, std::list<StarSystemID>* out,
                                          ConnectionType type)
{
    pub::System::ConnectionEnumerator enumerator;
    ResetConnectionEnumerator(enumerator);
    if (pub::System::EnumerateConnections(systemID, enumerator, type) != 0)
        return;
    for (int index = 0; index < (int)enumerator.Count; ++index)
    {
        StarSystemID const gotoSystemID = enumerator.GotoSystemID[index];
        if (!IsContentGateLocked(ANY_PLAYER_ID, enumerator.ObjectID[index]))
            out->push_back(gotoSystemID);
    }
}

// Of paths with the same length the first one wins.
// Retail: 0x06f2a2e0
int __cdecl CopyShortestPath(std::list<std::list<StarSystemID>> const* paths, std::list<StarSystemID>* out)
{
    int bestLength = -1;
    for (std::list<StarSystemID> const& path : *paths)
    {
        int const length = (int)path.size();
        if (bestLength != -1 && bestLength <= length)
            continue;
        if (out != &path)
            *out = path;
        bestLength = length;
    }
    return bestLength;
}

// Retail: 0x06f2a400
void __cdecl BuildSystemPathTables(bool write)
{
    if (s_SystemPathTablesBuilt)
        return;
    s_SystemPathsHole.clear();
    s_SystemPathsGate.clear();
    s_SystemPathsAll.clear();
    s_SystemPathTablesBuilt = true;

    std::map<StarSystemID, CSystemInfo> const systems(*GetSystemInfos());

    for (auto const& [systemID, system] : systems)
        BuildSystemPathsFrom(systemID, CONN_TYPE_ALL, &s_SystemPathsAll);
    for (auto const& [systemID, system] : systems)
        BuildSystemPathsFrom(systemID, CONN_TYPE_JUMP_GATE, &s_SystemPathsGate);
    for (auto const& [systemID, system] : systems)
        BuildSystemPathsFrom(systemID, CONN_TYPE_JUMP_HOLE, &s_SystemPathsHole);

    if (write)
        WriteSystemPathTables();
}

// The files are written to ..\data\Universe below the working directory.
// Retail: 0x06f2bf30
void __cdecl WriteSystemPathTables()
{
    std::map<StarSystemID, FixedString<0x10>> names;
    INIReader reader;
    OpenContentDataINI("Universe\\universe.ini", &reader);
    StarSystemID systemID = NO_SYSTEM_ID;
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("System"))
            continue;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("nickname"))
                continue;
            FixedString<0x10> nickname;
            nickname = reader.GetValueString(0);
            pub::GetSystemID(systemID, nickname.Data);
            names.insert(std::map<StarSystemID, FixedString<0x10>>::value_type(systemID, nickname));
        }
    }
    reader.Close();

    FILE* allFile = fopen("..\\data\\Universe\\systems_shortest_path.ini", "wt");
    bool const allFileOpened = allFile != nullptr;
    if (allFile != nullptr)
    {
        WriteSystemPathFile(allFile, true, s_SystemPathsAll, names);
        fclose(allFile);
    }

    // The gate file has the systems of the paths only when the first file could be opened.
    FILE* gateFile = fopen("..\\data\\Universe\\shortest_legal_path.ini", "wt");
    if (gateFile != nullptr)
    {
        WriteSystemPathFile(gateFile, allFileOpened, s_SystemPathsGate, names);
        fclose(gateFile);
    }

    FILE* holeFile = fopen("..\\data\\Universe\\shortest_illegal_path.ini", "wt");
    if (holeFile != nullptr)
    {
        WriteSystemPathFile(holeFile, true, s_SystemPathsHole, names);
        fclose(holeFile);
    }
}
