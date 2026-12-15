// The spawning members of CMissionObject: the NPC ships of a [MsnShip]/[MsnFormation] record and
// the [MsnSolar] solars and [MsnLoot] loot in the player's system, their removal, and the
// registration of a newly created mission NPC.
//
// Retail: Content.dll.

#include "MissionObject.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Guides/Guides.h"
#include "SpaceSupport/ShipFormations.h"
#include "Encounters/Formations.h"
#include "NPCs/FactionProps.h"
#include "NPCs/NpcNames.h"
#include "Comms/Voices.h"
#include "Universe/SystemInfo.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "DACOM/DACOM.h"

#include <cstdint>
#include <cstring>
#include <utility>
#include <string.h>

namespace
{
    // Use the voice's first supported gender for a random name. A missing voice
    // or a voice without either role leaves the choice to the faction.
    void SetMissionNpcName(CMissionShip const& ship, MsnNpc const& npc, NpcNameParams& name,
                           CContentNpcShipParams& params)
    {
        bool randomName = ship.RandomName != 0;
        if (randomName && GetFactionProps(&npc.Affiliation) == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: [MsnShip] %s has random_name, but the affiliation 0x%08x "
                    "of its [NPC] 0x%08x has no [FactionProps]; the ship takes the [NPC]'s name\n",
                    "MissionObjectSpawn.cpp", __LINE__, ship.Nickname.Data, npc.Affiliation,
                    ship.NpcID.ID);
            randomName = false;
        }
        if (randomName)
        {
            VoiceProperties* const voice = npc.Voice != 0 ? FindVoiceProperties(&npc.Voice) : nullptr;
            if (voice != nullptr && voice->SupportsRoles(VOICE_GENDER_MALE))
                name.Gender = VOICE_GENDER_MALE;
            else if (voice != nullptr && voice->SupportsRoles(VOICE_GENDER_FEMALE))
                name.Gender = VOICE_GENDER_FEMALE;
            else
                PickNpcNameGender(npc.Affiliation, &name);

            NpcNameRequest request;
            BuildNpcName(npc.Affiliation, &request, &name, false);
        }

        if (params.ReputationHandle != nullptr)
        {
            params.ReputationHandle->Release();
            params.ReputationHandle = nullptr;
        }
        if (randomName)
            CreateNpcNameReputation(&name, &params.ReputationHandle);
        else
            CreateMsnNpcReputation(&npc, &params.ReputationHandle);
    }

    // A missing head selects a full faction costume. The voice has a separate fallback.
    void SetMissionNpcAppearance(MsnNpc const& npc, int gender, CContentNpcShipParams& params)
    {
        params.Voice = npc.Voice;
        params.CommCostume.CopyFrom(&npc.Appearance);

        bool const needsCostume = (npc.Appearance.PartIDs[COSTUME_HEAD] & ID_VALUE_MASK) == 0;
        bool const needsVoice = (npc.Voice & ID_VALUE_MASK) == 0;
        if (!needsCostume && !needsVoice)
            return;

        CFactionProps* faction = GetFactionProps(&npc.Affiliation);
        if (faction == nullptr)
            return;
        if (needsCostume)
            faction->PickSpaceCostume(gender, &params.CommCostume);
        if (needsVoice)
            faction->PickVoice((unsigned int)gender, &params.Voice);
    }
} // namespace

// rel_pos uses the player or a named NPC as the origin. A missing anchor leaves
// the offset in world coordinates.
void CMissionObject::ResolveShipPlacement(MissionShipGroup const& group, float radius, Transform& placement)
{
    TransformSetIdentity(placement);
    if (group.RelPos == 0)
    {
        placement.rotation = group.Orientation;
        placement.translation = group.Position;
    }
    else
    {
        Transform anchor;
        TransformSetIdentity(anchor);
        CContentSpaceObj* anchorObject = nullptr;
        if (_stricmp(group.RelPosObj.Data, "Player") == 0)
        {
            if (FindContentPlayerState(PlayerID) != nullptr)
                anchorObject = PlayerState->GetShipObject();
        }
        else
            anchorObject = FindNpcByName(&group.RelPosObj);

        if (anchorObject != nullptr)
        {
            anchorObject->GetPosition(&anchor.translation);
            anchorObject->GetOrientation(&anchor.rotation);
        }

        if (group.OrientationFlag == 0)
            PlaceFacingAnchor(&anchor, &group.RelPosHeading, &group.RelPosRange, &placement);
        else
        {
            // With this flag, rel_pos leaves the initial identity rotation intact.
            GetRelativeSpawnPosition(anchor, group.RelPosHeading, group.RelPosRange, placement.translation);
        }
    }

    // Check clearance in the player's current system, even for an explicit group system.
    if (FindContentPlayerState(PlayerID) == nullptr)
        return;
    CSystemInfo* const playerSystem = PlayerState->GetSystemRecord();
    if (playerSystem == nullptr || !(radius > 0.0f))
        return;

    unsigned int const systemID = playerSystem->GetSystemID();
    Vector position = placement.translation;
    bool empty = true;
    pub::SpaceObj::IsPosEmpty(systemID, position, radius, empty);
    if (empty)
        return;

    pub::SpaceObj::GetEmptyPos(systemID, placement, radius, radius, pub::SpaceObj::POS_SEL_3D_VOLUME, position);
    placement.translation = position;
}

