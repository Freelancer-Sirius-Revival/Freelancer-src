// The mission object's snapshot and save: what is written to a savegame for a mission, and
// how it is read back.
//
// This is the snapshot and save part of the mission object class (the rest is MissionObject.cpp,
// MissionObjectSpawn.cpp and MissionObjectLoad.cpp).
//
// Retail: Content.dll.

#include "MissionObject.h"

#include "Core/ContentPlayerState.h"
#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Encounters/Formations.h"
#include "Guides/GuidesInternal.h"     // CFLineGuide: the save prints the guide's line
#include "MissionObjList.h"
#include "NPCs/ContentNpcShip.h"
#include "ObjListDirective.h"
#include "Encounters/RandomEncounters.h"
#include "Universe/SystemInfo.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The rotation copied as one block.
    void CopyRotation(Matrix* dest, Matrix const* source)
    {
        *dest = *source;
    }

    // The hit point read: the current value truncated.
    int ReadHitPoints(CContentNpcShip const* npc)
    {
        float current = 0.0f;
        float maximum = 0.0f;
        unsigned int objID = npc->SpaceObjID;
        pub::SpaceObj::GetHealth(objID, current, maximum);
        return (int)current;
    }

    // SnapshotVibeInfos's filter: the NPC's Longevity is exactly NO_LONGEVITY, or it carries
    // "Mission_Random_Encounter".
    bool IsVibeParty(CContentNpcShip const* npc)
    {
        if (npc->Longevity == NO_LONGEVITY)
            return true;
        return npc->HasLabel(ID_MISSION_RANDOM_ENCOUNTER);
    }

    // The ship takes the NPC's guide, then the guide's SetShip with null. The result is not
    // null-tested.
    void TakeGuide(CMissionShip* ship, CContentGuide* guide)
    {
        if (ship->Guide.Pointer != guide)
        {
            if (ship->Guide.Pointer != nullptr)
                ship->Guide.Pointer->Release();
            ship->Guide = guide;
            if (guide != nullptr)
                guide->AddRef();
        }
        ship->Guide.Pointer->SetShip(nullptr);
    }

    // target takes a copy of the NPC's directive list.
    void TakeDirectives(MissionDirectiveList* target, CContentNpcShip const* npc)
    {
        MissionDirectiveList copied;
        copied.Items = npc->CopyDirectives();
        *target = copied;
    }

    // The NPC's position and orientation into out.
    void ReadPlacement(CContentNpcShip const* npc, Transform* out)
    {
        Vector position;
        npc->GetPosition(&position);
        out->translation = position;
        Matrix orientation;
        npc->GetOrientation(&orientation);
        CopyRotation(&out->rotation, &orientation);
    }

    // The record takes the NPC's position and orientation.
    void ReadGroupPlacement(CContentNpcShip const* npc, MissionShipGroup* group)
    {
        npc->GetPosition(&group->Position);
        Matrix orientation;
        npc->GetOrientation(&orientation);
        CopyRotation(&group->Orientation, &orientation);
    }

    // The nine rotation floats as doubles, in memory order.
    void PrintOrientation(FILE* file, Matrix const* rotation)
    {
        std::fprintf(file, "orientation = %f,%f,%f, %f,%f,%f, %f,%f,%f\n",
                     (double)rotation->e[0][0], (double)rotation->e[0][1],
                     (double)rotation->e[0][2], (double)rotation->e[1][0],
                     (double)rotation->e[1][1], (double)rotation->e[1][2],
                     (double)rotation->e[2][0], (double)rotation->e[2][1],
                     (double)rotation->e[2][2]);
    }

    // A ship with a guide writes the guide's [MetaBehavior] line (CFLineGuide's line; only the
    // goto / dock guides a [MetaBehavior] gives have one), printed with "%s", so a '%' in the
    // text is written as is. A ship without one writes its directives under [MObjective].
    void SaveGuideOrDirectives(FILE* file, CContentGuide* guide, MissionDirectiveList const* directives)
    {
        if (guide != nullptr)
        {
            std::fprintf(file, "\n[MetaBehavior]\n");
            std::fprintf(file, "%s", static_cast<CFLineGuide*>(guide)->GetLine().Data);
            return;
        }
        if (directives->Items.empty())
            return;
        std::fprintf(file, "\n[MObjective]\n");
        for (CObjListDirective* directive : directives->Items)
            directive->Save(file);
    }
} // namespace

// Retail: 0x06f68360
bool __cdecl GetSpaceObjAttitude(unsigned int fromID, unsigned int toID, float* outAttitude)
{
    int fromRep = 0;
    int toRep = 0;
    pub::SpaceObj::GetRep(fromID, fromRep);
    pub::SpaceObj::GetRep(toID, toRep);
    return pub::Reputation::GetAttitude(fromRep, toRep, *outAttitude) == 0;
}

