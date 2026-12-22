// The state graphs of the AI, from state_graph.db.
//
// See docs/re/common.md (StateGraph).
//
// Retail: Common.dll, pub::StateGraph.

#pragma once

#include "Exports.h"

// How likely the AI changes from one behavior (row) to another (column).
enum
{
    STATE_GRAPH_BEHAVIORS = 0x15,
    STATE_GRAPH_NAME_CHARS = 0x40
};

// No state graph, also the result of a search that finds nothing.
constexpr int NO_STATE_GRAPH_ID = -1;

struct IStateGraph
{
    int ID;
    int Type;
    char Name[STATE_GRAPH_NAME_CHARS];
    float Weights[STATE_GRAPH_BEHAVIORS][STATE_GRAPH_BEHAVIORS];
};

namespace pub
{
    namespace StateGraph
    {
        enum Type
        {
            LEADER = 0,
            ESCORT = 1
        };

        void __cdecl LoadFromFile(char const* path);
        void __cdecl Free();
        COMMON_API void __cdecl RefreshStateGraph();  // retail: refresh_state_graph
        // retail: get_state_graph
        COMMON_API int __cdecl GetStateGraph(char const* name, Type graphType);
        // retail: get_state_graph
        COMMON_API int __cdecl GetStateGraph(int graphID, Type graphType);
        // retail: get_state_graph_internal
        COMMON_API IStateGraph const* __cdecl GetStateGraphInternal(int graphID);
    }
}
