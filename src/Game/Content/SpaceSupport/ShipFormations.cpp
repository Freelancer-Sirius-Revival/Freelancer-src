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
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

// Vc6Sort gives ships with the same slot the same order as Freelancer 1.1.
// Retail: 0x06f66220
void __cdecl CollectFormationMembers(std::vector<CContentShipBase*>* out, unsigned int formationID)
{
    if (formationID == NO_FORMATION_ID)
        return;

    std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
    for (auto const& [systemID, system] : *systems)
    {
        std::list<CContentSpaceObj*> const& objects = system.GetSpaceObjs();
        for (CContentSpaceObj* object : objects)
        {
            CContentShipBase* ship = static_cast<CContentShipBase*>(object);
            if (ship->GetFormationID() == formationID)
                out->push_back(ship);
        }
    }

    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players = GetContentPlayerStates();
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
CContentShipBase* __cdecl FindFormationLeader(unsigned int formationID)
{
    std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
    for (auto const& [systemID, system] : *systems)
    {
        std::list<CContentSpaceObj*> const& objects = system.GetSpaceObjs();
        for (CContentSpaceObj* object : objects)
        {
            CContentShipBase* ship = static_cast<CContentShipBase*>(object);
            if (ship->GetFormationID() == formationID &&
                (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID))
                return ship;
        }

        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players = GetContentPlayerStates();
        for (auto const& [playerID, player] : players)
        {
            CContentShipBase* ship = player->GetShipObject();
            if (ship != nullptr && ship->GetFormationID() == formationID &&
                (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID))
                return ship;
        }
    }
    return nullptr;
}

// A follower whose leader does not exist gets no orders.
// Retail: 0x06f671a0
void __cdecl ResetFormationState(CContentShipBase* ship)
{
    unsigned int formationID = ship->GetFormationID();
    Vector offset = {0.0f, 0.0f, 0.0f};
    if (ship->GetFormation() != nullptr)
    {
        Vector slotPosition = ship->GetFormation()->GetSlotPosition(ship->GetFormationSlot());
        offset = slotPosition;
    }

    pub::AI::CSetPersonalityParams params;
    if (formationID != NO_FORMATION_ID && ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID)
    {
        CContentShipBase* leader = FindFormationLeader(formationID);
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
    unsigned int leaderID = formationID == NO_FORMATION_ID ? 0 : ship->SpaceObjID;
    pub::AI::UpdateFormationState(ship->SpaceObjID, leaderID, offset);
}

// When the leader leaves, the formation ends.
// Retail: 0x06f67090
void __cdecl RemoveFromFormation(CContentShipBase* ship)
{
    unsigned int formationID = ship->GetFormationID();
    if (FindFormationLeader(formationID) == ship)
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, formationID);
        for (int index = 0; index < (int)members.size(); ++index)
        {
            CContentShipBase* member = members[index];
            unsigned int memberID = member->SpaceObjID;
            CContentShipBase* live =
                static_cast<CContentShipBase*>(member->GetSystem()->FindShip(memberID));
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
void __cdecl ReleaseFormationMembers(CContentShipBase* ship, std::list<CContentShipBase*>* ships)
{
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (int index = 0; index < (int)members.size(); ++index)
    {
        CContentShipBase* member = members[index];
        unsigned int memberID = member->SpaceObjID;
        if (memberID == ship->SpaceObjID)
            continue;
        CContentPlayerState* player = FindContentPlayerStateByShip(&memberID);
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

    CContentShipBase* first = ships->front();
    if (first->GetFormationID() != NO_FORMATION_ID && first->IsNpcShip())
        ReleaseFormationMembers(first, ships);

    unsigned int formationID = AllocateFormationID();
    int slot = 0;
    for (CContentShipBase* ship : *ships)
    {
        unsigned int shipID = ship->SpaceObjID;
        if (FindContentPlayerStateByShip(&shipID) != nullptr)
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
        unsigned int shipID = ship->SpaceObjID;
        if (FindContentPlayerStateByShip(&shipID) == nullptr)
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
void __cdecl RelocateShip(unsigned int const* shipID, unsigned int const* systemID,
                          Vector const* position, Matrix const* orientation)
{
    pub::SpaceObj::Relocate(*shipID, *systemID, *position, *orientation);
    if (*systemID == 0)
        CancelShipDocking(*shipID, 0, false);
    UpdateDockQueues();
}

// Retail: 0x06f682c0
float __cdecl SetObjectAttitude(unsigned int objA, unsigned int objB, float lo, float hi)
{
    float result = NO_ATTITUDE;
    int repA;
    int const resultA = pub::SpaceObj::GetRep(objA, repA);
    int repB;
    int const resultB = pub::SpaceObj::GetRep(objB, repB);
    if (resultA != 0 || resultB != 0)
        return result;
    result = lo;
    if (!(lo == hi))
    {
        double const random = (double)rand() * (1.0 / 32768.0);
        result = (float)(random * ((double)hi - lo) + lo);
    }
    pub::Reputation::SetAttitude(repA, repB, result);
    return result;
}

// Without a player, and in single player, the formation is freighter_basic, and a ship takes a
// slot of its kind, for players or for NPCs. With a player in multiplayer it is
// multiplayer_freighter, and a leader brings his whole formation. members does not change while
// they join, so several of them get the same slot.
// Retail: 0x06f66690
FormationRtype __cdecl HandleFormationRequest(unsigned int const* shipID,
                                              unsigned int const* leaderID, CSystemInfo* system)
{
    CContentShipBase* leader = static_cast<CContentShipBase*>(system->FindShip(*leaderID));
    if (leader == nullptr)
        return FORMATION_RTYPE_LEADER_NOT_FOUND;
    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(*shipID));
    if (ship == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

    unsigned int leaderFormation = leader->GetFormationID();
    unsigned int const shipFormation = ship->GetFormationID();
    CContentShipBase* const shipLeader = ship->GetFormationLeader();
    CContentShipBase* const leaderLeader = leader->GetFormationLeader();
    CContentPlayerState* const shipPlayer = FindContentPlayerStateByShip(shipID);
    CContentPlayerState* const leaderPlayer = FindContentPlayerStateByShip(leaderID);
    bool const playerRules =
        !pub::SinglePlayer() && (shipPlayer != nullptr || leaderPlayer != nullptr);

    unsigned int formationName = CreateID("multiplayer_freighter");
    Formation* const multiplayerFreighter = FindFormation(&formationName);
    formationName = CreateID("freighter_basic");
    Formation* const freighterBasic = FindFormation(&formationName);
    if (multiplayerFreighter == nullptr || freighterBasic == nullptr)
        return FORMATION_RTYPE_REFUSED;

    if (!playerRules)
    {
        if (leaderFormation == NO_FORMATION_ID)
        {
            leaderFormation = AllocateFormationID();
            leader->SetFormation(leaderFormation, 0, freighterBasic);
            ResetFormationState(leader);
        }
        if (shipFormation == leaderFormation)
            return FORMATION_RTYPE_SELF;

        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, leaderFormation);
        CContentShipBase* const first = *members.data();
        if (first->GetFormationSlot() != 0 && first->GetFormationID() != NO_FORMATION_ID)
            return FORMATION_RTYPE_REFUSED;

        CContentPlayerState* const player = FindContentPlayerStateByShip(shipID);
        unsigned int dockTargetID = 0;
        unsigned int firstID = first->SpaceObjID;
        int dockIndex = 0;
        GetShipDockingTarget(&firstID, &dockTargetID, &dockIndex, nullptr);
        if (IsSetID(dockTargetID))
        {
            unsigned int targetType = 0;
            pub::SpaceObj::GetType(dockTargetID, targetType);
            if (player != nullptr)
            {
                unsigned int playerID = player->GetPlayerID();
                if (IsContentGateLocked(&playerID, &dockTargetID) ||
                    (targetType & (OBJ_DOCKING_RING | OBJ_STATION)) != 0)
                    return FORMATION_RTYPE_DOCK_TARGET_LOCKED;
            }
        }

        Formation* const formation = first->GetFormation();
        int const slotCount = (int)formation->Slots.size();
        for (int slot = 0; slot < slotCount; ++slot)
        {
            bool taken = false;
            for (CContentShipBase* member : members)
            {
                if (member->GetFormationSlot() == (unsigned int)slot)
                {
                    taken = true;
                    break;
                }
            }
            if (taken)
                continue;
            bool const playerShip = FindContentPlayerStateByShip(shipID) != nullptr;
            bool const playerSlot = formation->IsPlayerSlot(slot);
            if (playerShip != playerSlot)
                continue;
            ship->SetFormation(first->GetFormationID(), (unsigned int)slot, formation);
            return FORMATION_RTYPE_OK;
        }
        return FORMATION_RTYPE_FULL;
    }

    if (shipPlayer != nullptr && leaderPlayer != nullptr &&
        !shipPlayer->IsGroupMember(leaderPlayer->GetPlayerID()))
        return FORMATION_RTYPE_REFUSED;
    if (shipLeader != nullptr && shipLeader == leaderLeader)
        return FORMATION_RTYPE_SELF;

    formationName = CreateID("multiplayer_freighter");
    Formation* const formation = FindFormation(&formationName);
    if (leaderFormation == NO_FORMATION_ID)
    {
        leaderFormation = AllocateFormationID();
        leader->SetFormation(leaderFormation, 0, formation);
        ResetFormationState(leader);
    }

    std::vector<CContentShipBase*> joining;
    if (shipLeader == ship && shipFormation != NO_FORMATION_ID)
    {
        CollectFormationMembers(&joining, shipFormation);
        for (CContentShipBase* joiningShip : joining)
        {
            unsigned int const memberID = joiningShip->SpaceObjID;
            CContentShipBase* member =
                static_cast<CContentShipBase*>(joiningShip->GetSystem()->FindShip(memberID));
            if (member == nullptr || member->GetFormationID() == NO_FORMATION_ID)
                continue;
            CancelDockingBehindLeader(member, member->GetFormationID());
            member->SetFormation(NO_FORMATION_ID, 0, nullptr);
        }
    }
    else
    {
        joining.push_back(ship);
    }

    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, leaderFormation);
    int const slotCount = (int)formation->Slots.size();
    for (CContentShipBase* joiningShip : joining)
    {
        int slot = 0;
        if (slotCount <= 0)
            return FORMATION_RTYPE_FULL;
        for (;;)
        {
            bool taken = false;
            for (CContentShipBase* formationMember : members)
            {
                if (formationMember->GetFormationSlot() == (unsigned int)slot)
                {
                    taken = true;
                    break;
                }
            }
            if (!taken)
                break;
            ++slot;
            if (slot >= slotCount)
                return FORMATION_RTYPE_FULL;
        }
        joiningShip->SetFormation(leaderFormation, (unsigned int)slot, formation);
        ResetFormationState(joiningShip);
    }
    return FORMATION_RTYPE_OK;
}

// Retail: 0x06f67440
int __cdecl CountNpcShipsNear(CSystemInfo* system, SpaceObjPlacement const* placement,
                              float const* radius, float const* coneRange,
                              unsigned int const* classID)
{
    // Ahead of the placement.
    constexpr double CONE_HALF_ANGLE_RADIANS = 0.6108652334660292;
    float radiusSquare = (float)((double)(*radius) * *radius);
    int count = 0;
    for (CContentSpaceObj* object : system->GetSpaceObjs())
    {
        CContentNpcShip* ship = static_cast<CContentNpcShip*>(object);
        if (ship->IsExcludedFromShipCount())
            continue;
        Vector position;
        ship->GetPosition(&position);
        double dx = (double)placement->Position.x - position.x;
        double dy = (double)placement->Position.y - position.y;
        double dz = (double)placement->Position.z - position.z;
        double distanceSquare = dz * dz + dy * dy + dx * dx;
        if (!(distanceSquare <= radiusSquare))
        {
            if (!(*coneRange > 0.0f))
                continue;
            Vector const v = SubtractVectors(position, placement->Position);
            float vx = v.x;
            float vy = v.y;
            float vz = v.z;
            float vSquare = (float)((double)vz * vz +
                                               (double)vy * vy +
                                               (double)vx * vx);
            if (!(FastReciprocalSqrt(vSquare) * vSquare <= *coneRange))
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
            float vLength = (float)(FastReciprocalSqrt(vSquare) * vSquare);
            double fLength = FastReciprocalSqrt(fSquare) * fSquare;
            double cosine = dot / (fLength * vLength);
            if (!(std::cos(CONE_HALF_ANGLE_RADIANS) <= cosine))
                continue;
        }
        if (classID != nullptr && !ship->HasClassID(classID))
            continue;
        ++count;
    }
    return count;
}

// Retail: 0x06f66c80
void __cdecl PlaceFormationBlocks(std::list<CContentNpcShipParams>* blocks, Formation* formation,
                                  Transform const* placement)
{
    unsigned int formationID = AllocateFormationID();
    int slot = 0;
    for (CContentNpcShipParams& block : *blocks)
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
    for (CContentNpcShipParams& block : *blocks)
    {
        formation->GetSlotTransform(block.FormationSlot, &slotPosition, &slotOrientation);

        block.Position = TransformPoint(*placement, slotPosition);

        block.Orientation = MultiplyMatrices(placement->rotation, slotOrientation);
    }
}
