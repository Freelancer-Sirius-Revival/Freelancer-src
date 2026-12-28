// Loads the state graphs of the AI from AI\state_graph.db.
//
// Declared in PubStateGraph.h.
//
// Retail: Common.dll, Common\Ai\pubStateGraph.cpp.

#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"

#include "Common/CmnMisc.h"
#include "DACOM/CallDacomStricmp.h"
#include "Decomp/TextBuffer.h"
#include "DACOM/DACOM.h"

#include <cstdio>
#include <cstring>
#include <vector>

// Types and helpers local to this file.
namespace
{
    // Indexed by the ID.
    std::vector<IStateGraph> s_StateGraphs;

    // NO_STATE_GRAPH_ID for none.
    int FindStateGraph(char const* name, pub::StateGraph::Type graphType)
    {
        for (IStateGraph const& graph : s_StateGraphs)
        {
            if (CallDacomStricmp(graph.Name, name) == 0 && graph.Type == graphType)
                return graph.ID;
        }
        return NO_STATE_GRAPH_ID;
    }
} // namespace

// Retail: 0x062df7a0
void __cdecl pub::StateGraph::Free()
{
    s_StateGraphs.clear();
}

// The file has one row and one column for each behavior, in the order of their numbers. The number of
// graphs at its start can be too large.
// Retail: 0x062df5d0
void __cdecl pub::StateGraph::LoadFromFile(char const* path)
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
    if (fscanf(file, "%*s%d%*s%d", &graphCount, &behaviorCount) != 2 ||
        behaviorCount != STATE_GRAPH_BEHAVIORS)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "pub::StateGraph: state graph definitions don't sync with current behavior list, need to re-save state_graph.ini");
        fclose(file);
        return;
    }

    s_StateGraphs.clear();
    for (int graphIndex = 0; graphIndex < graphCount; ++graphIndex)
    {
        // A longer name is cut off.
        char name[0x100];
        char type[0x100];
        if (fscanf(file, "%255s%255s", name, type) != 2)
            break;

        IStateGraph graph{};
        graph.ID = graphIndex;
        graph.Type = (strstr(type, "ESCORT") != nullptr) ? ESCORT : LEADER;
        CopyToBuffer(graph.Name, name);
        for (float (&row)[STATE_GRAPH_BEHAVIORS] : graph.Weights)
        {
            for (float& weight : row)
                fscanf(file, "%f", &weight);
        }
        s_StateGraphs.push_back(graph);
    }

    fclose(file);
}

// Frees the graphs that ships already use. They need a new SetStateGraph afterwards.
// Retail: 0x062df580
void __cdecl pub::StateGraph::RefreshStateGraph()
{
    char path[MAX_PATH];
    Free();
    GetFileSysPath(path, "AI\\state_graph.db", nullptr);
    LoadFromFile(path);
}

// Retail: 0x062df450
int __cdecl pub::StateGraph::GetStateGraph(char const* name, Type graphType)
{
    return FindStateGraph(name, graphType);
}

// Finds the graph with the name of graphID and the type graphType.
// Retail: 0x062df4c0
int __cdecl pub::StateGraph::GetStateGraph(int graphID, Type graphType)
{
    if (graphID < 0 || graphID >= (int)s_StateGraphs.size())
        return NO_STATE_GRAPH_ID;
    return FindStateGraph(s_StateGraphs[graphID].Name, graphType);
}

// Retail: 0x062df540
IStateGraph const* __cdecl pub::StateGraph::GetStateGraphInternal(int graphID)
{
    if (graphID < 0 || graphID >= (int)s_StateGraphs.size())
        return nullptr;
    return &s_StateGraphs[graphID];
}
