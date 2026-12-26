// Named curves from the [IGraph] sections of the igraph= files of freelancer.ini, for lights.
//
// Retail: freelancer.exe, Client\cmn\GraphLibrary.cpp.

#pragma once

#include <string>
#include <vector>

// The range of a parameter. A caller passes one to Evaluate to map its own range onto the X range
// of the curve.
static const unsigned char GRAPH_RANGE_WRAP = 0;
static const unsigned char GRAPH_RANGE_CLAMP = 1;

struct GraphRange
{
    unsigned char Clamp; // GRAPH_RANGE_CLAMP or GRAPH_RANGE_WRAP
    float Min;
    float Max;

    // Clamp gives Min..Max - 0.001. Wrap gives 0..Max - Min, that is without Min.
    double Wrap(float t) const;

    // To 0..1.
    double Normalize(float t) const;
};

// Value for GRAPH_ELEM_FLOAT, Bits for the others (colours as 0xAARRGGBB).
struct GraphPoint
{
    float x;
    union
    {
        float Value;
        unsigned Bits;
    };
};

// The type of the Y values of a curve.
enum GraphElemType
{
    GRAPH_ELEM_INTEGER = 1,
    GRAPH_ELEM_FLOAT = 2,
    GRAPH_ELEM_COLOR = 3,
};

class CGraph
{
public:
    // Takes the keys in the order of x.
    CGraph(const char* name, std::vector<GraphPoint> keys);

    const char* GetName() const { return m_Name.c_str(); }

    // Without a range, t is an X value of the curve. A curve without keys gives 0.
    double Evaluate(float t, const GraphRange* range) const;
    unsigned EvaluateColor(float t, const GraphRange* range) const;

private:
    // The keys around a position; the same key twice outside the keys.
    struct Span
    {
        const GraphPoint& Low;
        const GraphPoint& High;
        double LowWeight; // the share of Low, 0..1
    };

    Span Locate(float t, const GraphRange* range) const;

    std::string m_Name;
    std::vector<GraphPoint> m_Keys;
    GraphRange m_Range; // the X range of the keys, always GRAPH_RANGE_WRAP
};

// The library keeps the curve until GraphLibraryShutdown. Null with a warning for an unknown name.
// Upper and lower case are the same.
const CGraph* GraphLibraryFind(const char* name);

// Returns the number of new curves.
int GraphLibraryLoad(const char* path);

void GraphLibraryShutdown();
