// Formations of ships in space, ship relocation and the counts of ships near a point.
//
// Retail: Content.dll.

#include "ShipFormations.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Decomp/Vc6Sort.h"
#include "Encounters/Formations.h"
#include "NPCs/ContentNpcShip.h"
#include "DockLaunchQueue.h"
#include "DockQueues.h"
#include "GateLocks.h"
#include "SpacePaths.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

// Vc6Sort gives ships with the same slot the same order as Freelancer 1.1.
// Retail: 0x06f66220
void __cdecl CollectFormationMembers(std::vector<CContentShipBase*>* out, ShipFormationID formationID)
{
    if (formationID == NO_FORMATION_ID)
        return;

    std::map<StarSystemID, CSystemInfo> const* systems = GetSystemInfos();
    for (auto const& [systemID, system] : *systems)
    {
        for (CContentNpcShip* ship : system.GetSpaceObjs())
        {
            if (ship->GetFormationID() == formationID)
                out->push_back(ship);
        }
    }

    std::map<GameClientID, std::unique_ptr<CContentPlayerState>> const& players = GetContentPlayerStates();
    for (auto const& [playerID, player] : players)
    {
        CContentShipBase* ship = player->GetShipObject();
        if (ship != nullptr && ship->GetFormationID() == formationID)
            out->push_back(ship);
    }

    Vc6Sort::Sort(out->data(), out->data() + out->size(),
                  [](CContentShipBase* a, CContentShipBase* b)
                  {
                      return (int)a->GetFormationSlot() < (int)b->GetFormationSlot();
                  });
}

// Retail: 0x06f67660
CContentShipBase* __cdecl FindFormationLeader(ShipFormationID formationID)
{
    std::map<StarSystemID, CSystemInfo> const* systems = GetSystemInfos();
    for (auto const& [systemID, system] : *systems)
    {
        for (CContentNpcShip* ship : system.GetSpaceObjs())
        {
            if (ship->GetFormationID() == formationID && !ship->IsFormationWingman())
                return ship;
        }

        std::map<GameClientID, std::unique_ptr<CContentPlayerState>> const& players = GetContentPlayerStates();
        for (auto const& [playerID, player] : players)
        {
            CContentShipBase* ship = player->GetShipObject();
            if (ship != nullptr && ship->GetFormationID() == formationID &&
                !ship->IsFormationWingman())
                return ship;
        }
    }
    return nullptr;
}

// A follower whose leader does not exist gets no orders.
// Retail: 0x06f671a0
void __cdecl ResetFormationState(CContentShipBase const* ship)
{
    ShipFormationID formationID = ship->GetFormationID();
    Vector offset = {0.0f, 0.0f, 0.0f};
    if (ship->GetFormation() != nullptr)
    {
        Vector slotPosition = ship->GetFormation()->GetSlotPosition(ship->GetFormationSlot());
        offset = slotPosition;
    }

    pub::AI::CSetPersonalityParams params;
    if (ship->IsFormationWingman())
    {
        CContentShipBase const* leader = FindFormationLeader(formationID);
        if (leader == nullptr)
            return;
        params.StateGraphID = pub::StateGraph::GetStateGraph(
            pub::AI::GetStateGraphID(ship->SpaceObjID), pub::StateGraph::ESCORT);
        pub::AI::SubmitState(ship->SpaceObjID, &params);
        pub::AI::UpdateFormationState(ship->SpaceObjID, leader->SpaceObjID, offset);
        return;
    }

    params.StateGraphID = pub::StateGraph::GetStateGraph(
        pub::AI::GetStateGraphID(ship->SpaceObjID), pub::StateGraph::LEADER);
    pub::AI::SubmitState(ship->SpaceObjID, &params);
    WorldObjectID leaderID = formationID == NO_FORMATION_ID ? NO_OBJECT_ID : ship->SpaceObjID;
    pub::AI::UpdateFormationState(ship->SpaceObjID, leaderID, offset);
}

// When the leader leaves, the formation ends.
// Retail: 0x06f67090
void __cdecl RemoveFromFormation(CContentShipBase* ship)
{
    ShipFormationID formationID = ship->GetFormationID();
    if (FindFormationLeader(formationID) == ship)
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, formationID);
        for (int index = 0; index < (int)members.size(); ++index)
        {
            CContentShipBase const* member = members[index];
            WorldObjectID memberID = member->SpaceObjID;
            CContentShipBase* live = member->GetSystem()->FindShip(memberID);
            if (live != nullptr && live->GetFormationID() != NO_FORMATION_ID)
            {
                CancelDockingBehindLeader(live, live->GetFormationID());
                live->SetFormation(NO_FORMATION_ID, 0, nullptr);
            }
            ResetFormationState(member);
        }
        return;
    }

    if (formationID == NO_FORMATION_ID)
        return;
    ship->SetFormation(NO_FORMATION_ID, NO_FORMATION_SLOT, nullptr);
    ResetFormationState(ship);
}

