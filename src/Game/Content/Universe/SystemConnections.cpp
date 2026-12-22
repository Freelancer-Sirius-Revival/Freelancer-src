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
#include <stdlib.h>
#include <vector>

SystemPathTable g_SystemPathsAll;
SystemPathTable g_SystemPathsGate;
SystemPathTable g_SystemPathsHole;

// Helpers local to this file.
namespace
{
// Null for any other type.
SystemPathTable* GetSystemPathTable(int type)
{
    switch (type)
    {
    case CONN_TYPE_ALL: return &g_SystemPathsAll;
    case CONN_TYPE_JUMP_GATE: return &g_SystemPathsGate;
    case CONN_TYPE_JUMP_HOLE: return &g_SystemPathsHole;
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
unsigned int const ANY_PLAYER_ID = 0;

// The paths from one system. A path to a system without a CSystemInfo is dropped.
void BuildSystemPathsFrom(unsigned int sourceSystemID, ConnectionType type, SystemPathTable* table)
{
    std::list<std::list<unsigned int>> queue;
    std::list<unsigned int> neighbours;
    CollectOpenConnectionSystems(sourceSystemID, &neighbours, type);
    for (unsigned int neighbourID : neighbours)
    {
        std::list<unsigned int> path;
        path.push_back(sourceSystemID);
        path.push_back(neighbourID);
        queue.push_back(path);
    }

    while (!queue.empty())
    {
        std::list<unsigned int> path;
        CopyShortestPath(&queue, &path);
        unsigned int const lastSystemID = path.back();

        unsigned int const checkedSystemID = (type == CONN_TYPE_ALL) ? sourceSystemID : lastSystemID;
        if (FindSystemInfo(&checkedSystemID) == nullptr)
        {
            if (type != CONN_TYPE_ALL)
                queue.remove(path);
            continue;
        }

        // The path from the system to itself.
        SystemPathsFrom emptyPaths;
        table->insert(SystemPathTable::value_type(sourceSystemID, emptyPaths));
        SystemPathTable::iterator from = table->find(sourceSystemID);
        if (from != table->end())
        {
            std::list<unsigned int> self;
            self.push_back(sourceSystemID);
            from->second.insert(SystemPathsFrom::value_type(sourceSystemID, self));
        }

        queue.remove(path);

        int const knownLength = GetSystemPathLength(sourceSystemID, lastSystemID, type);
        if (knownLength >= 0 && knownLength <= (int)path.size())
            continue;

        std::list<unsigned int> next;

        from = table->find(sourceSystemID);
        if (from != table->end())
        {
            SystemPathsFrom::iterator to = from->second.find(lastSystemID);
            if (to == from->second.end())
            {
                SystemPathsFrom scratch;
                scratch.insert(SystemPathsFrom::value_type(lastSystemID, path));
                from->second.insert(SystemPathsFrom::value_type(lastSystemID, path));
            }
            else
            {
                to->second = path;
            }
        }

        CollectOpenConnectionSystems(lastSystemID, &next, type);
        for (unsigned int nextID : next)
        {
            std::list<unsigned int> longer(path);
            longer.push_back(nextID);
            queue.push_back(longer);
        }
    }
}

bool HasSystemPathNames(std::list<unsigned int> const& path,
                        std::map<unsigned int, FixedString<0x10>> const& names)
{
    for (unsigned int systemID : path)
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
                         std::map<unsigned int, FixedString<0x10>> const& names)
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
                for (unsigned int pathSystemID : path)
                    fprintf(file, ", %s", names.find(pathSystemID)->second.Data);
            }
            fprintf(file, "\n");
        }
        fprintf(file, "\n");
    }
}
} // namespace

// Retail: 0x06f29b20
int GetSystemPathLength(unsigned int fromSystemID, unsigned int toSystemID, ConnectionType type)
{
    SystemPathTable* table = GetSystemPathTable(type);
    if (table == nullptr)
    {
        return -1;
    }
    SystemPathTable::iterator outer = table->find(fromSystemID);
    if (outer == table->end())
    {
        return -1;
    }
    SystemPathsFrom::iterator inner = outer->second.find(toSystemID);
    if (inner == outer->second.end())
    {
        return -1;
    }
    return (int)inner->second.size();
}