// init_metabehavior replaces init_objectives with its first guide.
void CMissionObject::SetInitialShipOrders(CMissionShip const& ship, CContentNpcShipParams& params)
{
    std::map<unsigned int, MissionDirectiveList>::iterator objectives = ObjLists.find(ship.InitObjectives.ID);
    if (objectives != ObjLists.end())
        params.Directives = objectives->second;

    std::map<unsigned int, MissionMetaBehaviorList>::iterator meta = MetaBehaviors.find(ship.InitMetaBehavior.ID);
    if (meta == MetaBehaviors.end())
        return;

    params.Directives.Clear();
    CGuideDescBase* const guide = meta->second.Items.front();
    if (params.GuideDesc == guide)
        return;

    // Assigning a raw guide to the handle does not acquire a reference.
    if (params.GuideDesc != nullptr)
    {
        params.GuideDesc->Release();
        params.GuideDesc = nullptr;
    }
    params.GuideDesc = guide;
    if (guide != nullptr)
        guide->AddRef();
}

// Retail: 0x06f15e20
void CMissionObject::SpawnMissionShipGroup(MissionShipGroup* group)
{
    Transform formationOrigin;
    formationOrigin.rotation = group->Orientation;
    formationOrigin.translation = group->Position;
    std::list<CContentNpcShipParams> blocks;
    for (CMissionShip const& ship : group->Ships)
    {
        blocks.push_back(CContentNpcShipParams());
        CContentNpcShipParams& params = blocks.back();
        NpcNameParams name;

        std::map<unsigned int, MsnNpc>::iterator npcIt = MissionNpcs.find(ship.NpcID.ID);
        if (npcIt == MissionNpcs.end())
        {
            blocks.pop_back();
            continue;
        }
        MsnNpc const& npc = npcIt->second;
        SetMissionNpcName(ship, npc, name, params);
        params.Nickname = ship.Nickname.Data;

        // A mission's npc_ship_file takes precedence over npcships.ini.
        NpcShipArch* const arch = FindNpcShipArch(&npc.NpcShipArch.ID, &NpcShipArchs);
        if (arch != nullptr)
            ApplyNpcShipArch(&params, arch, nullptr, nullptr);
        else if (!ApplyNpcShipArchByID(&params, &npc.NpcShipArch.ID, nullptr, nullptr))
        {
            blocks.pop_back();
            continue;
        }

        SetMissionNpcAppearance(npc, name.Gender, params);
        Transform placement;
        ResolveShipPlacement(*group, ship.Radius, placement);

        // Only slot zero can move the formation origin. If skipped, the group's
        // original transform remains in effect.
        if (&ship == &group->Ships.front())
            formationOrigin = placement;

        params.Position = placement.translation;
        params.Orientation = placement.rotation;
        params.CreationType = NPC_CREATION_MISSION;
        params.ControllerID = ControllerID;
        params.LabelIDs = ship.LabelIDs;
        params.DockIndex = group->ArrivalDockIndex;
        params.Cargo.clear();
        for (MissionShipCargo const& cargo : ship.Cargo)
        {
            pub::SpaceObj::CargoDesc desc;
            desc.GoodID = cargo.GoodID;
            desc.Count = (unsigned int)cargo.Count;
            params.Cargo.push_back(desc);
        }
        params.Priority = ship.Priority;
        params.HitPoints = ship.HitPoints;

        // NPC_SHIP_CREATED looks up the first slot with this nickname.
        CMissionShip* const named = FindMissionShip(&params.Nickname);
        if (named != nullptr)
            named->Jumper = ship.Jumper;
        SetInitialShipOrders(ship, params);
    }

    bool missingFormation = false;
    if (!group->Formation.IsEmpty())
    {
        Formation* const formation = FindFormation(&group->Formation.ID);
        if (formation != nullptr)
            PlaceFormationBlocks(&blocks, formation, &formationOrigin);
        else
            missingFormation = true;
    }

    unsigned int dockTarget = group->ArrivalObjID;
    if (group->ArrivalObj.Length != 0)
        dockTarget = GetSolarID(&group->ArrivalObj);

    CSystemInfo* system = group->System;
    if (system == nullptr && FindContentPlayerState(PlayerID) != nullptr)
        system = PlayerState->GetSystemRecord();
    if (system != nullptr && !missingFormation)
        system->CreateNpcShips(&blocks, dockTarget, nullptr);
}

