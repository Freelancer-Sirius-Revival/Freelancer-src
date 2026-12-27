// The list of guided ships and the path helper of the SpaceSupport controller.
//
// Retail: Content.dll.

#pragma once

#include <list>
#include <vector>

class CContentNpcShip;
class Vector;
struct CSystemInfo;

// The guide of a registered ship gets every SpaceSupport message.
void __cdecl RegisterGuidedShip(CContentNpcShip* ship);
void __cdecl UnregisterGuidedShip(CContentNpcShip const* ship);

struct NNPathLeg;

// BuildNNPath, but legs gets one direct flight when it returns false. Returns the result of
// BuildNNPath.
bool __cdecl BuildBestPathLegs(CSystemInfo* system, Vector const& from, Vector const& to,
                               std::list<NNPathLeg>* legs, float range);