// The template of SnapshotMissionObjects.
MissionRandEncRespawn::MissionRandEncRespawn()
    : FormationRef(NO_FORMATION_ID)
    , Count(0)
    , Guide(nullptr)
    , Priority(0)
    , HitPoints(-1)
{
    EncounterID.Clear();
    TransformSetIdentity(Placement);
}

// Per record, first its nickname, then each ship's.
// Retail: 0x06f15790
MissionShipGroup* CMissionObject::FindMissionShipGroup(FixedString<0x30> const* nickname)
{
    for (MissionShipGroup& group : MissionShips)
    {
        if (_stricmp(group.Nickname.Data, nickname->Data) == 0)
            return &group;
        for (CMissionShip& ship : group.Ships)
        {
            if (_stricmp(ship.Nickname.Data, nickname->Data) == 0)
                return &group;
        }
    }
    return nullptr;
}

// Retail: 0x06f22f50
bool CMissionObject::IsShipBeforeInFormation(CMissionShip const* a, CMissionShip const* b)
{
    CContentNpcShip* npcA = FindNpcByName(&a->Nickname);
    CContentNpcShip* npcB = FindNpcByName(&b->Nickname);
    if (npcA == nullptr || npcB == nullptr)
        return false;
    return (int)npcA->GetFormationSlot() < (int)npcB->GetFormationSlot();
}

namespace
{
    void SaveShipOrders(CMissionShip& ship, CContentNpcShip* npc)
    {
        if (npc->GetGuide() != nullptr)
        {
            TakeGuide(&ship, npc->GetGuide());
            return;
        }
        ship.InitObjectives.ID = ID_LOCAL_OBJECTIVE;
        TakeDirectives(&ship.Directives, npc);
    }

    // Encounter records borrow the guide and detach it from the live ship.
    void SaveEncounterOrders(MissionRandEncRespawn& record, CContentNpcShip* npc)
    {
        record.HitPoints = ReadHitPoints(npc);
        if (npc->GetGuide() != nullptr)
        {
            record.Guide = npc->GetGuide();
            npc->GetGuide()->SetShip(nullptr);
        }
        else
            TakeDirectives(&record.Directives, npc);
    }
} // namespace

// Ships in another system keep the scripted placement. Ships in transit arrive at the gate.
void CMissionObject::SaveShipPlacement(MissionShipGroup& group, CContentNpcShip* npc, CSystemInfo* npcSystem,
                                       CSystemInfo* playerSystem, bool jumper)
{
    if (npcSystem == nullptr)
    {
        if (jumper)
            group.ArrivalObjID = JumpGateID;
    }
    else if (playerSystem != nullptr && npcSystem->GetSystemID() == playerSystem->GetSystemID())
        ReadGroupPlacement(npc, &group);
}

void CMissionObject::SnapshotSingleShip(CContentNpcShip* npc, CSystemInfo* playerSystem)
{
    MissionShipGroup* group = FindMissionShipGroup(&npc->Nickname);
    if (group == nullptr)
        return;
    RespawnShips.push_back(*group);
    MissionShipGroup& copy = RespawnShips.back();
    CSystemInfo* npcSystem = npc->GetSystem();
    if (npc->GetFormation() != nullptr)
        copy.Formation = npc->GetFormation()->Nickname;
    CMissionShip* ship = FindMissionShip(&npc->Nickname);
    ship->Priority = npc->GetPriority();
    ship->HitPoints = ReadHitPoints(npc);
    SaveShipPlacement(copy, npc, npcSystem, playerSystem, ship->Jumper);

    // Re-read the ship after clearing the template's list.
    copy.Ships.clear();
    CMissionShip* savedShip = FindMissionShip(&npc->Nickname);
    if (savedShip == nullptr)
        return;
    savedShip->HitPoints = ReadHitPoints(npc);
    copy.Ships.push_back(*savedShip);
    SaveShipOrders(copy.Ships.front(), npc);
}

void CMissionObject::SnapshotEncounterShip(CContentNpcShip* npc)
{
    // A random-encounter ship: the first [MsnRandEnc] whose id it carries.
    std::list<MissionRandEnc>::iterator encIt = RandEncs.begin();
    for (; encIt != RandEncs.end(); ++encIt)
    {
        if (npc->HasLabel(encIt->NicknameID.ID))
            break;
    }
    if (encIt == RandEncs.end())
        return;

    // Every record of the ship's formation group counts it.
    bool found = false;
    for (MissionRandEncRespawn& record : RandEncRespawns)
    {
        if (record.FormationRef != npc->GetFormationID())
            continue;
        ++record.Count;
        found = true;
        // A copy of the ship's class ids, alive to the end of the iteration; the choice is a
        // temporary pushed and destroyed at once.
        std::vector<unsigned int> classes(npc->GetClassIDs());
        {
            RandEncShipChoice const choice{classes, 1.0f};
            record.Choices.push_back(choice);
        }
        record.Names.push_back(npc->Nickname);
        if (npc->GetFormationSlot() != 0 && npc->GetFormationID() != NO_FORMATION_ID)
            continue;
        ReadPlacement(npc, &record.Placement);
        record.Priority = npc->GetPriority();
        SaveEncounterOrders(record, npc);
    }
    if (found)
        return;

    // A new record for the group.
    MissionRandEncRespawn record;
    record.EncounterID = encIt->NicknameID;
    record.FormationRef = npc->GetFormationID();
    record.Priority = npc->GetPriority();
    record.Count = 1;
    // The class-id copy outlives the record's push.
    std::vector<unsigned int> classes(npc->GetClassIDs());
    {
        RandEncShipChoice const choice{classes, 1.0f};
        record.Choices.push_back(choice);
    }
    record.Names.push_back(npc->Nickname);
    if (npc->GetFormationSlot() == 0 || npc->GetFormationID() == NO_FORMATION_ID)
    {
        ReadPlacement(npc, &record.Placement);
        SaveEncounterOrders(record, npc);
    }
    RandEncRespawns.push_back(record);
}