// Spawn in the player's current system and restore the saved flags for this nickname.
// Retail: 0x06f169a0
bool CMissionObject::SpawnMissionSolarRecord(MissionSolar* solar)
{
    if (FindContentPlayerState(PlayerID) == nullptr)
        return false;
    CSystemInfo* system = PlayerState->GetSystemRecord();
    if (system == nullptr)
        return false;

    // The SolarInfo template.
    pub::SpaceObj::SolarInfo info;
    std::memset(&info, 0, sizeof(info));
    MatrixSetIdentity(info.Orientation);
    info.VibeGroupID = -1;
    info.VisitValue = 1;
    info.HitPts = -1;

    // The record's id is its nickname id.
    CSystemInfo* playerSystem = PlayerState->GetSystemRecord();
    std::strcpy(info.Nickname, solar->Nickname.Data);
    solar->SpaceObjID = pub::GetNicknameID(info.Nickname);
    info.ControllerID = ControllerID;
    info.SolarArchID = solar->ArchetypeID;
    info.SystemID = playerSystem != nullptr ? playerSystem->GetSystemID() : 0;

    // A solar with a positive radius whose record position is taken moves to an empty spot.
    // As in the original, the gender starts as the system record pointer, or as
    // POS_SEL_3D_VOLUME after the GetEmptyPos branch. PickGender overwrites it only when the
    // faction has voices, so otherwise PickSpaceCostume compares this leftover (a heap pointer
    // or 3) with the costume genders (0/1/2) and never matches.
    int genderSlot = (int)reinterpret_cast<uintptr_t>(system);
    Vector position = solar->Position;
    if (playerSystem != nullptr && solar->Radius > 0.0f)
    {
        unsigned int const systemID = system->GetSystemID();
        bool empty = true;
        pub::SpaceObj::IsPosEmpty(systemID, solar->Position, solar->Radius, empty);
        if (!empty)
        {
            Transform base;
            base.rotation = solar->Orientation;
            base.translation = solar->Position;
            pub::SpaceObj::PosSelectionType const selection = pub::SpaceObj::POS_SEL_3D_VOLUME;
            genderSlot = (int)selection;
            pub::SpaceObj::GetEmptyPos(systemID, base, solar->Radius, solar->Radius, selection,
                                       position);
        }
    }

    info.Position = position;
    info.LoadoutID = solar->LoadoutID;
    info.VibeGroupID = (int)solar->VibeGroupID;
    info.Orientation = solar->Orientation;
    info.DockingBaseID = solar->BaseID;
    info.VisitValue = solar->Visit;
    info.CostumeHead = solar->SpaceCostume.PartIDs[COSTUME_HEAD];
    info.CostumeBody = solar->SpaceCostume.PartIDs[COSTUME_BODY];
    info.CostumeLeftHand = solar->SpaceCostume.PartIDs[COSTUME_LEFT_HAND];
    info.CostumeRightHand = solar->SpaceCostume.PartIDs[COSTUME_RIGHT_HAND];
    // A count above the accessory slots is cut to COSTUME_ACCESSORY_CAPACITY.
    info.CostumeAccessoryCount = (int)solar->SpaceCostume.AccessoryCount;
    if (info.CostumeAccessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
        info.CostumeAccessoryCount = (int)COSTUME_ACCESSORY_CAPACITY;
    for (int index = 0; index < info.CostumeAccessoryCount; ++index)
        info.CostumeAccessory[index] = solar->SpaceCostume.AccessoryIDs[index];
    info.VoiceID = solar->VoiceID;

    {
        FmtStr empty;
        pub::Reputation::Alloc(info.VibeGroupID, solar->Name, empty);
    }
    pub::Reputation::SetAffiliation(info.VibeGroupID, solar->Faction);

    // No head or no voice: the faction's picks, starting from genderSlot (see above).
    if ((solar->SpaceCostume.PartIDs[COSTUME_HEAD] & ID_VALUE_MASK) == 0 || (solar->VoiceID & ID_VALUE_MASK) == 0)
    {
        CFactionProps* faction = GetFactionProps(&solar->Faction);
        if (faction != nullptr)
        {
            int gender = genderSlot;
            faction->PickGender(&gender);
            if ((solar->SpaceCostume.PartIDs[COSTUME_HEAD] & ID_VALUE_MASK) == 0)
            {
                // The original passes info's costume fields as a Costume; the pick writes it
                // only on success, so the copy round trip leaves info as it was otherwise.
                Costume infoCostume;
                infoCostume.PartIDs[COSTUME_HEAD] = info.CostumeHead;
                infoCostume.PartIDs[COSTUME_BODY] = info.CostumeBody;
                infoCostume.PartIDs[COSTUME_LEFT_HAND] = info.CostumeLeftHand;
                infoCostume.PartIDs[COSTUME_RIGHT_HAND] = info.CostumeRightHand;
                for (int index = 0; index < (int)COSTUME_ACCESSORY_CAPACITY; ++index)
                    infoCostume.AccessoryIDs[index] = info.CostumeAccessory[index];
                infoCostume.AccessoryCount = (unsigned int)info.CostumeAccessoryCount;
                faction->PickSpaceCostume(gender, &infoCostume);
                info.CostumeHead = infoCostume.PartIDs[COSTUME_HEAD];
                info.CostumeBody = infoCostume.PartIDs[COSTUME_BODY];
                info.CostumeLeftHand = infoCostume.PartIDs[COSTUME_LEFT_HAND];
                info.CostumeRightHand = infoCostume.PartIDs[COSTUME_RIGHT_HAND];
                info.CostumeAccessoryCount = (int)infoCostume.AccessoryCount;
                for (int index = 0; index < (int)COSTUME_ACCESSORY_CAPACITY; ++index)
                    info.CostumeAccessory[index] = infoCostume.AccessoryIDs[index];
            }
            if ((solar->VoiceID & ID_VALUE_MASK) == 0)
                faction->PickVoice((unsigned int)gender, &info.VoiceID);
        }
    }

    if (pub::SpaceObj::CreateSolar(solar->SpaceObjID, info) != 0)
        return false;

    pub::AI::CSetPersonalityParams op;
    op.StateGraphID = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
    op.DirectiveCallbackObject = nullptr;
    op.ContentCallbackObject = nullptr;
    if (solar->Pilot != 0)
    {
        op.SetPersonality = 1;
        op.Value = solar->PilotPersonality;
    }
    pub::AI::SubmitState(solar->SpaceObjID, &op);
    solar->SpawnState = MISSION_OBJECT_SPAWNED;

    std::list<unsigned int>::iterator label = solar->LabelIDs.begin();
    for (; label != solar->LabelIDs.end(); ++label)
        LabelObjects.insert(std::make_pair(*label, solar->SpaceObjID));

    // [Invulnerables] rows of this nickname (strcmp).
    std::list<MissionInvulnerable>::iterator invIt = Invulnerables.begin();
    for (; invIt != Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(solar->Nickname.Data, invIt->Nickname.Data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(solar->SpaceObjID, true, invIt->PlayerCanDamage != 0, invIt->MaxHPLoss);
    }

    // [Decloaked] rows of this nickname.
    std::list<FixedString<0x30>>::iterator decIt = DecloakedNames.begin();
    for (; decIt != DecloakedNames.end(); ++decIt)
    {
        if (std::strcmp(solar->Nickname.Data, decIt->Data) != 0)
            continue;
        pub::SpaceObj::EQInfo equipInfo;
        std::memset(&equipInfo, 0, sizeof(equipInfo));
        equipInfo.Type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        equipInfo.EquipID = 0;
        pub::SpaceObj::ActivateEquipment(solar->SpaceObjID, &equipInfo);
    }

    // A [MarkObj] name equal to the nickname.
    std::list<FixedString<0x30>>::iterator markIt = MarkObjNames.begin();
    for (; markIt != MarkObjNames.end(); ++markIt)
    {
        if (std::strcmp(markIt->Data, solar->Nickname.Data) == 0)
            break;
    }
    if (markIt != MarkObjNames.end())
        pub::Player::MarkObj(PlayerID, solar->SpaceObjID, 1);

    playerSystem->AddMissionObject(solar->SpaceObjID);
    return true;
}

// Apply the offset in world coordinates. A missing relative anchor prevents the spawn.
// Retail: 0x06f16fa0
void CMissionObject::SpawnMissionLoot(MissionLoot* loot)
{
    if (FindContentPlayerState(PlayerID) == nullptr)
        return;
    if (PlayerState->GetSystemRecord() == nullptr)
        return;

    loot->Info.SystemID = PlayerState->GetSystemRecord()->GetSystemID();
    loot->Info.CanAITractor = 0;
    loot->Info.Mission = loot->CannotJettison;

    int result;
    if (loot->RelPos != 0)
    {
        // The anchor; none: nothing is created.
        unsigned int const anchor = GetLabelObjectID(&loot->RelPosObj);
        if ((anchor & ID_VALUE_MASK) == 0)
            return;
        Vector anchorPosition;
        Matrix anchorOrientation;
        if (pub::SpaceObj::GetLocation(anchor, anchorPosition, anchorOrientation) != 0)
            return;
        loot->Info.Position.x = anchorPosition.x + loot->RelPosOffset.x;
        loot->Info.Position.y = anchorPosition.y + loot->RelPosOffset.y;
        loot->Info.Position.z = anchorPosition.z + loot->RelPosOffset.z;
        result = pub::SpaceObj::CreateLoot(loot->SpaceObjID, loot->Info);
    }
    else
    {
        result = pub::SpaceObj::CreateLoot(loot->SpaceObjID, loot->Info);
    }
    if (result != 0)
        return;

    loot->SpawnState = MISSION_OBJECT_SPAWNED;
    std::list<unsigned int>::iterator label = loot->LabelIDs.begin();
    for (; label != loot->LabelIDs.end(); ++label)
        LabelObjects.insert(std::make_pair(*label, loot->SpaceObjID));

    std::list<MissionInvulnerable>::iterator invIt = Invulnerables.begin();
    for (; invIt != Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(loot->Nickname.Data, invIt->Nickname.Data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(loot->SpaceObjID, true, invIt->PlayerCanDamage != 0, invIt->MaxHPLoss);
    }
}

// Spawn all matching records and return the last result.
// Retail: 0x06f171e0
bool CMissionObject::SpawnMissionSolar(FixedString<0x30> const* name, Transform const* placement)
{
    bool result = false;
    std::list<MissionSolar>::iterator solar = MissionSolars.begin();
    for (; solar != MissionSolars.end(); ++solar)
    {
        // Every record of that nickname, not only the first.
        if (_stricmp(solar->Nickname.Data, name->Data) != 0)
            continue;
        // A given placement replaces the record's transform for the spawn only.
        Vector const savedPosition = solar->Position;
        Matrix const savedOrientation = solar->Orientation;
        if (placement != nullptr)
        {
            solar->Position = placement->translation;
            solar->Orientation = placement->rotation;
        }
        result = SpawnMissionSolarRecord(&*solar);
        solar->Position = savedPosition;
        solar->Orientation = savedOrientation;
    }
    return result;
}

// The cached player state is not null-tested.
// Retail: 0x06f171a0
void CMissionObject::DestroyMissionObjects()
{
    std::list<MissionSolar>::iterator it = MissionSolars.begin();
    for (; it != MissionSolars.end(); ++it)
        it->SpawnState = MISSION_OBJECT_UNSPAWNED;
    CSystemInfo* system = PlayerState->GetSystemRecord();
    if (system != nullptr)
        system->DestroyMissionObjects();
}

// The NPC goes into NpcObjects; its [Invulnerables] and [Decloaked] rows are applied.
void CMissionObject::RegisterNpc(CContentNpcShip* const* npcParms)
{
    CContentNpcShip* npc = *npcParms;
    unsigned int npcID = npc->SpaceObjID;
    NpcObjects.emplace(npcID, npc);

    std::list<MissionInvulnerable>::iterator invIt = Invulnerables.begin();
    for (; invIt != Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(npc->Nickname.Data, invIt->Nickname.Data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(npcID, true, invIt->PlayerCanDamage != 0, invIt->MaxHPLoss);
    }

    std::list<FixedString<0x30>>::iterator decIt = DecloakedNames.begin();
    for (; decIt != DecloakedNames.end(); ++decIt)
    {
        if (std::strcmp(npc->Nickname.Data, decIt->Data) != 0)
            continue;
        pub::SpaceObj::EQInfo equipInfo;
        std::memset(&equipInfo, 0, sizeof(equipInfo));
        equipInfo.Type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        equipInfo.EquipID = 0;
        pub::SpaceObj::ActivateEquipment(npcID, &equipInfo);
    }
}
