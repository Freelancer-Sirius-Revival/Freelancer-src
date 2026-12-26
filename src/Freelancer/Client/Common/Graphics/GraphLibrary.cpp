// The curves of the [IGraph] sections.
//
// Retail: freelancer.exe, Client\cmn\GraphLibrary.cpp.

#include "GraphLibrary.h"

#include "Common/INIReader.h"
#include "DACOM/DACOM.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <list>
#include <utility>
#include <stdlib.h>
#include <string.h>

namespace
{
    const float GRAPH_CLAMP_MARGIN = 0.001f;

    // Per curve.
    const size_t GRAPH_MAX_POINTS = 0x400;

    std::list<CGraph> s_GraphLibrary;

    // The keys before and after x; the same key twice outside the keys.
    void FindBracketingKeys(const std::vector<GraphPoint>& keys, double x, size_t& outLow, size_t& outHigh)
    {
        size_t low = 0;
        size_t high = keys.size() - 1;
        if (x <= keys[low].x)
        {
            high = low;
        }
        else if (x >= keys[high].x)
        {
            low = high;
        }
        else
        {
            while (high - low > 1)
            {
                const size_t middle = (low + high) / 2;
                if (x >= keys[middle].x)
                    low = middle;
                else
                    high = middle;
            }
        }
        outLow = low;
        outHigh = high;
    }

    // False for an unknown name.
    bool ParseGraphElemType(const char* name, GraphElemType& outType)
    {
        if (_stricmp(name, "FLOAT") == 0)
            outType = GRAPH_ELEM_FLOAT;
        else if (_stricmp(name, "COLOR") == 0)
            outType = GRAPH_ELEM_COLOR;
        else if (_stricmp(name, "INTEGER") == 0)
            outType = GRAPH_ELEM_INTEGER;
        else
            return false;
        return true;
    }

    // Read the "point" lines up to the end of the section; those after GRAPH_MAX_POINTS are
    // ignored.
    std::vector<GraphPoint> ReadGraphPoints(INIReader& reader, GraphElemType type)
    {
        std::vector<GraphPoint> points;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("point"))
            {
                MessageBoxA(nullptr, reader.GetLinePtr(),
                            "Error: unknown IGraph parameter", MB_OK);
                continue;
            }
            if (points.size() >= GRAPH_MAX_POINTS)
                continue;

            GraphPoint point;
            point.x = reader.GetValueFloat(0);
            if (type == GRAPH_ELEM_FLOAT)
                point.Value = reader.GetValueFloat(1);
            else
                point.Bits = (unsigned)((int)reader.GetValueFloat(1));
            points.push_back(point);
        }
        return points;
    }

    const CGraph* FindGraph(const char* name)
    {
        for (const CGraph& graph : s_GraphLibrary)
        {
            if (_stricmp(graph.GetName(), name) == 0)
                return &graph;
        }
        return nullptr;
    }
} // namespace

// Retail: 0x00419460
double GraphRange::Wrap(float t) const
{
    if (Clamp != GRAPH_RANGE_WRAP)
        return std::min<float>(std::max<float>(t, Min), Max - GRAPH_CLAMP_MARGIN);

    const float span = Max - Min;
    const float frac = (t - Min) / span;
    return (frac - std::floor(frac)) * span;
}

// Retail: 0x004194e0
double GraphRange::Normalize(float t) const
{
    return (t - Min) / (Max - Min);
}

CGraph::CGraph(const char* name, std::vector<GraphPoint> keys)
    : m_Name(name), m_Keys(std::move(keys)), m_Range{GRAPH_RANGE_WRAP, 0.0f, 0.0f}
{
    if (m_Keys.empty())
        return;

    m_Range.Min = m_Keys[0].x;
    m_Range.Max = m_Keys[0].x;
    for (const GraphPoint& key : m_Keys)
    {
        m_Range.Min = std::min<float>(m_Range.Min, key.x);
        m_Range.Max = std::max<float>(m_Range.Max, key.x);
    }
}

CGraph::Span CGraph::Locate(float t, const GraphRange* range) const
{
    double x;
    if (range != nullptr)
    {
        const float wrapped = (float)range->Wrap(t);
        x = range->Normalize(wrapped) * (m_Range.Max - m_Range.Min) + m_Range.Min;
    }
    else
    {
        x = m_Range.Wrap(t);
    }

    size_t low;
    size_t high;
    FindBracketingKeys(m_Keys, x, low, high);

    const float width = m_Keys[high].x - m_Keys[low].x;
    const double lowWeight = width > 0.0f ? (m_Keys[high].x - x) / width : 1.0;
    return {m_Keys[low], m_Keys[high], lowWeight};
}

// Retail: 0x004192f0
double CGraph::Evaluate(float t, const GraphRange* range) const
{
    if (m_Keys.empty())
        return 0.0;

    const Span span = Locate(t, range);
    return (1.0 - span.LowWeight) * span.High.Value + span.LowWeight * span.Low.Value;
}

// Retail: 0x00419500
unsigned CGraph::EvaluateColor(float t, const GraphRange* range) const
{
    if (m_Keys.empty())
        return 0;

    const Span span = Locate(t, range);
    unsigned packed = 0;
    for (int shift = 0; shift < 32; shift += 8)
    {
        const unsigned low = (span.Low.Bits >> shift) & 0xff;
        const unsigned high = (span.High.Bits >> shift) & 0xff;
        const int channel = (int)(high * (1.0 - span.LowWeight) + low * span.LowWeight);
        packed |= ((unsigned)channel & 0xff) << shift;
    }
    return packed;
}

// Retail: 0x00419760
const CGraph* GraphLibraryFind(const char* name)
{
    const CGraph* const graph = FindGraph(name);
    if (graph == nullptr)
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: GraphLib - failed to find '%s'\n", __FILE__, __LINE__, name);
    return graph;
}

// Retail: 0x004197e0
int GraphLibraryLoad(const char* path)
{
    int created = 0;
    INIReader reader;
    if (!reader.Open(path, false))
    {
        MessageBoxA(nullptr, path, "Error: unable to open IGraph file", MB_OK);
        return created;
    }
    reader.WarnUnknownNames();

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("IGraph"))
            continue;

        std::string name;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                const char* const value = reader.GetValueString();
                name = value != nullptr ? value : "";
                continue;
            }

            if (!reader.IsValue("type"))
                continue;

            // All lines after "type" are points, so "nickname" must come before it.
            GraphElemType type;
            if (!ParseGraphElemType(reader.GetValueString(), type))
            {
                MessageBoxA(nullptr, reader.GetValueString(), "Error: invalid IGraph::ElemType",
                            MB_OK);
                continue;
            }

            std::vector<GraphPoint> points = ReadGraphPoints(reader, type);
            if (FindGraph(name.c_str()) != nullptr)
            {
                MessageBoxA(nullptr, name.c_str(), "Error: unable to create IGraph object (duplicate?)", MB_OK);
                continue;
            }
            s_GraphLibrary.emplace_back(name.c_str(), std::move(points));
            ++created;
        }
    }

    return created;
}

// Retail: 0x00419e50
void GraphLibraryShutdown()
{
    s_GraphLibrary.clear();
}
