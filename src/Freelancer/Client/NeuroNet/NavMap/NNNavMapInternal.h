// What the files NNNavMap*.cpp share.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#pragma once

#include "Common/Universe.h"

class CNNNavMap;
struct IRPDraw;
struct IRPIndexBuffer;
struct IRPVertexBuffer;

enum NavMapBuffer : int
{
    NAV_MAP_BUFFER_TERRAIN = 0,
    NAV_MAP_BUFFER_SHADE = 1,
    NAV_MAP_BUFFER_TRADE_LANE = 2,
    NAV_MAP_BUFFERS = 3
};

extern IRPVertexBuffer* g_NavMapVertexBuffer;
extern IRPIndexBuffer* g_NavMapIndexBuffer;
extern IRPDraw* g_NavMapDraw;
extern void* g_NavMapBufferHandles[NAV_MAP_BUFFERS];

float const NAV_MAP_COLOR_BYTE_SCALE = 255.0f;
// The depth of the zone shading, terrain, trade lanes and group markers.
float const NAV_MAP_ZONE_DEPTH = -0.5499999523162842f;
// The depth of the map in front of the camera, for the point under the cursor.
double const NAV_MAP_PLANE_DEPTH = -0.55;
float const NAV_MAP_RAD_TO_DEG = 57.2957763671875f;

// The position of the first object of the system that docks with the base; false without one.
bool NavMapFindDockingObject(Universe::ISystem const& system, unsigned baseID, Vector* outPos);

// Places the map drawing at this depth.
void BindMapModelview(CNNNavMap const* map, float depth);

// Binds the modelview and sets the render state for blended lines.
void BeginMapLines(CNNNavMap const* map, float depth);

// The offset from the line to the edge of its band, at a right angle in x and y. Zero for a line
// without a length.
Vector NavMapBandSide(Vector const& from, Vector const& to, float width);

// A band of the given width whose colour fades from the line to its edges.
void NavMapDrawBand(Vector const& from, Vector const& to, ColorRGBA8 const& centerColour,
                    ColorRGBA8 const& edgeColour, float width);