void CMissionObject::SnapshotFormation(FormationNpcs const& formationNpcs, unsigned int formationRef,
                                       CSystemInfo* playerSystem)
{
    RespawnShips.push_back(MissionShipGroup());
    MissionShipGroup& dest = RespawnShips.back();
    std::vector<CMissionShip> ships;
    MissionShipGroup* group = nullptr;
    auto const range = formationNpcs.equal_range(formationRef);
    for (FormationNpcs::const_iterator it = range.first; it != range.second; ++it)
    {
        CContentNpcShip* npc = it->second;
        // A random-encounter ship ends the walk.
        if (npc->HasLabel(ID_MISSION_RANDOM_ENCOUNTER))
            break;
        CMissionShip* ship = FindMissionShip(&npc->Nickname);
        if (ship == nullptr)
            continue;
        ship->Priority = npc->GetPriority();
        ship->HitPoints = ReadHitPoints(npc);
        if (npc->GetFormationSlot() != 0 && npc->GetFormationID() != NO_FORMATION_ID)
        {
            ships.push_back(*ship);
            continue;
        }
        // The leader's [MsnShip] record is copied over the new one; none: the record stays
        // empty.
        group = FindMissionShipGroup(&npc->Nickname);
        if (group == nullptr)
        {
            break;
        }
        dest = *group;
        if (npc->GetFormation() != nullptr)
            dest.Formation = npc->GetFormation()->Nickname;
        CSystemInfo* npcSystem = npc->GetSystem();
        SaveShipPlacement(dest, npc, npcSystem, playerSystem, ship->Jumper);
        // The first ship encountered gets the orders, even if the leader was encountered later.
        ships.push_back(*ship);
        SaveShipOrders(ships.front(), npc);
    }
    if (group != nullptr)
        dest.Ships = ships;
    // Sorted by formation slot. The slots of one group's live ships are distinct, so the
    // order does not depend on the sort algorithm.
    std::sort(dest.Ships.begin(), dest.Ships.end(),
              [this](CMissionShip const& a, CMissionShip const& b)
              {
                  return IsShipBeforeInFormation(&a, &b);
              });
}

// Rebuild the respawn lists for saving or leaving space. Detach guides from live ships
// and preserve formation order before recording attitudes.
// Retail: 0x06f130b0
void CMissionObject::SnapshotMissionObjects()
{
    RespawnShips.clear();
    RandEncRespawns.clear();
    RespawnSolars.clear();

    // Formation ref -> NPC, and the refs in first-seen order.
    FormationNpcs formationNpcs;
    std::list<unsigned int> formationRefs;
    CSystemInfo* playerSystem = nullptr;
    if (FindContentPlayerState(PlayerID) != nullptr)
        playerSystem = PlayerState->GetSystemRecord();

    for (auto const& [npcID, npc] : NpcObjects)
    {
        if (npc->HasLabel(ID_MISSION_RANDOM_ENCOUNTER))
        {
            SnapshotEncounterShip(npc);
            continue;
        }
        if (!(npc->Longevity == NO_LONGEVITY))
            continue;
        unsigned int const formationRef = npc->GetFormationID();
        if (formationRef == NO_FORMATION_ID)
        {
            SnapshotSingleShip(npc, playerSystem);
            continue;
        }

        formationNpcs.insert(std::make_pair(formationRef, npc));
        if (std::find(formationRefs.begin(), formationRefs.end(), formationRef) == formationRefs.end())
            formationRefs.push_back(formationRef);
    }

    // The save file lists formations in first-seen order, independent of formation ID.
    for (unsigned int formationRef : formationRefs)
        SnapshotFormation(formationNpcs, formationRef, playerSystem);

    for (MissionSolar const& solar : MissionSolars)
    {
        if (playerSystem == nullptr)
            continue;
        if (playerSystem->GetSystemID() != solar.SystemID)
            continue;
        if (solar.SpawnState != MISSION_OBJECT_SPAWNED)
            continue;
        RespawnSolars.push_back(solar.Nickname);
    }

    SnapshotVibeInfos();
}

