// The dock queues: which ship, of a player or an NPC, gets which docking terminal. The
// formation functions are in ShipFormations.h, the dock launch queue in DockLaunchQueue.h.
//
// Retail: Content.dll.

#pragma once

// A ship waits for a terminal, or it has one and flies to it: then it is docking. A dock target
// refuses a ship at or below the attitude [Docking] hostile_attitude of decomp_extended.ini.
// TERM_BERTH, TERM_PAD and TERM_RING take ships that can use berths, the moors ships of their
// size, TERM_JUMP and TERM_AIRLOCK every ship.

#include "DockLaunchQueue.h"
#include "ShipFormations.h"
#include "Server/Pub.h"
#include "Server/Controller.h"

#include <vector>

class CContentShipBase;
class Vector;
struct CSystemInfo;

// Ships dock at the first and launch from the second.
constexpr int RING_DOCK_TERMINAL = 0;
constexpr int RING_LAUNCH_TERMINAL = 1;

TerminalType GetDockTerminalType(WorldObjectID dockTargetID, int dockIndex);

// Cancels the docking of the ship when the leader is about to jump or to enter an airlock.
void __cdecl CancelDockingBehindLeader(CContentShipBase const* ship, ShipFormationID formationID);

// False when the ship is not docking.
bool __cdecl GetShipDockingTarget(WorldObjectID shipID, WorldObjectID* dockTargetID,
                                  int* dockIndex, TerminalType* outTerminalType);

// Switches the docking lights of the ship, or with formation those of its whole formation.
void __cdecl SetDockEquipment(WorldObjectID shipID, bool on, bool formation, CSystemInfo* system);

// The ship no longer waits or docks; with formation, the rest of its formation neither.
void __cdecl CancelShipDocking(WorldObjectID shipID, bool formation);

void __cdecl UpdateDockQueues();

// Ends the docking of the ship and gives waiting ships their terminals. False when the ship is
// not docking.
bool FinishShipDocking(WorldObjectID shipID);

// FinishShipDocking when the docking is in another system than systemID.
void FinishShipDockingOutside(WorldObjectID shipID, StarSystemID systemID);

// The ship comes out of the terminal, which stays occupied until the ship is off the dock point.
void AddLeavingShip(StarSystemID systemID, WorldObjectID shipID, WorldObjectID dockTargetID,
                    int dockIndex);

// The radio message of a launch from a dock target of the type targetType. After a launch from a
// station or a capital ship no dock target hails the ship for a while.
void AnnounceLaunch(CSystemInfo* system, WorldObjectID shipID, WorldObjectID dockTargetID,
                    unsigned int targetType, int dockIndex, TerminalType terminalType);

// The docking ends when the ship is off the dock point. False when the ship is not docking.
bool SetDockingShipLeaving(WorldObjectID shipID);

// On DOCK_HOST_RESPONSE_PROCEED the ship is docking. DOCK_HOST_RESPONSE_NO_TERMINAL also stands
// for an unknown ship.
DockHostResponse __cdecl TryStartDocking(StarSystemID systemID, WorldObjectID shipID,
                            WorldObjectID dockTargetID, int* dockIndex, bool noTimeout);

// Tests the gate locks, the permission of the player and the attitude of the target, then
// chooses a terminal. A moving target is busy.
DockHostResponse __cdecl CheckDockPermission(std::vector<unsigned int> const& classIDs, int shipRep,
                                WorldObjectID shipID, Vector const* position,
                                WorldObjectID dockTargetID, int* dockIndex);

// The free terminal nearest to position, or a random one without a position.
DockHostResponse __cdecl ChooseDockTerminal(std::vector<unsigned int> const& classIDs,
                               WorldObjectID dockTargetID, Vector const* position,
                               int* dockIndex);

bool __cdecl IsShipAtDockPoint(StarSystemID systemID, WorldObjectID shipID,
                               WorldObjectID dockTargetID, int dockIndex);

// TERM_NONE when the ship cannot dock there.
TerminalType __cdecl GetDockTypeForClasses(WorldObjectID dockTargetID,
                                  std::vector<unsigned int> const& classIDs);

// Breaks up the formation of a leader who docks. The NPCs take his directives and a copy of his
// guide. The players leave the formation with either flag; with redirectPlayers they are also
// told to dock.
void __cdecl BreakFormationAtDock(StarSystemID systemID, WorldObjectID shipID,
                                  bool redirectPlayers, bool releasePlayers);

// Tells the other ships of the formation to dock behind the ship.
void __cdecl DockFormationFollowers(StarSystemID systemID, WorldObjectID shipID,
                                    WorldObjectID dockTargetID, int dockIndex);

// A wingman follows a leader who is about to jump or to enter an airlock.
void __cdecl FollowLeaderIntoDock(CContentShipBase const* ship);

// Also true for a player's ship without a formation.
bool __cdecl IsPlayerInShipFormation(CSystemInfo* system, WorldObjectID shipID);

DockHostResponse HandleDockRequest(pub::Controller::DockRequestMessage const* request);

// The players for whom the gate is locked leave the ship's formation.
void __cdecl DropPlayersLockedOutOfGate(WorldObjectID shipID, WorldObjectID dockTargetID);

// True when the faction is at the base of the object. False for an object without a base.
bool __cdecl IsGroupAtDockBase(ReputationGroupID group, WorldObjectID objectID);

// For a ship of the faction group that does not exist yet. False for a locked gate, a hostile
// target or a target without a fitting terminal.
bool __cdecl CanUseDockTarget(std::vector<unsigned int> const& classIDs, ReputationGroupID group,
                              WorldObjectID dockTargetID);

// Sends the changed terminal states of the current message to the dock targets and tells the
// controllers about newly occupied ones.
void __cdecl ApplyDockTerminalStates();

// Forgets the states last sent, so each terminal is sent again.
void ForgetSentDockTerminalStates();

// Forgets one terminal state of the destroyed dock target.
void ForgetDockTarget(WorldObjectID dockTargetID);
