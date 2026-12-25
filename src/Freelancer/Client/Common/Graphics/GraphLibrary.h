// Named curves from the [IGraph] sections of the igraph= files of freelancer.ini, for lights and
// effects.
//
// Retail: freelancer.exe, Client\cmn\GraphLibrary.cpp.

#pragma once

#include <string>
#include <vector>

// The range of a parameter. A caller passes one to Evaluate to map its own range onto the X range
// of the curve.
static unsigned char const GRAPH_RANGE_WRAP = 0;
static unsigned char const GRAPH_RANGE_CLAMP = 1;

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

struct GraphDesc
{
    int ElemType;
    unsigned Count;
    GraphPoint* Data;
};

enum GraphElemType
{
    GRAPH_ELEM_INTEGER = 1,
    GRAPH_ELEM_FLOAT = 2,
    GRAPH_ELEM_COLOR = 3,
};

class IGraph
{
public:
    virtual char const* GetName() const = 0;
    virtual int GetElemType() const = 0;
    virtual unsigned GetCount() const = 0;
    virtual GraphRange* GetRange() = 0;
    virtual GraphDesc* GetDesc(GraphDesc* out) = 0;
    virtual void SetData(GraphDesc const* desc) = 0;
    // Without a range, t is an X value of the curve. A curve without keys gives 0.
    virtual double Evaluate(float t, GraphRange const* range) = 0;
    virtual unsigned EvaluateColor(float t, GraphRange const* range) = 0;
    virtual int AddRef() = 0;
    virtual int Release() = 0;
};

class CGraphData : public IGraph
{
public:
    // SetData sets m_ElemType.
    CGraphData();
    CGraphData(CGraphData const&) = delete;
    CGraphData& operator=(CGraphData const&) = delete;

    char const* GetName() const override;
    int GetElemType() const override;
    unsigned GetCount() const override;
    GraphRange* GetRange() override;
    GraphDesc* GetDesc(GraphDesc* out) override;
    void SetData(GraphDesc const* desc) override;
    double Evaluate(float t, GraphRange const* caller) override;
    unsigned EvaluateColor(float t, GraphRange const* caller) override;
    int AddRef() override;
    int Release() override;

    // Set the name and take the library's reference. False when the curve has references or keys
    // already.
    bool SetName(char const* newName);

private:
    std::string m_Name;
    int m_ElemType;
    std::vector<GraphPoint> m_Keys;
    GraphRange m_Range;    // the X range of the keys, always GRAPH_RANGE_WRAP
    int m_RefCount;
};

// Returns a reference, or null with a warning. Upper and lower case are the same.
IGraph* GraphLibraryFind(char const* name);
// Returns the number of new curves.
int GraphLibraryLoad(char const* path);
void GraphLibraryShutdown();
