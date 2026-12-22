// Private to NNNavMapDraw.cpp and NNNavMapZones.cpp: the constants and the drawing helpers
// both parts of the nav map's drawing use. NNNavMap.cpp takes the buffer names.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#pragma once

class CNNNavMap;
struct IRPDraw;
struct IRPIndexBuffer;
struct IRPVertexBuffer;

// The vertex buffers of g_NavMapBufferHandles (NNNavMap.cpp).
enum NavMapBuffer : int
{
    NAV_MAP_BUFFER_TERRAIN = 0,    // DrawTerrainPatches
    NAV_MAP_BUFFER_SHADE = 1,      // DrawZoneShading
    NAV_MAP_BUFFER_TRADE_LANE = 2, // DrawTradeLanes
    NAV_MAP_BUFFERS = 3
};

// The pipeline interfaces and the buffer handles (NNNavMap.cpp).
extern IRPVertexBuffer* g_NavMapVertexBuffer;
extern IRPIndexBuffer* g_NavMapIndexBuffer;
extern IRPDraw* g_NavMapDraw;
extern void* g_NavMapBufferHandles[NAV_MAP_BUFFERS];

float const NAV_MAP_COLOR_BYTE_SCALE = 255.0f;
// The depth of the zone shading, terrain, trade lanes and group markers (one ulp above
// -0.55f).
float const NAV_MAP_ZONE_DEPTH = -0.5499999523162842f;

// The modelview every map drawer binds (DrawJumpLinks and the others): m_MapRotation
// with the offset (0, 0, depth), pushed through TransformPoint of the zero
// vector, bound with Win3DBindModelview.
void BindMapModelview(CNNNavMap const* map, float depth);

// BindMapModelview, then lighting, depth test, culling and texturing off, blending on at
// SRCALPHA / INVSRCALPHA.
void BeginMapLines(CNNNavMap const* map, float depth);

// The offset from the line from -> to to the edge of its band, width long, at a right angle to
// the line in x / y. Zero for a line without a length.
Vector NavMapBandSide(Vector const& from, Vector const& to, float width);

// A band of two triangle pairs either side of from -> to, centerColour on the line, edgeColour
// at the edges (into the caller's triangle list).
void NavMapDrawBand(Vector const& from, Vector const& to, ColorRGBA8 const& centerColour,
                    ColorRGBA8 const& edgeColour, float width);