// The label rows have RepA / RepB zero (only read for an empty name).
// Retail: 0x06f11ff0
void CMissionObject::SnapshotVibeInfos()
{
    VibeInfos.clear();
    if (FindContentPlayerState(PlayerID) == nullptr)
        return;
    CSystemInfo* playerSystem = PlayerState->GetSystemRecord();
    if (playerSystem == nullptr)
        return;

    for (auto const& [npcID, npc] : NpcObjects)
    {
        if (!IsVibeParty(npc))
            continue;

        // Towards the player.
        if (FindContentPlayerState(PlayerID) != nullptr)
        {
            int npcRep = 0;
            int playerRep = 0;
            float attitude = 0.0f;
            pub::SpaceObj::GetRep(npcID, npcRep);
            pub::Player::GetRep(PlayerID, playerRep);
            pub::Reputation::GetAttitude(npcRep, playerRep, attitude);
            MissionVibeInfo row = {};
            row.ObjectA = npc->Nickname;
            row.ObjectB = PLAYER_LABEL;
            row.Attitude = attitude;
            VibeInfos.push_back(row);
        }

        // Towards every NPC of the same filter (itself included).
        for (auto const& [otherID, other] : NpcObjects)
        {
            if (!IsVibeParty(other))
                continue;
            float attitude = 0.0f;
            if (!GetSpaceObjAttitude(npcID, otherID, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.ObjectA = npc->Nickname;
            row.ObjectB = other->Nickname;
            row.Attitude = attitude;
            VibeInfos.push_back(row);
        }

        // Towards every spawned solar of the player's system.
        for (MissionSolar const& solar : MissionSolars)
        {
            if (playerSystem->GetSystemID() != solar.SystemID)
                continue;
            if (solar.SpawnState != MISSION_OBJECT_SPAWNED)
                continue;
            float attitude = 0.0f;
            if (!GetSpaceObjAttitude(npcID, solar.SpaceObjID, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.ObjectA = npc->Nickname;
            row.ObjectB = solar.Nickname;
            row.Attitude = attitude;
            VibeInfos.push_back(row);
        }

        // Both ways with every SolarReps reputation.
        int npcRep = -1;
        pub::SpaceObj::GetRep(npcID, npcRep);
        for (int solarRep : SolarReps)
        {
            // {"", npc, rep, -1}: the reputation towards the NPC.
            MissionVibeInfo towards = {};
            towards.RepA = solarRep;
            towards.RepB = -1;
            towards.ObjectB = npc->Nickname.Data;
            pub::Reputation::GetAttitude(solarRep, npcRep, towards.Attitude);
            VibeInfos.push_back(towards);

            // {npc, "", -1, rep}: the NPC towards the reputation.
            MissionVibeInfo from = {};
            from.RepA = -1;
            from.RepB = solarRep;
            from.ObjectA = npc->Nickname.Data;
            pub::Reputation::GetAttitude(npcRep, solarRep, from.Attitude);
            VibeInfos.push_back(from);
        }
    }

    // Every spawned solar of the player's system.
    for (MissionSolar const& solar : MissionSolars)
    {
        if (playerSystem->GetSystemID() != solar.SystemID)
            continue;
        if (solar.SpawnState != MISSION_OBJECT_SPAWNED)
            continue;

        // Towards the player.
        if (FindContentPlayerState(PlayerID) != nullptr)
        {
            int solarRep = 0;
            int playerRep = 0;
            float attitude = 0.0f;
            pub::SpaceObj::GetRep(solar.SpaceObjID, solarRep);
            pub::Player::GetRep(PlayerID, playerRep);
            pub::Reputation::GetAttitude(solarRep, playerRep, attitude);
            MissionVibeInfo row = {};
            row.ObjectA = solar.Nickname;
            row.ObjectB = PLAYER_LABEL;
            row.Attitude = attitude;
            VibeInfos.push_back(row);
        }

        // Towards every NPC of the filter.
        for (auto const& [npcID, npc] : NpcObjects)
        {
            if (!IsVibeParty(npc))
                continue;
            float attitude = 0.0f;
            if (!GetSpaceObjAttitude(solar.SpaceObjID, npcID, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.ObjectA = solar.Nickname;
            row.ObjectB = npc->Nickname;
            row.Attitude = attitude;
            VibeInfos.push_back(row);
        }

        // Towards every spawned solar of the player's system (itself included).
        for (MissionSolar const& other : MissionSolars)
        {
            if (playerSystem->GetSystemID() != other.SystemID)
                continue;
            if (other.SpawnState != MISSION_OBJECT_SPAWNED)
                continue;
            float attitude = 0.0f;
            if (!GetSpaceObjAttitude(solar.SpaceObjID, other.SpaceObjID, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.ObjectA = solar.Nickname;
            row.ObjectB = other.Nickname;
            row.Attitude = attitude;
            VibeInfos.push_back(row);
        }

        // Both ways with every SolarReps reputation.
        int solarRep = -1;
        pub::SpaceObj::GetRep(solar.SpaceObjID, solarRep);
        for (int otherSolarRep : SolarReps)
        {
            // {"", solar, rep, -1}.
            MissionVibeInfo towards = {};
            towards.RepA = otherSolarRep;
            towards.RepB = -1;
            towards.ObjectB = solar.Nickname.Data;
            pub::Reputation::GetAttitude(otherSolarRep, solarRep, towards.Attitude);
            VibeInfos.push_back(towards);

            // {solar, "", -1, rep}.
            MissionVibeInfo from = {};
            from.RepA = -1;
            from.RepB = otherSolarRep;
            from.ObjectA = solar.Nickname.Data;
            pub::Reputation::GetAttitude(solarRep, otherSolarRep, from.Attitude);
            VibeInfos.push_back(from);
        }
    }

    // Every SolarReps reputation towards the player.
    int playerRep = -1;
    pub::Player::GetRep(PlayerID, playerRep);
    for (int solarRep : SolarReps)
    {
        MissionVibeInfo row = {};
        row.RepA = solarRep;
        row.RepB = -1;
        row.ObjectB = PLAYER_LABEL.Data;
        pub::Reputation::GetAttitude(solarRep, playerRep, row.Attitude);
        VibeInfos.push_back(row);
    }
}

// A named party's reputation is GetRep of its label's object (GetLabelObjectID), an
// unnamed one is the row's own.
// Retail: 0x06f12c10
void CMissionObject::ApplyVibeInfos()
{
    for (MissionVibeInfo const& vibe : VibeInfos)
    {
        int repA = -1;
        int repB = -1;
        if (vibe.ObjectA.Length != 0)
            pub::SpaceObj::GetRep(GetLabelObjectID(&vibe.ObjectA), repA);
        else
            repA = vibe.RepA;
        if (vibe.ObjectB.Length != 0)
            pub::SpaceObj::GetRep(GetLabelObjectID(&vibe.ObjectB), repB);
        else
            repB = vibe.RepB;
        pub::Reputation::SetAttitude(repA, repB, vibe.Attitude);
    }
}

// Write each guide or directive list before its ship. The following wing takes all pending ships.
// Retail: 0x06f0ff90
void CMissionObject::SaveMission(FILE* file)
{
    for (MissionShipGroup const& group : RespawnShips)
    {
        // The ship names, written after the record.
        std::list<FixedString<0x30>> names;
        for (CMissionShip const& ship : group.Ships)
        {
            FixedString<0x30> name;
            name = ship.Nickname.Data;
            names.push_back(name);

            SaveGuideOrDirectives(file, ship.Guide.Pointer, &ship.Directives);
            std::fprintf(file, "\n[MsnShipSave]\n");
            std::fprintf(file, "nickname = %s\n", ship.Nickname.Data);
            std::fprintf(file, "npc = %u\n", ship.NpcID.ID);
            std::fprintf(file, "random_name = %d\n", ship.RandomName ? 1 : 0);
            std::fprintf(file, "ol_priority = %d\n", ship.Priority);
            std::fprintf(file, "jumper = %d\n", (int)ship.Jumper);
            std::fprintf(file, "original_jump_flag = %d\n", (int)ship.OriginalJumpFlag);
            std::fprintf(file, "hit_pts = %d\n", ship.HitPoints);
            std::fprintf(file, "radius = %f\n", (double)ship.Radius);
            for (unsigned int labelID : ship.LabelIDs)
                std::fprintf(file, "label = %u\n", labelID);
        }

        std::fprintf(file, "\n[MsnWingSave]\n");
        std::fprintf(file, "nickname = %s\n", group.Nickname.Data);
        if (!IsSetID(group.ArrivalObjID))
        {
            std::fprintf(file, "position = %f, %f, %f\n", (double)group.Position.x,
                         (double)group.Position.y,
                         (double)group.Position.z);
            PrintOrientation(file, &group.Orientation);
        }
        else
        {
            std::fprintf(file, "arrival_obj = %u\n", group.ArrivalObjID);
        }
        std::fprintf(file, "formation = %u\n", group.Formation.ID);
        for (FixedString<0x30> const& name : names)
            std::fprintf(file, "ship = %s\n", name.Data);
    }

    for (MissionRandEncRespawn const& record : RandEncRespawns)
    {
        SaveGuideOrDirectives(file, record.Guide, &record.Directives);
        std::fprintf(file, "\n[MsnRandEncSave]\n");
        std::fprintf(file, "rand_enc_owner = %u\n", record.EncounterID.ID);
        std::fprintf(file, "position = %f, %f, %f\n",
                     (double)record.Placement.translation.x,
                     (double)record.Placement.translation.y,
                     (double)record.Placement.translation.z);
        PrintOrientation(file, &record.Placement.rotation);
        std::fprintf(file, "num_ships = %d\n", record.Count);
        std::fprintf(file, "ol_priority = %d\n", record.Priority);
        std::fprintf(file, "hit_pts = %d\n", record.HitPoints);
        for (RandEncShipChoice const& choice : record.Choices)
        {
            std::fprintf(file, "ship_type = ");
            for (unsigned int classID : choice.ShipClasses)
                std::fprintf(file, "%u, ", classID);
            std::fprintf(file, "END\n");
        }
        std::fprintf(file, "names = ");
        for (FixedString<0x30> const& name : record.Names)
            std::fprintf(file, "%s, ", name.Data);
        std::fprintf(file, "END\n");
    }

    if (!RespawnSolars.empty())
        std::fprintf(file, "\n[MsnSolarSave]\n");
    for (FixedString<0x30> const& solarName : RespawnSolars)
        std::fprintf(file, "solar_name = %s\n", solarName.Data);

    if (!MarkObjNames.empty())
        std::fprintf(file, "\n[MarkObj]\n");
    for (FixedString<0x30> const& markedName : MarkObjNames)
        std::fprintf(file, "name = %s\n", markedName.Data);

    if (!Invulnerables.empty())
        std::fprintf(file, "\n[Invulnerables]\n");
    for (MissionInvulnerable const& invulnerable : Invulnerables)
        std::fprintf(file, "invulnerable = %s, %f, %d\n", invulnerable.Nickname.Data,
                     (double)invulnerable.MaxHPLoss, invulnerable.PlayerCanDamage ? 1 : 0);

    if (!DecloakedNames.empty())
        std::fprintf(file, "\n[Decloaked]\n");
    for (FixedString<0x30> const& decloakedName : DecloakedNames)
        std::fprintf(file, "decloaked= %s\n", decloakedName.Data);

    // An empty name is written "empty".
    if (!VibeInfos.empty())
    {
        std::fprintf(file, "\n[MsnVibeInfo]\n");
        for (MissionVibeInfo const& vibe : VibeInfos)
        {
            char const* nameB = vibe.ObjectB.Length != 0 ? vibe.ObjectB.Data : "empty";
            char const* nameA = vibe.ObjectA.Length != 0 ? vibe.ObjectA.Data : "empty";
            std::fprintf(file, "vibe = %s, %s, %u, %u, %f\n", nameA, nameB,
                         (unsigned int)vibe.RepA,
                         (unsigned int)vibe.RepB,
                         (double)vibe.Attitude);
        }
    }

    // The first player's objectives.
    SaveNNObjectives(file, &GetFirstPlayer()->GetObjectives());
}

// Save encounter settings separately from the formations already in space.
// Retail: 0x06f11f70
void CMissionObject::SaveRandEncs(FILE* file)
{
    for (MissionRandEnc const& encounter : RandEncs)
    {
        std::fprintf(file, "[RandomEncounter]\n");
        std::fprintf(file, "nickname = %s\n", encounter.Nickname.Data);
        std::fprintf(file, "enabled = %d, %d\n", encounter.Enabled ? 1 : 0, encounter.NpcCount);
        encounter.Params->Dump(file);
        std::fprintf(file, "\n");
    }
}

// Helpers local to this file.
namespace
{
    // The nine "orientation" floats (values 0..8) in memory order.
    void ReadOrientation(INIReader* reader, Matrix* out)
    {
        Matrix read;
        read.e[0][0] = reader->GetValueFloat(0);
        read.e[0][1] = reader->GetValueFloat(1);
        read.e[0][2] = reader->GetValueFloat(2);
        read.e[1][0] = reader->GetValueFloat(3);
        read.e[1][1] = reader->GetValueFloat(4);
        read.e[1][2] = reader->GetValueFloat(5);
        read.e[2][0] = reader->GetValueFloat(6);
        read.e[2][1] = reader->GetValueFloat(7);
        read.e[2][2] = reader->GetValueFloat(8);
        *out = read;
    }

    // The terminator of the save's "END"-terminated lists (case-sensitive).
    bool IsEndMarker(char const* value)
    {
        FixedString<0x40> text;
        text = value;
        return text == "END";
    }
} // namespace
namespace
{
    void ReadSavedNames(INIReader* reader, const char* key, std::list<FixedString<0x30>>& names)
    {
        while (reader->ReadValue())
        {
            if (!reader->IsValue(key))
                continue;
            FixedString<0x30> name;
            name = reader->GetValueString(0);
            names.push_back(name);
        }
    }
} // namespace

// Each ship consumes the preceding objectives and meta behavior. A guide supersedes directives.
void CMissionObject::LoadSavedShip(INIReader* reader, std::vector<CMissionShip>& pendingShips,
                                   MissionDirectiveList& objectiveList, MissionMetaBehaviorList& metaList)
{
    CMissionShip ship;
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
            ship.Nickname = reader->GetValueString(0);
        else if (reader->IsValue("npc"))
            ship.NpcID.ID = (unsigned int)reader->GetValueInt(0);
        else if (reader->IsValue("random_name"))
            ship.RandomName = reader->GetValueBool(0);
        else if (reader->IsValue("jumper"))
            ship.Jumper = reader->GetValueBool(0);
        else if (reader->IsValue("original_jump_flag"))
            ship.OriginalJumpFlag = reader->GetValueBool(0);
        else if (reader->IsValue("label"))
            ship.LabelIDs.push_back((unsigned int)reader->GetValueInt(0));
        else if (reader->IsValue("ol_priority"))
            ship.Priority = reader->GetValueInt(0);
        else if (reader->IsValue("hit_pts"))
            ship.HitPoints = reader->GetValueInt(0);
        else if (reader->IsValue("radius"))
            ship.Radius = reader->GetValueFloat(0);
    }
    // The pending [MObjective] directives.
    ship.InitObjectives.ID = ID_LOCAL_OBJECTIVE;
    ship.Directives = objectiveList;
    // With a [MetaBehavior] loaded, the guide of its first object instead.
    if (!metaList.Items.empty())
    {
        ship.Directives.Clear();
        ship.InitMetaBehavior.ID = ID_LOCAL_OBJECTIVE;
        CreateGuide(metaList.Items.front(), &ship.Guide.Pointer);
    }
    // The slot waits for its [MsnWingSave]. The directives are dropped and the meta list is
    // emptied (the save writer writes one [MetaBehavior] before each ship). The original clears
    // only the objective list, so every later ship gets a guide from the first [MetaBehavior]
    // of the file.
    pendingShips.push_back(ship);
    objectiveList.Clear();
    for (CMetaBehavior* behavior : metaList.Items)
        behavior->Release();
    metaList.Items.clear();
}

void CMissionObject::LoadSavedEncounter(INIReader* reader, MissionDirectiveList& objectiveList)
{
    unsigned int const MAX_ENTRIES_PER_LINE = 32;
    MissionRandEncRespawn record;
    while (reader->ReadValue())
    {
        if (reader->IsValue("rand_enc_owner"))
            record.EncounterID.ID = (unsigned int)reader->GetValueInt(0);
        else if (reader->IsValue("position"))
        {
            record.Placement.translation = reader->GetVector();
        }
        else if (reader->IsValue("ol_priority"))
            record.Priority = reader->GetValueInt(0);
        else if (reader->IsValue("orientation"))
            ReadOrientation(reader, &record.Placement.rotation);
        else if (reader->IsValue("hit_pts"))
            record.HitPoints = reader->GetValueInt(0);
        else if (reader->IsValue("num_ships"))
            record.Count = reader->GetValueInt(0);
        else if (reader->IsValue("ship_type"))
        {
            // Keep each class once, in file order.
            std::vector<unsigned int> classes;
            for (unsigned int index = 0; index < MAX_ENTRIES_PER_LINE; ++index)
            {
                if (IsEndMarker(reader->GetValueString(index)))
                    break;
                unsigned int classID = (unsigned int)reader->GetValueInt(index);
                AppendUnique(&classes, classID);
            }
            RandEncShipChoice const choice{classes, 1.0f};
            record.Choices.push_back(choice);
        }
        else if (reader->IsValue("names"))
        {
            for (unsigned int index = 0; index < MAX_ENTRIES_PER_LINE; ++index)
            {
                if (IsEndMarker(reader->GetValueString(index)))
                    break;
                FixedString<0x30> name;
                name = reader->GetValueString(index);
                record.Names.push_back(name);
            }
        }
    }
    record.Directives = objectiveList;
    RandEncRespawns.push_back(record);
    objectiveList.Clear();
}

// The wing header follows the ship records that belong to it.
void CMissionObject::LoadSavedWing(INIReader* reader, std::vector<CMissionShip>& pendingShips)
{
    MissionShipGroup group;
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
            group.Nickname = reader->GetValueString(0);
        else if (reader->IsValue("position"))
        {
            group.Position = reader->GetVector();
        }
        else if (reader->IsValue("orientation"))
            ReadOrientation(reader, &group.Orientation);
        else if (reader->IsValue("arrival_obj"))
            group.ArrivalObjID = (unsigned int)reader->GetValueInt(0);
        else if (reader->IsValue("formation"))
            group.Formation.ID = (unsigned int)reader->GetValueInt(0);
    }
    group.Ships = pendingShips;
    pendingShips.clear();
    RespawnShips.push_back(group);
}

// The [MetaBehavior] list is emptied after each [MsnShipSave]. The original never empties it
// inside the loop, so every later ship gets the first entry's guide.
// Retail: 0x06f106e0
void CMissionObject::LoadMissionSave(INIReader* reader)
{
    reader->Reset();
    std::vector<CMissionShip> pendingShips;
    MissionDirectiveList objectiveList;
    MissionMetaBehaviorList metaList;
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("RandomEncounter"))
        {
            LoadRandEncsSave(reader);
        }
        else if (reader->IsHeader("MObjective"))
        {
            // Appends to the list; the nickname is dropped.
            IDString nickname;
            nickname.Clear();
            LoadObjList(reader, &objectiveList.Items, &nickname.ID);
        }
        else if (reader->IsHeader("MetaBehavior"))
        {
            // Appends to the list; the nickname is dropped.
            IDString nickname;
            nickname.Clear();
            LoadMetaBehavior(reader, &metaList.Items, &nickname.ID);
        }
        else if (reader->IsHeader("MsnShipSave"))
            LoadSavedShip(reader, pendingShips, objectiveList, metaList);
        else if (reader->IsHeader("MsnRandEncSave"))
            LoadSavedEncounter(reader, objectiveList);
        else if (reader->IsHeader("MsnWingSave"))
            LoadSavedWing(reader, pendingShips);
        else if (reader->IsHeader("MsnSolarSave"))
            ReadSavedNames(reader, "solar_name", RespawnSolars);
        else if (reader->IsHeader("MarkObj"))
            ReadSavedNames(reader, "name", MarkObjNames);
        else if (reader->IsHeader("Invulnerables"))
        {
            // Values read in the order 2, 1, 0 (GetIndexedValue for the name).
            while (reader->ReadValue())
            {
                if (!reader->IsValue("invulnerable"))
                    continue;
                bool const playerCanDamage = reader->GetValueBool(2);
                float const maxHPLoss = reader->GetValueFloat(1);
                MissionInvulnerable row;
                row.Nickname = reader->GetIndexedValue(0);
                row.MaxHPLoss = maxHPLoss;
                row.PlayerCanDamage = playerCanDamage;
                Invulnerables.push_back(row);
            }
        }
        else if (reader->IsHeader("Decloaked"))
            ReadSavedNames(reader, "decloaked", DecloakedNames);
        else if (reader->IsHeader("MsnVibeInfo"))
        {
            LoadVibeInfos(reader);
        }
    }
}

// In [RandomEncounter], "enabled" updates every matching encounter except RandomMission.
// Only RandomMission creates a new encounter from "encounter_type".
// Retail: 0x06f11b90
void CMissionObject::LoadRandEncsSave(INIReader* reader)
{
    // Keep an extra character before the terminator so an overlong name cannot match
    // a full-length nickname.
    char nickname[sizeof(MissionRandEnc::Nickname.Data) + 1] = {};
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            std::strncpy(nickname, reader->GetValueString(0), sizeof(nickname) - 1);
        }
        else if (reader->IsValue("enabled"))
        {
            if (_stricmp(nickname, "RandomMission") == 0)
                continue;
            for (MissionRandEnc& encounter : RandEncs)
            {
                if (_stricmp(encounter.Nickname.Data, nickname) != 0)
                    continue;
                encounter.Enabled = reader->GetValueBool(0);
                if (encounter.Enabled)
                    encounter.NpcCount = 0;
                else if (!reader->IsValueEmpty(1))
                    encounter.NpcCount = (unsigned int)reader->GetValueInt(1);
            }
        }
        else if (reader->IsValue("encounter_type"))
        {
            if (_stricmp(nickname, "RandomMission") != 0)
                continue;
            char const* type = reader->GetValueString(0);
            MissionRandEnc record;
            record.Nickname = nickname;
            // Case-sensitive here, unlike LoadMission's stricmp.
            char const* paramsName = nullptr;
            char const* populatorName = nullptr;
            if (std::strcmp(type, "TL_Attack") == 0)
            {
                paramsName = "TLParams";
                populatorName = "TLPzr";
            }
            else if (std::strcmp(type, "SP_Attack") == 0)
            {
                paramsName = "SPParams";
                populatorName = "SPPzr";
            }
            if (paramsName == nullptr || !CreateRandEncParams(paramsName, &record.Params.Pointer) ||
                !CreateRandEncPopulator(populatorName, &record.Populator.Pointer))
            {
                g_Fdump(FDUMP_WARNING,
                        "%s(%d) : *** WARNING: %s: [RandomEncounter] RandomMission cannot load "
                        "encounter_type '%s'.\n",
                        __FILE__, __LINE__, reader->GetFileName(), type);
                continue;
            }
            record.Populator->Parse(reader, record.Params);
            record.Params->ControllerID = ControllerID;
            record.Params->Player = PlayerState;
            RandEncs.push_back(record);
        }
    }
}

// One row per "vibe" value; a name "empty" (stricmp)
// leaves the party unnamed and adds its reputation (value 2 / 3) to SolarReps once.
// Retail: 0x06f12e10
void CMissionObject::LoadVibeInfos(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (!reader->IsValue("vibe"))
            continue;
        MissionVibeInfo row = {};
        if (_stricmp(reader->GetValueString(0), "empty") != 0)
            row.ObjectA = reader->GetValueString(0);
        else
            AppendUnique(&SolarReps, reader->GetValueInt(2));
        if (_stricmp(reader->GetValueString(1), "empty") != 0)
            row.ObjectB = reader->GetValueString(1);
        else
            AppendUnique(&SolarReps, reader->GetValueInt(3));
        row.RepA = reader->GetValueInt(2);
        row.RepB = reader->GetValueInt(3);
        row.Attitude = reader->GetValueFloat(4);
        VibeInfos.push_back(row);
    }
}
