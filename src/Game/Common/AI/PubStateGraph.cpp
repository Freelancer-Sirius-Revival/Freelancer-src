// Loads the state graphs of the AI from AI\state_graph.db.
//
// Declared in PubStateGraph.h.
//
// Retail: Common.dll, Common\Ai\pubStateGraph.cpp.

#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"

#include "Common/CmnMisc.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdio>
#include <cstring>
#include <new>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Types and helpers local to this file.
namespace
{
    int s_StateGraphCount = 0;
    IStateGraph* s_StateGraphs = nullptr;

    struct StateGraphStorageTeardown
    {
        ~StateGraphStorageTeardown()
        {
            if (s_StateGraphs != nullptr)
            {
                ::operator delete(s_StateGraphs);
                s_StateGraphs = nullptr;
            }
        }
    };
    StateGraphStorageTeardown s_StateGraphStorageTeardown;
} // namespace

// Retail: 0x062df7a0
void __cdecl pub::StateGraph::Free()
{
    if (s_StateGraphs != nullptr)
    {
        ::operator delete(s_StateGraphs);
        s_StateGraphs = nullptr;
    }
    s_StateGraphCount = 0;
}

// The file has one row and one column for each behavior, in the order of their numbers.
// Retail: 0x062df5d0
void __cdecl pub::StateGraph::LoadFromFile(const char* path)
{
    FILE* file = fopen(path, "r");
    if (file == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "pub::StateGraph: unable to load state graph definitions");
        return;
    }

    int graphCount = 0;
    int behaviorCount = 0;
    fscanf(file, "%*s%d", &graphCount);
    fscanf(file, "%*s%d", &behaviorCount);
    if (behaviorCount != STATE_GRAPH_BEHAVIORS)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "pub::StateGraph: state graph definitions don't sync with current behavior list, need to re-save state_graph.ini");
        fclose(file);
        return;
    }

    // An array from an earlier call is not freed here.
    s_StateGraphCount = graphCount;
    const unsigned bytes = (unsigned)graphCount * (unsigned)sizeof(IStateGraph);
    s_StateGraphs = static_cast<IStateGraph*>(::operator new(bytes, std::nothrow));
    if (s_StateGraphs != nullptr)
    {
        int initIndex = 0;
        for (; initIndex < graphCount; ++initIndex)
        {
            memset(s_StateGraphs[initIndex].Weights, 0, sizeof(s_StateGraphs[initIndex].Weights));
            s_StateGraphs[initIndex].ID = NO_STATE_GRAPH_ID;
        }
    }
    else if (graphCount > 0)
    {
        s_StateGraphCount = 0;
        fclose(file);
        return;
    }

    int graphIndex = 0;
    for (; graphIndex < graphCount; ++graphIndex)
    {
        IStateGraph& graph = s_StateGraphs[graphIndex];

        // A longer name is cut off.
        char nameBuf[0x100];
        char typeBuf[0x100];
        nameBuf[0] = '\0';
        typeBuf[0] = '\0';
        fscanf(file, "%255s", nameBuf);
        fscanf(file, "%255s", typeBuf);
        strncpy(graph.Name, nameBuf, STATE_GRAPH_NAME_CHARS - 1);
        graph.Name[STATE_GRAPH_NAME_CHARS - 1] = '\0';

        graph.Type = (strstr(typeBuf, "ESCORT") != nullptr) ? ESCORT : LEADER;

        int row = 0;
        for (; row < STATE_GRAPH_BEHAVIORS; ++row)
        {
            int col = 0;
            for (; col < STATE_GRAPH_BEHAVIORS; ++col)
                fscanf(file, "%f", &graph.Weights[row][col]);
        }

        graph.ID = graphIndex;
    }

    fclose(file);
}

// Retail: 0x062df580
void __cdecl pub::StateGraph::RefreshStateGraph()
{
    char path[MAX_PATH];
    Free();
    GetFileSysPath(path, "AI\\state_graph.db", nullptr);
    LoadFromFile(path);
}

// Retail: 0x062df450
int __cdecl pub::StateGraph::GetStateGraph(const char* name, Type graphType)
{
    int index = 0;
    for (; index < s_StateGraphCount; ++index)
    {
        if (CallDacomStricmp(s_StateGraphs[index].Name, name) != 0)
            continue;
        if (s_StateGraphs[index].Type != graphType)
            continue;
        return s_StateGraphs[index].ID;
    }
    return NO_STATE_GRAPH_ID;
}

// Retail: 0x062df4c0
int __cdecl pub::StateGraph::GetStateGraph(int graphID, Type graphType)
{
    // Finds the graph with the name of graphID and the type graphType.
    if (graphID < 0 || graphID >= s_StateGraphCount)
        return NO_STATE_GRAPH_ID;

    const char* name = s_StateGraphs[graphID].Name;
    int index = 0;
    for (; index < s_StateGraphCount; ++index)
    {
        if (CallDacomStricmp(s_StateGraphs[index].Name, name) != 0)
            continue;
        if (s_StateGraphs[index].Type != graphType)
            continue;
        return s_StateGraphs[index].ID;
    }
    return NO_STATE_GRAPH_ID;
}

// Retail: 0x062df540
const IStateGraph* __cdecl pub::StateGraph::GetStateGraphInternal(int graphID)
{
    int index = 0;
    for (; index < s_StateGraphCount; ++index)
    {
        if (s_StateGraphs[index].ID == graphID)
            return &s_StateGraphs[index];
    }
    return nullptr;
}