// Retail: 0x06f66dc0
void __cdecl ReleaseFormationMembers(CContentShipBase const* ship, std::list<CContentShipBase*>* ships)
{
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (int index = 0; index < (int)members.size(); ++index)
    {
        CContentShipBase* member = members[index];
        WorldObjectID memberID = member->SpaceObjID;
        if (memberID == ship->SpaceObjID)
            continue;
        CContentPlayerState const* player = FindContentPlayerStateByShip(memberID);
        if (player != nullptr && player->GetShipObject() != nullptr)
            ships->push_back(player->GetShipObject());
        RemoveFromFormation(member);
    }
}

// An NPC ship that comes to a player slot gets no slot, and neither do the NPC ships after it.
// All the players share the first player slot.
// Retail: 0x06f66ec0
void __cdecl FormFormation(std::list<CContentShipBase*>* ships, Formation* formation,
                           bool releaseLeaderFollowers)
{
    // A random encounter can have no formation; its ships stay as they are.
    if (ships->empty() || formation == nullptr)
        return;

    CContentShipBase const* first = ships->front();
    if (first->GetFormationID() != NO_FORMATION_ID && first->IsNpcShip())
        ReleaseFormationMembers(first, ships);

    ShipFormationID formationID = AllocateFormationID();
    int slot = 0;
    for (CContentShipBase* ship : *ships)
    {
        if (FindContentPlayerStateByShip(ship->SpaceObjID) != nullptr)
            continue;
        if (formation->IsPlayerSlot(slot))
            continue;
        if (releaseLeaderFollowers && ship->GetFormationSlot() == 0)
            ReleaseFormationMembers(ship, ships);
        ship->SetFormation(formationID, (unsigned int)slot, formation);
        ResetFormationState(ship);
        ++slot;
    }

    for (CContentShipBase* ship : *ships)
    {
        if (FindContentPlayerStateByShip(ship->SpaceObjID) == nullptr)
            continue;
        if (!formation->IsPlayerSlot(slot))
        {
            while (slot < (int)formation->Slots.size())
            {
                ++slot;
                if (formation->IsPlayerSlot(slot))
                    break;
            }
        }
        if (slot < (int)formation->Slots.size())
        {
            ship->SetFormation(formationID, (unsigned int)slot, formation);
            ResetFormationState(ship);
        }
    }
}

// System 0 means that the ship leaves its system.
// Retail: 0x06f67740
void __cdecl RelocateShip(WorldObjectID shipID, StarSystemID systemID,
                          Vector const& position, Matrix const& orientation)
{
    pub::SpaceObj::Relocate(shipID, systemID, position, orientation);
    if (systemID == NO_SYSTEM_ID)
        CancelShipDocking(shipID, false);
    UpdateDockQueues();
}

// Retail: 0x06f682c0
float __cdecl SetObjectAttitude(WorldObjectID objA, WorldObjectID objB, float lo, float hi)
{
    float result = NO_ATTITUDE;
    int repA;
    int const resultA = pub::SpaceObj::GetRep(objA, repA);
    int repB;
    int const resultB = pub::SpaceObj::GetRep(objB, repB);
    if (resultA != 0 || resultB != 0)
        return result;
    result = lo;
    if (lo != hi)
    {
        double const random = (double)rand() * (1.0 / 32768.0);
        result = (float)(random * ((double)hi - lo) + lo);
    }
    pub::Reputation::SetAttitude(repA, repB, result);
    return result;
}

// Helpers local to this file.
namespace
{
    bool IsSlotTaken(std::vector<CContentShipBase*> const& members, int slot)
    {
        for (CContentShipBase const* member : members)
        {
            if (member->GetFormationSlot() == (unsigned int)slot)
                return true;
        }
        return false;
    }

    // A leader without a formation becomes the first ship of a new one. Returns the id.
    ShipFormationID EnsureFormation(CContentShipBase* leader, Formation* formation)
    {
        if (leader->GetFormationID() == NO_FORMATION_ID)
        {
            leader->SetFormation(AllocateFormationID(), 0, formation);
            ResetFormationState(leader);
        }
        return leader->GetFormationID();
    }

