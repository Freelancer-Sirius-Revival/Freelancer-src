// The helpers Win3DDrawAll calls around its draw loop (Win3D.cpp).
//
// Retail: freelancer.exe, Win3D draw helpers.

#pragma once

#include "Common/Fuse.h" // std::vector<unsigned short>, which Common.dll exports

#include <vector>

class Vector;
struct IRPVertexBuffer;
struct IRPIndexBuffer;
struct IRPDraw;

// One vertex of the immediate batchers: position and diffuse (D3DFVF_XYZ | D3DFVF_DIFFUSE).
struct ImmedVertex
{
    float x;
    float y;
    float z;
    unsigned long Color;
};

// The immediate line batchers g_ImmedBatchA (the wire controls' lines, drawn through the
// Win3D camera's perspective) and g_ImmedBatchB (the HUD's 2D lines, drawn through the
// camera's ortho box). Both start dirty.
struct ImmedBatcher
{
private:
    IRPVertexBuffer* m_VB = nullptr;
    IRPIndexBuffer* m_IB = nullptr;
    IRPDraw* m_Draw = nullptr;
    std::vector<ImmedVertex> m_Vertices;
    std::vector<unsigned short> m_Indices;
    bool m_Dirty = true;   // set by every flush; Win3DImmedBatchReset empties the lists on it
    bool m_Ortho = false;  // flush through the ortho box instead of the perspective

public:
    bool IsDirty() const { return m_Dirty; }
    void SetOrtho(bool value) { m_Ortho = value; }
    // m_Dirty cleared, both lists emptied.
    void Rewind();

    // One thick line a -> b: both batchers are flushed and rewound first when 12 more indices
    // or 8 more vertices would not fit, then eight vertices (a and b in color, each also pushed
    // width to either side along the perpendicular in edgeColor) and twelve indices.
    void AddLine(Vector const* a, Vector const* b, unsigned long color, unsigned long edgeColor,
                 float width);

    // m_Dirty raised, then the queued lines drawn through the Win3D
    // camera (or its ortho box when m_Ortho is set).
    void Flush();
    // Both lists emptied and the missing pipeline interfaces queried.
    void Create();
    // Both lists emptied and the interfaces released.
    void Destroy();
};

extern ImmedBatcher g_ImmedBatchA;
extern ImmedBatcher g_ImmedBatchB;

// Create both batchers, then B's SetOrtho(true).
void Win3DImmedBatchCreateAll();
void Win3DImmedBatchDestroyAll();

// Reset both immediate batchers whose m_Dirty is set.
void Win3DImmedBatchReset();

// Flush A, then B.
void Win3DImmedBatchFlushAll();

// ImmedBatcher::AddLine on B.
void Win3DImmedDrawLine(Vector const* a, Vector const* b, unsigned long color,
                        unsigned long edgeColor, float width);

// 2D overlay prep and the font-atlas screen-quad flush.
void UIOverlayPrepPipeline();

// Before an overlay draw: flush and reset the immediate batchers,
// flush the montage buttons (NNMontageFlushButtons), make sure ButtonMontage.ini is loaded
// (ButtonMontageEnsure), then the UI overlay prep.
void Win3DFlushBeforeOverlayDraw();