// The first connection object that leads to the second system of the path.
// Retail: 0x06f29c10
unsigned int GetNextHopConnectionObject(unsigned int fromSystemID, unsigned int toSystemID, int type)
{
    std::list<unsigned int> path = GetSystemPath(fromSystemID, toSystemID, type);

    unsigned int nextSystemID = 0;
    if (path.size() != 0)
    {
        std::list<unsigned int>::iterator second = path.begin();
        ++second;
        if (second != path.end())
        {
            nextSystemID = *second;
        }
    }

    unsigned int result = 0;
    unsigned int systemID = fromSystemID;
    if (!IsSetID(systemID) || !IsSetID(nextSystemID))
        return result;

    pub::System::ConnectionEnumerator enumerator;
    ResetConnectionEnumerator(enumerator);
    if (pub::System::EnumerateConnections(systemID, enumerator, (ConnectionType)type) == 0)
    {
        for (int index = 0; index < (int)enumerator.Count; ++index)
        {
            if (enumerator.GotoSystemID[index] == nextSystemID)
            {
                result = enumerator.ObjectID[index];
                break;
            }
        }
    }
    return result;
}

// Retail: 0x06f29d80
std::list<unsigned int> GetSystemPath(unsigned int fromSystemID, unsigned int toSystemID, int type)
{
    std::list<unsigned int> path;
    SystemPathTable* table = GetSystemPathTable(type);
    if (table != nullptr)
    {
        SystemPathTable::iterator outer = table->find(fromSystemID);
        if (outer != table->end())
        {
            SystemPathsFrom::iterator inner = outer->second.find(toSystemID);
            if (inner != outer->second.end())
            {
                path = inner->second;
            }
        }
    }
    return path;
}

// Retail: 0x06f2a190
int GetConnectionPosition(unsigned int systemID, unsigned int objectID, Vector* outPosition)
{
    pub::System::ConnectionEnumerator enumerator;
    ResetConnectionEnumerator(enumerator);
    if (pub::System::EnumerateConnections(systemID, enumerator, CONN_TYPE_ALL) != 0)
        return PUB_RESULT_NOT_FOUND;

    for (int index = 0; index < (int)enumerator.Count; ++index)
    {
        if (enumerator.ObjectID[index] == objectID)
        {
            *outPosition = enumerator.Pos[index];
            return 0;
        }
    }
    return PUB_RESULT_NOT_FOUND;
}

// Retail: 0x06f2a240
int GetConnectionGotoSystem(unsigned int systemID, unsigned int objectID, unsigned int* outGotoSystemID)
{
    pub::System::ConnectionEnumerator enumerator;
    ResetConnectionEnumerator(enumerator);
    if (pub::System::EnumerateConnections(systemID, enumerator, CONN_TYPE_ALL) != 0)
        return PUB_RESULT_NOT_FOUND;

    for (int index = 0; index < (int)enumerator.Count; ++index)
    {
        if (enumerator.ObjectID[index] == objectID)
        {
            *outGotoSystemID = enumerator.GotoSystemID[index];
            return 0;
        }
    }
    return PUB_RESULT_NOT_FOUND;
}