    // False for a player whose leader docks at a locked gate, a docking ring or a station.
    bool CanFollowToDockTarget(CContentPlayerState const* player, CContentShipBase const* leader)
    {
        WorldObjectID dockTargetID = NO_OBJECT_ID;
        int dockIndex = 0;
        GetShipDockingTarget(leader->SpaceObjID, &dockTargetID, &dockIndex, nullptr);
        if (player == nullptr || !IsSetID(dockTargetID))
            return true;
        unsigned int targetType = 0;
        pub::SpaceObj::GetType(dockTargetID, targetType);
        return !IsContentGateLocked(player->GetPlayerID(), dockTargetID) &&
               (targetType & (OBJ_DOCKING_RING | OBJ_STATION)) == 0;
    }

    // The ship takes a slot of its kind, for players or for NPCs.
    FormationRtype JoinFormation(CContentShipBase* ship, CContentShipBase* leader,
                                 Formation* newFormation)
    {
        ShipFormationID const shipFormation = ship->GetFormationID();
        ShipFormationID const formationID = EnsureFormation(leader, newFormation);
        if (shipFormation == formationID)
            return FORMATION_RTYPE_SELF;

        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, formationID);
        CContentShipBase const* const first = members.front();
        if (first->IsFormationWingman())
            return FORMATION_RTYPE_REFUSED;
        CContentPlayerState const* const player = FindContentPlayerStateByShip(ship->SpaceObjID);
        if (!CanFollowToDockTarget(player, first))
            return FORMATION_RTYPE_DOCK_TARGET_LOCKED;

        Formation* const formation = first->GetFormation();
        for (int slot = 0; slot < (int)formation->Slots.size(); ++slot)
        {
            if (IsSlotTaken(members, slot) || formation->IsPlayerSlot(slot) != (player != nullptr))
                continue;
            ship->SetFormation(formationID, (unsigned int)slot, formation);
            return FORMATION_RTYPE_OK;
        }
        return FORMATION_RTYPE_FULL;
    }

    // A leader brings his whole formation. The ships that find no slot are left without a
    // formation.
    FormationRtype JoinPlayerFormation(CContentShipBase* ship, CContentShipBase* leader,
                                       Formation* formation)
    {
        CContentPlayerState const* const shipPlayer = FindContentPlayerStateByShip(ship->SpaceObjID);
        CContentPlayerState const* const leaderPlayer = FindContentPlayerStateByShip(leader->SpaceObjID);
        if (shipPlayer != nullptr && leaderPlayer != nullptr &&
            !shipPlayer->IsGroupMember(leaderPlayer->GetPlayerID()))
            return FORMATION_RTYPE_REFUSED;
        CContentShipBase const* const shipLeader = ship->GetFormationLeader();
        if (shipLeader != nullptr && shipLeader == leader->GetFormationLeader())
            return FORMATION_RTYPE_SELF;

        ShipFormationID const formationID = EnsureFormation(leader, formation);
        std::vector<CContentShipBase*> joining;
        if (shipLeader == ship && ship->GetFormationID() != NO_FORMATION_ID)
        {
            CollectFormationMembers(&joining, ship->GetFormationID());
            for (CContentShipBase* joiningShip : joining)
            {
                CContentShipBase* member =
                    joiningShip->GetSystem()->FindShip(joiningShip->SpaceObjID);
                if (member == nullptr || member->GetFormationID() == NO_FORMATION_ID)
                    continue;
                CancelDockingBehindLeader(member, member->GetFormationID());
                member->SetFormation(NO_FORMATION_ID, 0, nullptr);
            }
            // The leader takes the first free slot.
            std::partition(joining.begin(), joining.end(),
                           [ship](CContentShipBase* joiningShip) { return joiningShip == ship; });
        }
        else
        {
            joining.push_back(ship);
        }

        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, formationID);
        int const slotCount = (int)formation->Slots.size();
        for (CContentShipBase* joiningShip : joining)
        {
            int slot = 0;
            while (slot < slotCount && IsSlotTaken(members, slot))
                ++slot;
            if (slot < slotCount)
            {
                joiningShip->SetFormation(formationID, (unsigned int)slot, formation);
                members.push_back(joiningShip);
            }
            else if (joiningShip == ship)
            {
                return FORMATION_RTYPE_FULL;
            }
            ResetFormationState(joiningShip);
        }
        return FORMATION_RTYPE_OK;
    }
} // namespace

