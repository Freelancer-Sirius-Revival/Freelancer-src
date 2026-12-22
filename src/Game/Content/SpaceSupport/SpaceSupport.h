// The list of guided ships and the path helper of the SpaceSupport controller.
//
// Retail: Content.dll.

#pragma once

#include <list>
#include <vector>

class CContentNpcShip;
class Vector;
struct CSystemInfo;

// The ships whose guide gets every SpaceSupport message. An entry is set to null by
// UnregisterGuidedShip and removed after the next message.
extern std::list<CContentNpcShip*> g_SpaceSupportGuidedShips;

void __cdecl RegisterGuidedShip(CContentNpcShip* ship);
void __cdecl UnregisterGuidedShip(CContentNpcShip* ship);

struct NNPathLeg;

// BuildNNPath, but legs gets one direct flight when it returns false. Returns the result of
// BuildNNPath.
bool __cdecl BuildBestPathLegs(CSystemInfo* system, Vector const* from, Vector const* to,
                               std::list<NNPathLeg>* legs, float const* range);