// The first path between two systems counts, and the first section of a system.
// Retail: 0x06f29320
void __cdecl LoadSystemPathSection(INIReader* reader, SystemPathTable* table)
{
    unsigned int toSystemID = 0;
    unsigned int fromSystemID = 0;
    unsigned int pathSystemID = 0;      // a name that is not found repeats the system before it
    std::list<unsigned int> path;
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
    g_SystemPathsAll.clear();
    g_SystemPathsGate.clear();
    g_SystemPathsHole.clear();

    INIReader allReader;
    OpenContentDataINI("Universe\\systems_shortest_path.ini", &allReader);
    while (allReader.ReadHeader())
    {
        if (allReader.IsHeader("SystemConnections"))
            LoadSystemPathSection(&allReader, &g_SystemPathsAll);
    }
    allReader.Close();

    INIReader gateReader;
    OpenContentDataINI("Universe\\shortest_legal_path.ini", &gateReader);
    while (gateReader.ReadHeader())
    {
        if (gateReader.IsHeader("SystemConnections"))
            LoadSystemPathSection(&gateReader, &g_SystemPathsGate);
    }
    gateReader.Close();

    INIReader holeReader;
    OpenContentDataINI("Universe\\shortest_illegal_path.ini", &holeReader);
    while (holeReader.ReadHeader())
    {
        if (holeReader.IsHeader("SystemConnections"))
            LoadSystemPathSection(&holeReader, &g_SystemPathsHole);
    }
    holeReader.Close();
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
void __cdecl CollectOpenConnectionSystems(unsigned int systemID, std::list<unsigned int>* out,
                                          ConnectionType type)
{
    pub::System::ConnectionEnumerator enumerator;
    ResetConnectionEnumerator(enumerator);
    if (pub::System::EnumerateConnections(systemID, enumerator, type) != 0)
        return;
    for (int index = 0; index < (int)enumerator.Count; ++index)
    {
        unsigned int const gotoSystemID = enumerator.GotoSystemID[index];
        if (!IsContentGateLocked(&ANY_PLAYER_ID, &enumerator.ObjectID[index]))
            out->push_back(gotoSystemID);
    }
}

// Of paths with the same length the first one wins.
// Retail: 0x06f2a2e0
int __cdecl CopyShortestPath(std::list<std::list<unsigned int>>* paths, std::list<unsigned int>* out)
{
    int bestLength = -1;
    for (std::list<unsigned int> const& path : *paths)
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
    g_SystemPathsHole.clear();
    g_SystemPathsGate.clear();
    g_SystemPathsAll.clear();
    s_SystemPathTablesBuilt = true;

    std::map<unsigned int, CSystemInfo> const systems(g_SystemInfos);

    for (auto const& [systemID, system] : systems)
        BuildSystemPathsFrom(systemID, CONN_TYPE_ALL, &g_SystemPathsAll);
    for (auto const& [systemID, system] : systems)
        BuildSystemPathsFrom(systemID, CONN_TYPE_JUMP_GATE, &g_SystemPathsGate);
    for (auto const& [systemID, system] : systems)
        BuildSystemPathsFrom(systemID, CONN_TYPE_JUMP_HOLE, &g_SystemPathsHole);

    if (write)
        WriteSystemPathTables();
}

// The files are written to ..\data\Universe below the working directory.
// Retail: 0x06f2bf30
void __cdecl WriteSystemPathTables()
{
    std::map<unsigned int, FixedString<0x10>> names;
    INIReader reader;
    OpenContentDataINI("Universe\\universe.ini", &reader);
    unsigned int systemID = 0;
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
            names.insert(std::map<unsigned int, FixedString<0x10>>::value_type(systemID, nickname));
        }
    }
    reader.Close();

    FILE* allFile = fopen("..\\data\\Universe\\systems_shortest_path.ini", "wt");
    bool const allFileOpened = allFile != nullptr;
    if (allFile != nullptr)
    {
        WriteSystemPathFile(allFile, true, g_SystemPathsAll, names);
        fclose(allFile);
    }

    // The gate file has the systems of the paths only when the first file could be opened.
    FILE* gateFile = fopen("..\\data\\Universe\\shortest_legal_path.ini", "wt");
    if (gateFile != nullptr)
    {
        WriteSystemPathFile(gateFile, allFileOpened, g_SystemPathsGate, names);
        fclose(gateFile);
    }

    FILE* holeFile = fopen("..\\data\\Universe\\shortest_illegal_path.ini", "wt");
    if (holeFile != nullptr)
    {
        WriteSystemPathFile(holeFile, true, g_SystemPathsHole, names);
        fclose(holeFile);
    }
}