// With a player in multiplayer the formation is multiplayer_freighter, else freighter_basic.
// Retail: 0x06f66690
FormationRtype __cdecl HandleFormationRequest(WorldObjectID shipID,
                                              WorldObjectID leaderID, CSystemInfo* system)
{
    CContentShipBase* leader = system->FindShip(leaderID);
    if (leader == nullptr)
        return FORMATION_RTYPE_LEADER_NOT_FOUND;
    CContentShipBase* ship = system->FindShip(shipID);
    if (ship == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

    Formation* const multiplayerFreighter = FindFormation(CreateID("multiplayer_freighter"));
    Formation* const freighterBasic = FindFormation(CreateID("freighter_basic"));
    if (multiplayerFreighter == nullptr || freighterBasic == nullptr)
        return FORMATION_RTYPE_REFUSED;

    bool const hasPlayer = FindContentPlayerStateByShip(shipID) != nullptr ||
                           FindContentPlayerStateByShip(leaderID) != nullptr;
    if (hasPlayer && !pub::SinglePlayer())
        return JoinPlayerFormation(ship, leader, multiplayerFreighter);
    return JoinFormation(ship, leader, freighterBasic);
}

// Retail: 0x06f67440
int __cdecl CountNpcShipsNear(CSystemInfo const* system, SpaceObjPlacement const* placement,
                              float radius, float coneRange,
                              unsigned int const* classID)
{
    // Ahead of the placement.
    constexpr double CONE_HALF_ANGLE_RADIANS = 0.6108652334660292;
    float radiusSquare = (float)((double)radius * radius);
    int count = 0;
    for (CContentNpcShip const* ship : system->GetSpaceObjs())
    {
        if (ship->IsExcludedFromShipCount())
            continue;
        Vector position;
        ship->GetPosition(&position);
        double dx = (double)placement->Position.x - position.x;
        double dy = (double)placement->Position.y - position.y;
        double dz = (double)placement->Position.z - position.z;
        double distanceSquare = dz * dz + dy * dy + dx * dx;
        if (distanceSquare > radiusSquare)
        {
            if (coneRange <= 0.0f)
                continue;
            Vector const v = position - placement->Position;
            float vx = v.x;
            float vy = v.y;
            float vz = v.z;
            float vSquare = (float)((double)vz * vz +
                                               (double)vy * vy +
                                               (double)vx * vx);
            if (FastLength(vSquare) > coneRange)
                continue;
            float fx = -placement->Orientation.e[0][2];
            float fy = -placement->Orientation.e[1][2];
            float fz = -placement->Orientation.e[2][2];
            float fSquare = (float)((double)fz * fz +
                                               (double)fy * fy +
                                               (double)fx * fx);
            float dot = (float)((double)vz * fz +
                                           (double)vy * fy +
                                           (double)fx * vx);
            float vLength = (float)FastLength(vSquare);
            double fLength = FastLength(fSquare);
            double cosine = dot / (fLength * vLength);
            if (cosine < std::cos(CONE_HALF_ANGLE_RADIANS))
                continue;
        }
        if (classID != nullptr && !ship->HasClassID(*classID))
            continue;
        ++count;
    }
    return count;
}

// Retail: 0x06f66c80
void __cdecl PlaceFormationBlocks(std::list<ContentNpcShipParams>* blocks, Formation* formation,
                                  Transform const& placement)
{
    ShipFormationID formationID = AllocateFormationID();
    int slot = 0;
    for (ContentNpcShipParams& block : *blocks)
    {
        if (!formation->IsPlayerSlot(slot))
        {
            block.FormationSlot = (unsigned int)slot;
            block.FormationArch = formation;
            block.FormationID = formationID;
        }
        ++slot;
    }

    // A ship without a slot in the formation, such as one for a player slot, gets the place of
    // the ship before it.
    Vector slotPosition = {0.0f, 0.0f, 0.0f};
    Matrix slotOrientation;
    std::memset(&slotOrientation, 0, sizeof(slotOrientation));
    for (ContentNpcShipParams& block : *blocks)
    {
        formation->GetSlotTransform(block.FormationSlot, &slotPosition, &slotOrientation);

        block.Position = TransformPoint(placement, slotPosition);

        block.Orientation = MultiplyMatrices(placement.rotation, slotOrientation);
    }
}
