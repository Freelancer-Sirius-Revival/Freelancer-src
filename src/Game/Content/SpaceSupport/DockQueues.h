// The dock queues: which ship, of a player or an NPC, gets which docking terminal. The
// formation functions are in ShipFormations.h, the dock launch queue in DockLaunchQueue.h.
//
// Retail: Content.dll.

#pragma once

// g_DockWaitingShips has the ships that wait for a terminal, g_DockingShips those that have one
// and fly to it, and g_DockLaunchQueues the ships that wait to launch from a dock target.
// g_DockTerminals has the terminal states of the current message. A dock target refuses a ship
// at or below the attitude g_DockHostileAttitude.
// TERM_BERTH, TERM_PAD and TERM_RING take ships that can use berths, the moors ships of their
// size, TERM_JUMP and TERM_AIRLOCK every ship.

#include "DockLaunchQueue.h"
#include "ShipFormations.h"
#include "Server/Pub.h"
#include "Server/Controller.h"

#include <list>
#include <vector>

class CContentShipBase;
class Vector;
struct CSystemInfo;

// Ships dock at the first and launch from the second.
constexpr int RING_DOCK_TERMINAL = 0;
constexpr int RING_LAUNCH_TERMINAL = 1;

// A ship that waits or docks.
struct DockQueueEntry
{
    // Sets Time to the game time.
    DockQueueEntry();

    unsigned int SystemID;
    unsigned int ShipID;
    unsigned int DockTargetID;
    int DockIndex;                   // -1 for any terminal
    // The ship is leaving: the entry has no timeout and ends when the ship is off the dock
    // point. In a waiting entry it is false.
    bool FinishOnClear;
    double Time;                     // game time
    // From the dock request. Lost while the ship waits.
    bool NoTimeout;
};

struct DockTerminal
{
    unsigned int DockTargetID;
    int DockIndex;
    bool Occupied;
};

extern std::list<DockQueueEntry> g_DockWaitingShips;
extern std::list<DockQueueEntry> g_DockingShips;
extern std::vector<DockTerminal> g_DockTerminals;
// The states last sent to the dock targets.
extern std::vector<DockTerminal> g_DockTerminalsApplied;
extern float g_DockHostileAttitude;

// The first entry of the ship, or end().
std::list<DockQueueEntry>::iterator __cdecl FindDockQueueEntry(std::list<DockQueueEntry>* list,
                                                                unsigned int shipID);

// Cancels the docking of the ship when the leader is about to jump or to enter an airlock.
void __cdecl CancelDockingBehindLeader(CContentShipBase* ship, unsigned int formationID);

// False when the ship is not docking.
bool __cdecl GetShipDockingTarget(unsigned int const* shipID, unsigned int* dockTargetID,
                                  int* dockIndex, TerminalType* outTerminalType);

// Switches the docking lights of the ship, or with formation those of its whole formation.
void __cdecl SetDockEquipment(unsigned int shipID, bool on, bool formation, CSystemInfo* system);

// Removes the ship from both lists; with formation, the rest of its formation too. passThrough
// is not used.
void __cdecl CancelShipDocking(unsigned int shipID, unsigned int passThrough, bool formation);

void __cdecl UpdateDockQueues();

// Removes *it, which gets the next entry, and gives waiting ships their terminals. The terminal
// becomes free only when no ship waits to launch from the target.
void __cdecl FinishDocking(std::list<DockQueueEntry>::iterator* it);

// On DOCK_HOST_RESPONSE_PROCEED the ship is in g_DockingShips. DOCK_HOST_RESPONSE_NO_TERMINAL
// also stands for an unknown ship.
DockHostResponse __cdecl TryStartDocking(unsigned int systemID, unsigned int const* shipID,
                            unsigned int const* dockTargetID, int* dockIndex, bool noTimeout);

// Tests the gate locks, the permission of the player and the attitude of the target, then
// chooses a terminal. A moving target is busy.
DockHostResponse __cdecl CheckDockPermission(std::vector<unsigned int> const* classIDs, int const* shipRep,
                                unsigned int const* shipID, Vector const* position,
                                unsigned int const* dockTargetID, int* dockIndex);

// The free terminal nearest to position, or a random one without a position.
DockHostResponse __cdecl ChooseDockTerminal(std::vector<unsigned int> const* classIDs,
                               unsigned int const* dockTargetID, Vector const* position,
                               int* dockIndex);

bool __cdecl IsShipAtDockPoint(unsigned int systemID, unsigned int const* shipID,
                               unsigned int const* dockTargetID, int const* dockIndex);

// TERM_NONE when the ship cannot dock there.
TerminalType __cdecl GetDockTypeForClasses(unsigned int const* dockTargetID,
                                  std::vector<unsigned int> const* classIDs);

// Breaks up the formation of a leader who docks. The NPCs take his directives and a copy of his
// guide. The players leave the formation with either flag; with redirectPlayers they are also
// told to dock.
void __cdecl BreakFormationAtDock(unsigned int const* systemID, unsigned int const* shipID,
                                  bool redirectPlayers, bool releasePlayers);

// Tells the other ships of the formation to dock behind the ship.
void __cdecl DockFormationFollowers(unsigned int const* systemID, unsigned int const* shipID,
                                    unsigned int const* dockTargetID, int const* dockIndex);

// Never frees an occupied terminal of the list.
void __cdecl MarkDockTerminal(unsigned int dockTargetID, int dockIndex, bool occupied);

// A wingman follows a leader who is about to jump or to enter an airlock.
void __cdecl FollowLeaderIntoDock(CContentShipBase* ship);

// Also true for a player's ship without a formation.
bool __cdecl IsPlayerInShipFormation(CSystemInfo* system, unsigned int shipID);

DockHostResponse HandleDockRequest(pub::Controller::DockRequestMessage const* request);

// The players for whom the gate is locked leave the ship's formation.
void __cdecl DropPlayersLockedOutOfGate(unsigned int const* shipID, unsigned int const* dockTargetID);

// True when the faction is at the base of the object. False for an object without a base.
bool __cdecl IsGroupAtDockBase(unsigned int const* group, unsigned int const* objectID);

// False for a locked gate, a hostile target or a target without a fitting terminal. Without a
// reputation (-1) the attitude is that of the target's faction towards *group.
bool __cdecl CanUseDockTarget(std::vector<unsigned int> const* classIDs, int const* shipRep,
                              unsigned int const* group, unsigned int const* shipID,
                              unsigned int const* dockTargetID);

// Sends the changed terminal states to the dock targets and tells the controllers about newly
// occupied ones. Empties g_DockTerminals.
void __cdecl ApplyDockTerminalStates();
