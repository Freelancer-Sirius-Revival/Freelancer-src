// Lines of the interface, collected and drawn together, and the drawing of texts.
//
// Retail: freelancer.exe, Win3D draw helpers.

#pragma once

#include "Common/Fuse.h" // std::vector<unsigned short>, which Common.dll exports

#include <vector>

class Vector;
struct IRPVertexBuffer;
struct IRPIndexBuffer;
struct IRPDraw;

// D3DFVF_XYZ | D3DFVF_DIFFUSE.
struct ImmedVertex
{
    float x;
    float y;
    float z;
    unsigned long Color;
};

// A list of lines: A for the wire controls, drawn with the perspective of the camera, B for the HUD
// in 2D.
struct ImmedBatcher
{
private:
    IRPVertexBuffer* m_VB = nullptr;
    IRPIndexBuffer* m_IB = nullptr;
    IRPDraw* m_Draw = nullptr;
    std::vector<ImmedVertex> m_Vertices;
    std::vector<unsigned short> m_Indices;
    bool m_Dirty = true;   // drawn; the next reset empties the lists
    bool m_Ortho = false;  // drawn in 2D

public:
    bool IsDirty() const { return m_Dirty; }
    void SetOrtho(bool value) { m_Ortho = value; }
    // Empties the lists.
    void Rewind();

    // A line from a to b in color that fades to edgeColor at the distance width on both sides.
    // Draws both lists first when this one is full.
    void AddLine(const Vector* a, const Vector* b, unsigned long color, unsigned long edgeColor,
                 float width);

    // Draws the lines. The lists stay filled until the reset.
    void Flush();
    void Create();
    void Destroy();
};

extern ImmedBatcher g_ImmedBatchA;
extern ImmedBatcher g_ImmedBatchB;

void Win3DImmedBatchCreateAll();
void Win3DImmedBatchDestroyAll();

// Empties the lists that were drawn.
void Win3DImmedBatchReset();

void Win3DImmedBatchFlushAll();

// A line of the HUD.
void Win3DImmedDrawLine(const Vector* a, const Vector* b, unsigned long color,
                        unsigned long edgeColor, float width);

// Draws the collected texts.
void UIOverlayPrepPipeline();

// Draws everything that was collected so far, so that the overlay comes on top.
void Win3DFlushBeforeOverlayDraw();
