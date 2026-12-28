// The functions of pub::AI: states and directives for an AI ship, its personality, maneuvers,
// scan response, forced targets and formation.
//
// Retail: Server.dll, namespace pub::AI.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/PathfindManager.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "X86Math/X86Math.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "SaveGame.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>
#include <list>
#include <cwchar>

namespace pub
{

namespace AI
{

// Results:
// 0 SubmitState: the personality is set
// 1 SubmitDirective: accepted
// 2 SubmitDirective: the AI still has a directive
// 4 bad id; SubmitState also returns it after every other state
// 5 invalid directive, no such object, or not supported for it
// SetDirectivePriority also returns 3.

static IDirectiveInfo Server_MakeDirectiveInfo(DirectiveInfoKind kind, unsigned int priority,
                                               unsigned int behaviorID)
{
    IDirectiveInfo dir;
    dir.Kind = kind;
    dir.Priority = (pub::AI::DirectivePriority)priority;
    dir.BehaviorID = behaviorID;
    return dir;
}

// The AI of the object, created when it has none. null for an unknown or destroyed object and for
// one that can have no AI.
static IBehaviorManager* FindBehavior(WorldObjectID flid)
{
    return GetBehaviorManager(Server_LookupLiveObject(flid));
}

static SystemManager* FindSystemManager(WorldObjectID flid)
{
    IBehaviorManager const* const behavior = FindBehavior(flid);
    return behavior != nullptr ? behavior->GetSys() : nullptr;
}

// Zones and flags take effect although the result is 4.
// Retail: 0x06d5c8d0
SERVER_API OpRtype __cdecl SubmitState(WorldObjectID flid, CBaseOp* op)
{
    if (!IsSetID(flid)) return (OpRtype)4;
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return (OpRtype)4;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return OP_R_TYPE_INVALID;

    if (op->OperationType == OP_TYPE_SET_PERSONALITY_PARAMS)
    {
        CSetPersonalityParams const* params = static_cast<CSetPersonalityParams*>(op);
        behavior->SetStateGraph(params->StateGraphID, false);
        // KEEP_CALLBACK leaves the callback as it is.
        if (params->DirectiveCallbackObject != reinterpret_cast<CDirectiveCallback*>(KEEP_CALLBACK))
        {
            behavior->SetDirectiveCallback(params->DirectiveCallbackObject);
        }
        if (params->ContentCallbackObject != reinterpret_cast<CContentCallback*>(KEEP_CALLBACK))
        {
            behavior->SetContentCallback(params->ContentCallbackObject);
        }
        if (params->ValueSet != 0)
        {
            behavior->SetPersonality(params->Value);
        }
        return OP_R_TYPE_SUCCESS;
    }

    if (op->OperationType == OP_TYPE_SET_ZONE_BEHAVIOR_PARAMS)
    {
        CSetZoneBehaviorParams const* params = static_cast<CSetZoneBehaviorParams*>(op);
        PathfindManager* pathfind = behavior->GetPathfind();

        PathfindManager::UserZone zone;
        // A kind of zone uses only some of the fields.
        zone.Mode = CSetZoneBehaviorParams::ZONE_SPHERE;
        zone.Invert = 0;
        zone.TargetPoint = {0.0f, 0.0f, 0.0f};
        zone.Radius = 0.0f;
        zone.Box.dim[0] = 0.0f;
        zone.Box.dim[1] = 0.0f;
        zone.Box.dim[2] = 0.0f;
        zone.TargetKey = NO_OBJECT_ID;

        if (params->ZoneInvertMode == CSetZoneBehaviorParams::INVERT_INVERTED)
        {
            zone.Invert = 1;
        }
        else if (params->ZoneInvertMode == CSetZoneBehaviorParams::INVERT_CLEAR_USER_ZONE)
        {
            pathfind->ClearUserZone();
            return OP_R_TYPE_SUCCESS;
        }

        if (params->Mode == CSetZoneBehaviorParams::ZONE_SPHERE)
        {
            zone.TargetPoint = params->TargetPoint;
            zone.Radius = params->Radius;
        }
        else if (params->Mode == CSetZoneBehaviorParams::ZONE_BOX)
        {
            zone.Mode = CSetZoneBehaviorParams::ZONE_BOX;
            float const centerX = (params->BoxMax.x + params->BoxMin.x) * 0.5f;
            float const centerY = (params->BoxMax.y + params->BoxMin.y) * 0.5f;
            float const centerZ = (params->BoxMax.z + params->BoxMin.z) * 0.5f;
            zone.Box.xform.translation = {centerX, centerY, centerZ};
            zone.Box.dim[0] = std::fabs(params->BoxMin.x - centerX);
            zone.Box.dim[1] = std::fabs(params->BoxMin.y - centerY);
            zone.Box.dim[2] = std::fabs(params->BoxMin.z - centerZ);
        }
        else if (params->Mode == CSetZoneBehaviorParams::ZONE_OBJECT)
        {
            zone.Mode = CSetZoneBehaviorParams::ZONE_OBJECT;
            zone.Radius = params->Radius;
            zone.TargetKey = params->TargetID;
        }
        // Also an unknown kind.
        pathfind->SubmitUserZone(zone);
        return (OpRtype)4;
    }

    if (op->OperationType != OP_TYPE_SET_FLAG_PARAMS)
        return (OpRtype)4;
    CSetFlagParams const* params = static_cast<CSetFlagParams*>(op);
    if (params->FlagID == SET_FLAG_OBSTACLE_AVOIDANCE)
    {
        behavior->GetPathfind()->SetObstacleAvoidanceEnabled(params->Enabled);
    }
    else if (params->FlagID == SET_FLAG_FIRE_CONTROL)
    {
        behavior->GetSys()->GunGroups.SetEnabled(params->Enabled);
    }
    return (OpRtype)4;

}

// The behavior of each directive for an AI ship.
struct SubmitDirectiveBehavior
{
    OpType Operation;
    unsigned int BehaviorID;
};
static const SubmitDirectiveBehavior SUBMIT_DIRECTIVE_BEHAVIORS[] = {
    { OP_TYPE_DIRECTIVE_GOTO_OP,              BEHAVIOR_GOTO },
    { OP_TYPE_DIRECTIVE_FOLLOW_OP,            BEHAVIOR_FOLLOW },
    { OP_TYPE_DIRECTIVE_TRAIL_OP,             BEHAVIOR_TRAIL },
    { OP_TYPE_DIRECTIVE_DOCK_OP,              BEHAVIOR_DOCK },
    { OP_TYPE_DIRECTIVE_DELAY_OP,             BEHAVIOR_DELAY },
    { OP_TYPE_DIRECTIVE_IDLE_OP,              BEHAVIOR_IDLE },
    { OP_TYPE_DIRECTIVE_LAUNCH_OP,            BEHAVIOR_LAUNCH },
    { OP_TYPE_DIRECTIVE_INSTANT_TRADELANE_OP,  BEHAVIOR_INSTANT_TRADE_LANE },
    { OP_TYPE_DIRECTIVE_GUIDE_OP,             BEHAVIOR_GUIDE },
    { OP_TYPE_DIRECTIVE_FACE_OP,              BEHAVIOR_FACE },
    { OP_TYPE_DIRECTIVE_EVADE_OP,             BEHAVIOR_EVADE },
    { OP_TYPE_DIRECTIVE_DRASTIC_EVADE_OP,      BEHAVIOR_DRASTIC_EVADE },
    { OP_TYPE_DIRECTIVE_TRACTOR_BEAM_OP,       BEHAVIOR_LOOT },
};

// Fills in the message to the client of a player. false for a directive that the client does not
// support.
static bool FillClientDirective(CBaseOp* op, PayloadServerSetDirective& info)
{
    info = {};
    info.DockPortIndex = NO_DOCK_PORT;
    info.GotoMode = GOTO_KIND_NONE;

    if (op->OperationType == OP_TYPE_DIRECTIVE_CANCEL_OP)
    {
        info.DirectiveKind = DIRECTIVE_KIND_CANCEL;
    }
    else if (op->OperationType == OP_TYPE_DIRECTIVE_DELAY_OP)
    {
        CDirectiveDelayOp const* delay = static_cast<CDirectiveDelayOp*>(op);
        info.DelaySeconds = delay->DelaySeconds;
        info.DirectiveKind = DIRECTIVE_KIND_DELAY;
    }
    else if (op->OperationType == OP_TYPE_DIRECTIVE_DOCK_OP)
    {
        CDirectiveDockOp const* dock = static_cast<CDirectiveDockOp*>(op);
        info.DockObjectID = dock->DockObjectID;
        info.DockSecondaryObjectID = dock->NextRingID;
        info.DockApproachCleared = dock->DockPortSet;
        info.DockPortIndex = dock->DockPortIndex;
        info.ProxTargetID = dock->TetherObjectID;
        info.ProxNearDist = dock->TetherNearRange;
        info.ProxFarDist = dock->TetherFarRange;
        info.DirectiveKind = DIRECTIVE_KIND_DOCK;
    }
    else if (op->OperationType == OP_TYPE_DIRECTIVE_FOLLOW_OP)
    {
        CDirectiveFollowOp* follow = static_cast<CDirectiveFollowOp*>(op);
        info.FollowTargetID = follow->TargetID;
        info.FollowDistance = follow->FollowDistance;
        info.FollowOffset = {follow->FollowOffsetX, follow->FollowOffsetY, follow->FollowOffsetZ};
        info.FollowEngageRange = follow->EngageRange;
        info.DirectiveKind = DIRECTIVE_KIND_FOLLOW;
    }
    else if (op->OperationType == OP_TYPE_DIRECTIVE_IDLE_OP)
    {
        info.DirectiveKind = DIRECTIVE_KIND_IDLE;
    }
    else if (op->OperationType == OP_TYPE_DIRECTIVE_GOTO_OP)
    {
        CDirectiveGotoOp* directiveGotoOp = static_cast<CDirectiveGotoOp*>(op);
        info.GotoMode = directiveGotoOp->GotoKind;
        info.GotoDestination = directiveGotoOp->Destination;
        info.GotoTargetID = directiveGotoOp->TargetID;
        info.SplineP1 = directiveGotoOp->SplineP1;
        info.SplineP2 = directiveGotoOp->SplineP2;
        info.SplineP0 = directiveGotoOp->SplineP0;
        info.SplineP3 = directiveGotoOp->SplineP3;
        info.GotoRange = directiveGotoOp->ArrivalRange;
        info.GotoSpeed = directiveGotoOp->MaxSpeed;
        info.GotoFlyThrough = directiveGotoOp->FlyThrough;
        info.GotoUnusedFlag = 1;
        info.GotoCruise = directiveGotoOp->GotoCruise;
        info.GotoNoCruise = directiveGotoOp->GotoNoCruise;
        info.ProxTargetID = directiveGotoOp->TetherObjectID;
        info.ProxNearDist = directiveGotoOp->TetherNearRange;
        info.ProxFarDist = directiveGotoOp->TetherFarRange;
        info.GotoDisableAvoidance = directiveGotoOp->DisableAvoidance;
        info.DirectiveKind = DIRECTIVE_KIND_GOTO;
    }
    else
    {
        return false;
    }
    return true;
}

static OpRtype GiveDirectiveToAI(IBehaviorManager* behavior, CBaseOp* op)
{
    if (op->OperationType == OP_TYPE_DIRECTIVE_WAIT_FOR_PLAYER_MANEUVER_OP)
    {
        // BehaviorName selects the maneuver.
        CDirectiveWaitForPlayerManeuverOp const* wait = static_cast<CDirectiveWaitForPlayerManeuverOp*>(op);
        int const behaviorID = BehaviorTypes::GetBehaviorID(wait->BehaviorName);
        if (behaviorID == BEHAVIOR_NONE) return OP_R_TYPE_INVALID;
        behavior->SetCurrentDirective(
            Server_MakeDirectiveInfo(DIRECTIVE_INFO_MANEUVER, op->Priority, (unsigned int)behaviorID), op);
        return OP_R_TYPE_ACCEPTED;
    }

    if (op->OperationType == OP_TYPE_DIRECTIVE_CANCEL_OP)
    {
        behavior->SetCurrentDirective(Server_MakeDirectiveInfo(DIRECTIVE_INFO_CANCEL, op->Priority,
                                                           (unsigned int)BEHAVIOR_NONE), op);
        return OP_R_TYPE_ACCEPTED;
    }

    // Only a cancel replaces a current directive.
    DirectiveInfoKind const currentKind = behavior->GetCurrentDirective()->Kind;
    if (currentKind != DIRECTIVE_INFO_CANCEL) return OP_R_TYPE_DIRECTIVE_BUSY;

    OpRtype result = OP_R_TYPE_INVALID;
    for (SubmitDirectiveBehavior const& entry : SUBMIT_DIRECTIVE_BEHAVIORS)
    {
        if (op->OperationType != entry.Operation) continue;
        if (behavior->SetCurrentDirective(
                Server_MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, op->Priority, entry.BehaviorID), op))
        {
            result = OP_R_TYPE_ACCEPTED;
        }
    }
    return result;
}

// A directive for the ship of a player goes to his client. Otherwise the AI gets it.
// Retail: 0x06d5cbb0
SERVER_API OpRtype __cdecl SubmitDirective(WorldObjectID flid, CBaseOp* op)
{
    if (!IsSetID(flid)) return (OpRtype)4;
    if (!op->Validate()) return OP_R_TYPE_INVALID;

    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return OP_R_TYPE_INVALID;

    CObject const* inspected = obj->Cobject();
    if (inspected == nullptr) return OP_R_TYPE_INVALID;
    if (!IsObjectClass(inspected, CObject::CLASS_SIMPLE)) return OP_R_TYPE_INVALID;
    if (static_cast<CSimple const*>(inspected)->GetObjectDatabase() == nullptr) return OP_R_TYPE_INVALID;

    GameClientID ownerPlayer = obj->Csimple()->GetOwnerPlayer();

    if (g_Players.IsValidShipOwner(ownerPlayer, flid))
    {
        PayloadServerSetDirective info;
        if (!FillClientDirective(op, info))
            return OP_R_TYPE_INVALID;
        g_ClientInterface->SendServerSetDirective(ownerPlayer, info);
        return OP_R_TYPE_ACCEPTED;
    }

    IBehaviorManager* const behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return OP_R_TYPE_INVALID;
    return GiveDirectiveToAI(behavior, op);
}

// Retail: 0x06d5db70
SERVER_API OpRtype __cdecl SetDirectivePriority(WorldObjectID flid, DirectivePriority priority)
{
    IBehaviorManager* const behavior = FindBehavior(flid);
    if (behavior == nullptr) return OP_R_TYPE_INVALID;
    return behavior->SetDirectivePriority(priority);
}

// -1 without an AI.
// Retail: 0x06d5dbb0
SERVER_API int __cdecl GetBehaviorID(WorldObjectID flid)
{
    IBehaviorManager const* const behavior = FindBehavior(flid);
    if (behavior == nullptr) return BEHAVIOR_NONE;
    return behavior->GetCurrentBehaviorIndex();
}

// Retail: 0x06d5dbe0
SERVER_API int __cdecl GetStateGraphID(WorldObjectID flid)
{
    IBehaviorManager const* const behavior = FindBehavior(flid);
    if (behavior == nullptr) return NO_STATE_GRAPH_ID;
    IStateGraph const* graph = behavior->GetStateGraph();
    if (graph == nullptr) return NO_STATE_GRAPH_ID;
    return graph->ID;
}

// Retail: 0x06d5dc20
SERVER_API bool __cdecl GetPersonality(WorldObjectID flid, Personality& outPersonality)
{
    IBehaviorManager* const behavior = FindBehavior(flid);
    if (behavior == nullptr) return false;
    behavior->GetPersonality(outPersonality);
    return true;
}

// true for every AI, also when the maneuver does not exist.
// Retail: 0x06d5dc60
SERVER_API bool __cdecl EnableManeuver(WorldObjectID flid, int maneuverID, bool enable)
{
    IBehaviorManager* const behavior = FindBehavior(flid);
    if (behavior == nullptr) return false;
    behavior->EnableManeuver(maneuverID, enable);
    return true;
}

// Retail: 0x06d5dca0
SERVER_API bool __cdecl EnableAllManeuvers(WorldObjectID flid)
{
    IBehaviorManager* const behavior = FindBehavior(flid);
    if (behavior == nullptr) return false;
    return behavior->EnableAllManeuvers();
}

// true for every AI.
// Retail: 0x06d5dcd0
SERVER_API bool __cdecl LockManeuvers(WorldObjectID flid, bool lock)
{
    IBehaviorManager* const behavior = FindBehavior(flid);
    if (behavior == nullptr) return false;
    behavior->LockManeuvers(lock);
    return true;
}

// The answer of the target. The client of a player is told about the scan and the answer is
// neutral.
// Retail: 0x06d5dd10
SERVER_API ScanResponse __cdecl GetScanResponse(WorldObjectID scannerFlid, WorldObjectID targetFlid, TradeGoodID goodID)
{
    CSrvGameObject* obj = Server_LookupLiveObject(targetFlid);
    if (obj == nullptr) return SCAN_RESP_NONE;
    GameClientID const ownerPlayer = obj->Csimple()->GetOwnerPlayer();
    if (g_Players.IsValidShipOwner(ownerPlayer, targetFlid))
    {
        g_ClientInterface->SendServerScanNotify(ownerPlayer, scannerFlid, goodID);
        return SCAN_RESP_NEUTRAL;
    }
    IBehaviorManager const* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return SCAN_RESP_NONE;
    return behavior->GetScanResponse();
}

// The AI has at most 8 forced targets.
// Retail: 0x06d5ddc0
SERVER_API bool __cdecl SubmitForcedTarget(WorldObjectID shipID, WorldObjectID targetID)
{
    SystemManager* const system = FindSystemManager(shipID);
    if (system == nullptr) return false;
    return system->Targeting.SubmitForcedTarget(targetID);
}

// Retail: 0x06d5de00
SERVER_API bool __cdecl RemoveForcedTarget(WorldObjectID shipID, WorldObjectID targetID)
{
    SystemManager* const system = FindSystemManager(shipID);
    if (system == nullptr) return false;
    return system->Targeting.RemoveForcedTarget(targetID);
}

// Retail: 0x06d5de40
SERVER_API bool __cdecl SetPlayerEnemyClamp(WorldObjectID shipID, int minRep, int maxRep)
{
    SystemManager* const system = FindSystemManager(shipID);
    if (system == nullptr) return false;
    system->Targeting.SetPlayerEnemyClamp(minRep, maxRep);
    return true;
}

// Only for the ship of a player.
static void FormationSendIDsToOwner(IObjRW const* obj, std::vector<WorldObjectID> const& ids)
{
    CObject const* const cobj = obj->Cobject();
    if (cobj == nullptr)
        return;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return;
    CShip const* const shipCobj = static_cast<CShip const*>(cobj);
    if (!shipCobj->IsPlayer())
        return;
    g_ClientInterface->SendServerMiscObjUpdateFormation(shipCobj->GetOwnerPlayer(), ids);
}

constexpr int FORMATION_FOLLOWER_CAPACITY = 16;

// Sends the members to every player of the formation, without the ship leavingID (0: none).
static void SendFormationMembers(IObjRW const* leader, WorldObjectID leavingID)
{
    IObjRW* followers[FORMATION_FOLLOWER_CAPACITY];
    int const count = (std::min)(leader->GetFormationFollowerCount(), FORMATION_FOLLOWER_CAPACITY);
    leader->GetFormationFollowers(followers, FORMATION_FOLLOWER_CAPACITY);

    // The list of an old leader without followers is empty.
    std::vector<WorldObjectID> ids;
    if (leavingID == NO_OBJECT_ID || count != 0)
        ids.push_back(leader->GetID());
    for (int i = 0; i < count; ++i)
    {
        WorldObjectID const id = followers[i]->GetID();
        if (id != leavingID)
            ids.push_back(id);
    }
    for (int i = 0; i < count; ++i)
        FormationSendIDsToOwner(followers[i], ids);
    FormationSendIDsToOwner(leader, ids);
}

// leaderFlid 0 leaves the formation. In multiplayer the players of the old and the new formation
// get the new member lists, and the same leader changes nothing. At most 16 followers are
// handled.
// Retail: 0x06d5d7a0
SERVER_API FormationRtype __cdecl UpdateFormationState(WorldObjectID shipFlid, WorldObjectID leaderFlid, const Vector& offset)
{
    CSrvGameObject* ship = Server_LookupLiveObject(shipFlid);
    if (ship == nullptr) return FORMATION_RTYPE_NOT_FOUND;

    IObjRW* oldLeader = nullptr;
    ship->GetFormationLeader(oldLeader);
    IObjRW* const newLeader = Server_LookupLiveObject(leaderFlid);
    bool const multiplayer = !SinglePlayer();
    if (multiplayer && newLeader == oldLeader)
        return FORMATION_RTYPE_OK;

    if (multiplayer && oldLeader != nullptr)
        SendFormationMembers(oldLeader, ship->GetID());

    if (oldLeader != nullptr && oldLeader->GetID() != ship->GetID())
        (void)oldLeader->RemoveFormationFollower(ship);
    (void)ship->SetFormationLeader(newLeader);
    (void)ship->SetFormationOffset(offset);
    if (newLeader != nullptr && newLeader != ship)
        (void)newLeader->AddFormationFollower(ship);

    if (multiplayer && newLeader != nullptr)
        SendFormationMembers(newLeader, NO_OBJECT_ID);
    return FORMATION_RTYPE_OK;
}

// Retail: 0x06d5db40
SERVER_API void __cdecl RefreshStateGraph(WorldObjectID flid)
{
    IBehaviorManager* const behavior = FindBehavior(flid);
    if (behavior == nullptr) return;
    behavior->RefreshStateGraph();
}

} // namespace AI

} // namespace pub
