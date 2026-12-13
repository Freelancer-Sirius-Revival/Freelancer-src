// pub::StateGraph: loads the AI state graphs from AI\state_graph.db and looks them up by name
// or id.
//
// A state graph is a table of weights between the behaviors, tagged as an escort or a leader
// graph. The IStateGraph record is declared in Common/PubStateGraph.h; DataConfig::Startup
// loads the file.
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
    const char STATE_GRAPH_SOURCE[] = "E:\\FL\\Scratch\\Source\\Common\\Ai\\pubStateGraph.cpp";

    int s_StateGraphCount = 0;
    IStateGraph* s_StateGraphs = nullptr;

    // At module teardown the array is released and the pointer cleared; the count is left.
    // The original registers that step through atexit; a file-static object with this
    // destructor does the same.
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
    // The count is left as it was.
    if (s_StateGraphs != nullptr)
    {
        ::operator delete(s_StateGraphs);
        s_StateGraphs = nullptr;
    }
}

// The file must supply one row and column per registered behavior, in behavior ID order.
// Retail: 0x062df5d0
void __cdecl pub::StateGraph::LoadFromFile(char const* path)
{
    FILE* file = fopen(path, "r");
    if (file == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", STATE_GRAPH_SOURCE, 0x7d,
              "pub::StateGraph: unable to load state graph definitions");
        return;
    }

    int graphCount = 0;
    int behaviorCount = 0;
    fscanf(file, "%*s%d", &graphCount);
    fscanf(file, "%*s%d", &behaviorCount);
    if (behaviorCount != STATE_GRAPH_BEHAVIORS)
    {
        // The FILE leaks here, as in the original.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", STATE_GRAPH_SOURCE, 0x8d,
              "pub::StateGraph: state graph definitions don't sync with current behavior list, need to re-save state_graph.ini");
        return;
    }

    // The size is a 32-bit product. The previous array is not freed here (RefreshStateGraph
    // frees it first; DataConfig::Startup does not). Allocation failure answers null, as VC6
    // operator new does. Only Weights and ID are initialised; Type and Name are left as
    // allocated.
    s_StateGraphCount = graphCount;
    unsigned const bytes = (unsigned)graphCount * (unsigned)sizeof(IStateGraph);
    s_StateGraphs = static_cast<IStateGraph*>(::operator new(bytes, std::nothrow));
    if (s_StateGraphs != nullptr)
    {
        int initIndex = 0;
        for (; initIndex < graphCount; ++initIndex)
        {
            memset(s_StateGraphs[initIndex].Weights, 0, sizeof(s_StateGraphs[initIndex].Weights));
            s_StateGraphs[initIndex].ID = -1;
        }
    }
    else if (graphCount > 0)
    {
        // Deviation: retail goes on and writes through the null array; the decomp stops reading
        // and drops the count, so the lookups (which, like retail, do not test the pointer)
        // find nothing.
        s_StateGraphCount = 0;
        fclose(file);
        return;
    }

    int graphIndex = 0;
    for (; graphIndex < graphCount; ++graphIndex)
    {
        IStateGraph& graph = s_StateGraphs[graphIndex];

        // Deviation: retail scans the name straight into Name and the type into a 0x100-byte
        // stack buffer with an unbounded "%s", so a longer token overruns. The decomp bounds both
        // and truncates the name to the field; identical for names up to 0x3f characters.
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
int __cdecl pub::StateGraph::GetStateGraph(char const* name, Type graphType)
{
    // No pointer test. The first match answers its id.
    int index = 0;
    for (; index < s_StateGraphCount; ++index)
    {
        if (CallDacomStricmp(s_StateGraphs[index].Name, name) != 0)
            continue;
        if (s_StateGraphs[index].Type != graphType)
            continue;
        return s_StateGraphs[index].ID;
    }
    return -1;
}

// Retail: 0x062df4c0
int __cdecl pub::StateGraph::GetStateGraph(int graphID, Type graphType)
{
    // As above with the name of record graphID. Count <= 0 answers -1 before the record is
    // touched. As in the original, graphID is not range-checked, so an id outside [0, count)
    // reads past the array.
    if (s_StateGraphCount <= 0)
        return -1;

    char const* name = s_StateGraphs[graphID].Name;
    int index = 0;
    for (; index < s_StateGraphCount; ++index)
    {
        if (CallDacomStricmp(s_StateGraphs[index].Name, name) != 0)
            continue;
        if (s_StateGraphs[index].Type != graphType)
            continue;
        return s_StateGraphs[index].ID;
    }
    return -1;
}

// Retail: 0x062df540
IStateGraph const* __cdecl pub::StateGraph::GetStateGraphInternal(int graphID)
{
    // No pointer test.
    int index = 0;
    for (; index < s_StateGraphCount; ++index)
    {
        if (s_StateGraphs[index].ID == graphID)
            return &s_StateGraphs[index];
    }
    return nullptr;
}
