// The grid of the lights that are on, for the search of the lights near an object.
//
// Retail: freelancer.exe, Client\space\gamelit.cpp.

#pragma once

struct CEngineLight;

// The light grid, a quadtree over X and Z with the lights that are on. A light is in every cell
// that it reaches.
struct LightGridPayload
{
    LightGridPayload* Next;
    CEngineLight* Light;
    int Ix;
    int Iz;
    int Range;
};

enum LightGridQuadrant
{
    LIGHT_GRID_PLUS_X_MINUS_Z = 0,
    LIGHT_GRID_MINUS_X_MINUS_Z = 1,
    LIGHT_GRID_PLUS_X_PLUS_Z = 2,
    LIGHT_GRID_MINUS_X_PLUS_Z = 3,
    LIGHT_GRID_QUADRANT_COUNT = 4
};

struct LightGridNode
{
    LightGridNode* Child[LIGHT_GRID_QUADRANT_COUNT];
    LightGridPayload* Payload;
    int CellX;
    int CellZ;
    int HalfSize;
};

// The grid never has more nodes.
constexpr int LIGHT_GRID_MAX_NODES = 257;

// Call this after the lights have moved.
void LightGridRebuild();
// Remove all lights.
void LightGridReset();

// The cells with lights that a square of 2 * radius around x, z touches. outNodes must have room
// for LIGHT_GRID_MAX_NODES. Returns their number. A light can be in several cells.
int LightGridFindNodes(int x, int z, int radius, LightGridNode** outNodes);
