// The dock launch queue: NPC ships that wait to launch from a dock target.
//
// Retail: Content.dll.

#pragma once

class CContentNpcShip;
struct ContentNpcShipParams;
enum class WorldObjectID : unsigned int;  // Common/IDTypes.h

// Adds a copy of *params to the queue of dockTarget and launches from every queue. True when
// ships still wait at dockTarget.
bool __cdecl QueueDockLaunch(const ContentNpcShipParams* params, WorldObjectID dockTarget,
                             CContentNpcShip** outShip);

// Creates the waiting ships whose dock target lets them out. At a jump object they jump in; at
// a base or a docking ring they need a free terminal. Returns the last created ship whose
// Longevity is not negative.
CContentNpcShip* __cdecl LaunchQueuedShips();

bool HasQueuedLaunch(WorldObjectID dockTarget);

// The waiting ships of the dock target, or of all, are never created.
void DropQueuedLaunches(WorldObjectID dockTarget);
void DropAllQueuedLaunches();
