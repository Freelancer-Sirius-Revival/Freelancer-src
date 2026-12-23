// The state of the player.
//
// Retail: freelancer.exe, Client\nn\Player.cpp.

#include "Player.h"
#include "PlayerReputation.h"
#include "Common/GoodList.h"

#include "Server/CharacterSet.h"
#include "Common/FLIDMaker.h"
#include "Common/NewCharDB.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "RPC/IClientArgs.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Decomp/BitCast.h"
#include "GameFlow/ObjectShip.h"
#include "FrameTimer.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "Space/PlayerSpawn.h"
#include "Common/EqObjArchetype.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include <map>
#include <set>

namespace
{
    // Until the server answers.
    constexpr int RANK_LEVEL_PENDING = -1;
} // namespace

namespace
{
    // The data of IServer::SetVisitedState for one object.
#pragma pack(push, 1)
    struct OneVisitBlock
    {
        VisitedStateHeader Header;  // Count is 1
        VisitedStateEntry Visit;
    };
#pragma pack(pop)
    static_assert(sizeof(OneVisitBlock) == 9, "one-visit visited-state block is 9 bytes");

    EquipDescList s_PlayerEquipDescList;

    std::list<CollisionGroupDesc> s_PlayerCollisionGroups;

    unsigned s_PlayerShipArchetypeID = 0;

    // 1 is full health.
    float s_PlayerHealthScale = 0.0f;

    unsigned s_PlayerCredits = 0;

    unsigned s_PlayerVoiceID = 0;

    int s_PlayerRankLevel = 0;

    int s_PlayerRepVibe = -1;

    unsigned s_PlayerStarSystemID = 0;
    unsigned s_PlayerBaseID = 0;

    unsigned s_PlayerLocationID = 0;

    Vector s_PlayerLastPosition = {};
    float s_PlayerLastOrientation[9] = {};

    struct PlayerCostumes
    {
        Costume Com;
        Costume Base;
    };
    PlayerCostumes s_PlayerCostumes = {};

    // Go up with every change, so that a reader can tell whether its copy is old.
    unsigned s_EquipListGeneration = 0;
    unsigned s_CollisionListGeneration = 0;

    wchar_t s_PlayerCharacterName[24] = {};

    // Systems, objects, zones and factions share one map.
    std::map<unsigned, unsigned char> s_PlayerVisitMap;

    // See MarkSolarDestroyed.
    std::set<unsigned> s_DestroyedSolars;

    // Accessories past the count of source keep their old values.
    void CopyCostume(Costume& out, const Costume& source)
    {
        out.CopyFrom(&source);
    }

} // namespace

// Retail: 0x004c3e10
unsigned GetPlayerShipArchetypeID()
{
    return s_PlayerShipArchetypeID;
}

// Retail: 0x004c4060
EquipDescList& GetPlayerEquipDescList()
{
    return s_PlayerEquipDescList;
}

// Retail: 0x004c4f90
unsigned GetPlayerEquipRevision()
{
    return s_EquipListGeneration;
}

// Retail: 0x004c4fa0
unsigned GetPlayerCollisionRevision()
{
    return s_CollisionListGeneration;
}

// An item that moves to another hardpoint is removed and added again.
// Retail: 0x004c43d0
bool ModifyPlayerEquip(unsigned short id, const CacheString* hardpoint, int count,
                             float health, unsigned char equipped)
{
    EquipDesc* const item = s_PlayerEquipDescList.FindEquipmentItem(id);
    if (item == nullptr)
        return false;
    ++s_EquipListGeneration;

    if (item->Hardpoint.Value == hardpoint->Value)
    {
        item->SetCount(count);
        item->SetStatus(health);
        item->SetEquipped(equipped);
        return true;
    }

    EquipDesc moved(*item);
    const int removed = s_PlayerEquipDescList.RemoveEquipmentItem(id, REMOVE_WHOLE_STACK);
    moved.SetHardpoint(*hardpoint);
    moved.SetCount(count);
    moved.SetStatus(health);
    moved.SetEquipped(equipped);
    const int added = s_PlayerEquipDescList.AddEquipmentItem(moved, ArchIsCombinable(moved.ArchID));

    CObjectShip* const ship = GFObjectShip();
    if (ship == nullptr)
        return true;

    ship->UnmountEquipment(removed, moved.ArchID, moved.ID,
                           &moved.Hardpoint,
                           (unsigned)moved.Count);
    ship->MountEquipment(added, moved.ArchID, moved.ID, hardpoint, count, health);
    return true;
}

// Retail: 0x004c45d0
EquipDesc* FindPlayerNonMissionEquip(unsigned archID)
{
    EquipDesc* desc = s_PlayerEquipDescList.TraverseEquipmentType(archID, nullptr);
    while (desc != nullptr)
    {
        if (!desc->Mission)
        {
            return desc;
        }
        desc = s_PlayerEquipDescList.TraverseEquipmentType(archID, desc);
    }
    return nullptr;
}

// Retail: 0x004c4170
void AddPlayerEquip(const EquipDesc* desc)
{
    ++s_EquipListGeneration;
    const int added = s_PlayerEquipDescList.AddEquipmentItem(*desc, ArchIsCombinable(desc->ArchID));
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
    {
        ship->MountEquipment(added, desc->ArchID, desc->ID,
                             &desc->Hardpoint, desc->Count,
                             desc->Health);
    }
}

// Retail: 0x004c4320
bool RemovePlayerEquip(unsigned short id, int count)
{
    const EquipDesc* const item = s_PlayerEquipDescList.FindEquipmentItem(id);
    if (item == nullptr)
        return false;
    const EquipDesc removed(*item);
    ++s_EquipListGeneration;
    const int removedIndex = s_PlayerEquipDescList.RemoveEquipmentItem(id, count);
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
    {
        ship->UnmountEquipment(removedIndex, removed.ArchID, removed.ID,
                               &removed.Hardpoint,
                               (unsigned)count);
    }
    return true;
}

// Retail: 0x004c4810
bool IsPlayerDocked()
{
    return IsSetID(GetPlayerBaseID());
}

// Retail: 0x004c4040
void ReqPlayerEquipment(const EquipDescList* list)
{
    g_Server->ReqEquipment(*list, GetPlayerConnectionID());
}

// Retail: 0x004c4540
bool ReqModifyPlayerEquip(unsigned short id, const CacheString* hardpoint, int count,
                                float health, unsigned char equipped)
{
    g_Server->ReqModifyItem(id, hardpoint->Value, count, health, equipped,
                            GetPlayerConnectionID());
    return ModifyPlayerEquip(id, hardpoint, count, health, equipped);
}

// Retail: 0x004c3df0
void ReqPlayerShipArch(unsigned archID)
{
    g_Server->ReqShipArch(archID, GetPlayerConnectionID());
}

// Retail: 0x004c4f50
void ReqPlayerHullStatus(float health)
{
    g_Server->ReqHullStatus(health, GetPlayerConnectionID());
}

// Retail: 0x004c3f10
void ReqPlayerCollisionGroups(const std::list<CollisionGroupDesc>* groups)
{
    g_Server->ReqCollisionGroups(*groups, GetPlayerConnectionID());
}

// Retail: 0x004c4cc0
void ReqPlayerCash(int cash)
{
    g_Server->ReqSetCash(cash, GetPlayerConnectionID());
}

// Retail: 0x004c4d50
void ReqPlayerSpendCash(int amount)
{
    g_Server->ReqChangeCash(-amount, GetPlayerConnectionID());
}

// Retail: 0x004c4d30
void ReqPlayerGainCash(int amount)
{
    g_Server->ReqChangeCash(amount, GetPlayerConnectionID());
}

// Retail: 0x004c41d0
void ReqAddPlayerItemOnHardpoint(unsigned archID, const CacheString* hardpoint, float health)
{
    g_Server->ReqAddItem(archID, hardpoint->Value, 1, health, true, GetPlayerConnectionID());
}

// Retail: 0x004c4200
void ReqAddPlayerMountedCargo(unsigned archID, float health)
{
    g_Server->ReqAddItem(archID, EquipDesc::CARGO_BAY_HP_NAME.Value, 1, health, true,
                         GetPlayerConnectionID());
}

// Retail: 0x004c4230
void ReqAddPlayerCargo(unsigned archID, int count, float health)
{
    g_Server->ReqAddItem(archID, EquipDesc::CARGO_BAY_HP_NAME.Value, count, health, false,
                         GetPlayerConnectionID());
}

// Retail: 0x004c4260
bool ReqRemovePlayerEquip(unsigned short id, int count)
{
    g_Server->ReqRemoveItem(id, count, GetPlayerConnectionID());
    return RemovePlayerEquip(id, count);
}

// Retail: 0x004c3f00
std::list<CollisionGroupDesc>& GetPlayerCollisionGroupList()
{
    return s_PlayerCollisionGroups;
}

// Retail: 0x004c3de0
const unsigned* GetPlayerComCostumeParts()
{
    return s_PlayerCostumes.Com.PartIDs;
}

int GetPlayerComCostumeAccessoryCount()
{
    return (int)s_PlayerCostumes.Com.AccessoryCount;
}

const unsigned* GetPlayerComCostumeAccessories()
{
    return s_PlayerCostumes.Com.AccessoryIDs;
}

// Retail: 0x004c4650
unsigned GetPlayerVoiceID()
{
    return s_PlayerVoiceID;
}

// Retail: 0x004c4670
int GetPlayerRepVibe()
{
    return s_PlayerRepVibe;
}

// Retail: 0x004c4f70
float GetPlayerHealthScale()
{
    return s_PlayerHealthScale;
}

// Retail: 0x004c55d0
int GetPlayerRankLevel()
{
    return s_PlayerRankLevel;
}

// Retail: 0x004c55e0
void SetPlayerRankLevel(int level)
{
    s_PlayerRankLevel = level;
}

// Retail: 0x004c55f0
void HUDMessageQueueRequestRankRefresh()
{
    SetPlayerRankLevel(RANK_LEVEL_PENDING);
    unsigned char data[4] = {0, 0, 0, 0};
    g_Server->RequestRankLevel(GetPlayerConnectionID(), data, sizeof(data));
}

// Retail: 0x004c4ce0
unsigned GetPlayerCredits()
{
    return s_PlayerCredits;
}

// Retail: 0x004c4830
unsigned GetPlayerStarSystemID()
{
    return s_PlayerStarSystemID;
}

unsigned GetPlayerBaseID()
{
    return s_PlayerBaseID;
}

// Retail: 0x004c4a00
unsigned GetPlayerLocationID()
{
    return s_PlayerLocationID;
}

// The new ship has undamaged collision groups.
// Retail: 0x004c3e20
void SetPlayerShipArchetypeID(unsigned shipArchID)
{
    if (s_PlayerShipArchetypeID == shipArchID)
        return;

    // An unknown ship archetype keeps the current ship.
    const Archetype::CShipArchetype* shipArch = nullptr;
    if (IsSetID(shipArchID))
    {
        shipArch = Archetype::GetShip(shipArchID);
        if (shipArch == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Error retrieving ship type %u",
                  __FILE__, __LINE__, shipArchID);
            return;
        }
    }

    s_PlayerShipArchetypeID = shipArchID;
    s_PlayerCollisionGroups.clear();
    if (shipArch != nullptr)
        shipArch->GetUndamagedCollisionGroupList(s_PlayerCollisionGroups);

    CObjectShip* const ship = GFObjectShip();
    if (ship == nullptr)
        return;
    ship->SetEquipment(&s_PlayerEquipDescList);
    ship->SetShipArchetype(s_PlayerShipArchetypeID);
    ship->RebuildModel();
}

// Retail: 0x004c4070
void SyncPlayerEquipDescList(const EquipDescList& source)
{
    s_PlayerEquipDescList.Clear();
    if (&source != &s_PlayerEquipDescList)
        s_PlayerEquipDescList = source;
    ++s_EquipListGeneration;
}

// Retail: 0x004c3f30
void SyncPlayerCollisionGroupList(const std::list<CollisionGroupDesc>& source)
{
    if (&source != &s_PlayerCollisionGroups)
        s_PlayerCollisionGroups = source;
    ++s_CollisionListGeneration;
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->RebuildModel();
}

// Retail: 0x004c3d20
void SetPlayerBaseCostume(const Costume& source)
{
    CopyCostume(s_PlayerCostumes.Base, source);
}

// Retail: 0x004c3d80
void SetPlayerComCostume(const Costume& source)
{
    CopyCostume(s_PlayerCostumes.Com, source);
}

// Retail: 0x004c4660
void SetPlayerVoiceID(unsigned voiceID)
{
    s_PlayerVoiceID = voiceID;
}

// Retail: 0x004c4680
void SetPlayerRepVibe(int vibe)
{
    s_PlayerRepVibe = vibe;
}

// Retail: 0x004c4f80
void SetPlayerHealthScale(float scale)
{
    s_PlayerHealthScale = scale;
}

// Without a sound for the money that a loaded character has.
// Retail: 0x004c4cf0
void SetPlayerCredits(unsigned credits, int fromCharacterSelect)
{
    if (fromCharacterSelect == 0
        && (int)credits > (int)s_PlayerCredits)
        PlayOrRewindUISoundSlot(UI_SOUND_RECEIVE_MONEY);
    s_PlayerCredits = credits;
}

namespace
{
    // Marks the system as seen unless its data forbids it.
    void MarkPlayerSystemVisited(unsigned systemID)
    {
        const Universe::ISystem* const system = Universe::GetSystem(systemID);
        if (system == nullptr)
            return;
        unsigned char flags = system->GetVisit();
        if ((flags & (VISIT_SHOWN | VISIT_UNKNOWABLE)) != 0)
            return;
        flags = (unsigned char)(flags | VISIT_SHOWN);
        SetPlayerVisitFlags(s_PlayerStarSystemID, flags, true);
    }
} // namespace

// Retail: 0x004c4840
void SetPlayerStarSystemID(unsigned systemID)
{
    s_PlayerStarSystemID = systemID;
    MarkPlayerSystemVisited(systemID);
}

// Also sets the system. For an unknown base the system stays.
// Retail: 0x004c4910
void SetPlayerBaseID(unsigned baseID)
{
    s_PlayerBaseID = baseID;
    if (!IsSetID(baseID))
        return;
    const Universe::IBase* const base = Universe::GetBase(baseID);
    if (base == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: base 0x%08x of the player is not in universe.ini\n",
                __FILE__, __LINE__, baseID);
        return;
    }
    s_PlayerStarSystemID = base->SystemID;
    MarkPlayerSystemVisited(s_PlayerStarSystemID);
}

bool g_PlayerVisitAll = false;

// Retail: 0x004c4da0
unsigned char GetPlayerVisitFlags(unsigned id)
{
    const std::map<unsigned, unsigned char>::const_iterator it = s_PlayerVisitMap.find(id);
    const unsigned char flags = it != s_PlayerVisitMap.end() ? it->second : 0;
    return g_PlayerVisitAll ? (unsigned char)(flags | VISIT_SHOWN) : flags;
}

// Retail: 0x004c4e00
void SetPlayerVisitFlags(unsigned id, unsigned char flags, bool notifyServer)
{
    const std::map<unsigned, unsigned char>::iterator found = s_PlayerVisitMap.find(id);
    if (found != s_PlayerVisitMap.end() && (unsigned char)(found->second & flags) == flags)
        return;

    s_PlayerVisitMap[id] = flags;

    if (!notifyServer)
        return;
    OneVisitBlock block;
    block.Header.Count = 1;
    block.Visit.ID = id;
    block.Visit.VisitFlags = flags;
    g_Server->SetVisitedState(GetPlayerConnectionID(), reinterpret_cast<unsigned char*>(&block),
                              sizeof(block));
}

void MarkFactionMet(unsigned factionID)
{
    const unsigned char flags = GetPlayerVisitFlags(factionID);
    if ((flags & VISIT_SHOWN) == 0)
        SetPlayerVisitFlags(factionID, (unsigned char)(flags | VISIT_SHOWN | VISIT_FACTION), true);
}

void ClearPlayerVisitMap()
{
    s_PlayerVisitMap.clear();
}

void MarkSolarDestroyed(unsigned id)
{
    s_DestroyedSolars.insert(id);
}

bool IsSolarDestroyed(unsigned id)
{
    return s_DestroyedSolars.count(id) != 0;
}

unsigned GetDestroyedSolarCount()
{
    return (unsigned)s_DestroyedSolars.size();
}

void ClearDestroyedSolars()
{
    s_DestroyedSolars.clear();
}

void ClearPlayerShipArchAndHealth()
{
    s_PlayerShipArchetypeID = 0;
    s_PlayerHealthScale = 0.0f;
}

// Retail: 0x004c4000
void SetPlayerCollisionGroupHealth(unsigned short id, float health)
{
    for (CollisionGroupDesc& group : s_PlayerCollisionGroups)
    {
        if (group.ID == id)
        {
            group.Health = health;
            break;
        }
    }
    ++s_CollisionListGeneration;
}

// Retail: 0x004c4a10
void SetPlayerLocationID(unsigned locationID)
{
    s_PlayerLocationID = locationID;
}

// Retail: 0x004c4a20
const float* GetPlayerLastPosition()
{
    return &s_PlayerLastPosition.x;
}

// Retail: 0x004c4a30
void SetPlayerLastPosition(const float* position)
{
    s_PlayerLastPosition = {position[0], position[1], position[2]};
}

// Retail: 0x004c4a50
const float* GetPlayerLastOrientation()
{
    return s_PlayerLastOrientation;
}

// Retail: 0x004c4a60
void SetPlayerLastOrientation(const float* orientation)
{
    for (int index = 0; index < (int)_countof(s_PlayerLastOrientation); ++index)
        s_PlayerLastOrientation[index] = orientation[index];
}

bool ApplyCharacterSelectEquipFields(const CharacterSet::CharacterInfo* charInfo)
{
    if (charInfo == nullptr)
        return false;

    SetPlayerVoiceID(charInfo->VoiceID);
    SetPlayerHealthScale(charInfo->HullStatus);
    SetPlayerShipArchetypeID(charInfo->ShipArchetype);

    SyncPlayerCollisionGroupList(charInfo->CollisionGroups);
    SyncPlayerEquipDescList(charInfo->Equipment);

    SetPlayerCredits((unsigned)charInfo->Money, 1);

    SetPlayerBaseCostume(charInfo->BaseCostume);
    SetPlayerComCostume(charInfo->ComCostume);

    unsigned baseID = charInfo->BaseID;
    if (IsSetID(baseID))
    {
        SetPlayerStarSystemID(0);
        SetPlayerBaseID(baseID);
    }
    else
    {
        SetPlayerBaseID(0);
        SetPlayerStarSystemID(charInfo->SystemID);
    }

    SetPlayerLocationID(charInfo->LocationID);

    // A longer name is cut.
    const wchar_t* const name = charInfo->Name.c_str();
    const size_t nameLength = wcslen(name);
    if (nameLength < _countof(s_PlayerCharacterName))
    {
        wcscpy(s_PlayerCharacterName, name);
    }
    else
    {
        wmemcpy(s_PlayerCharacterName, name, _countof(s_PlayerCharacterName) - 1);
        s_PlayerCharacterName[_countof(s_PlayerCharacterName) - 1] = L'\0';
    }

    return true;
}

bool IsCharacterInfoPlayable(const CharacterSet::CharacterInfo* charInfo)
{
    // ApplyCharacterSelectEquipFields takes the base, the system and the ship as they are; an
    // unknown one crashes the client later.
    if (IsSetID(charInfo->BaseID))
    {
        if (Universe::GetBase(charInfo->BaseID) == nullptr)
            return false;
    }
    else if (Universe::GetSystem(charInfo->SystemID) == nullptr)
    {
        return false;
    }
    if (IsSetID(charInfo->ShipArchetype) &&
        Archetype::GetShip(charInfo->ShipArchetype) == nullptr)
        return false;
    return true;
}

// Retail: 0x005aa9c0
void CharacterSelectReceiveCharacterInfo(const CharacterSet& set)
{
    g_LoginMgr.SetCharacterInfoArrived(true);

    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (set.Characters.Traverse(node, true))
    {
        const CharacterSet::CharacterInfo* source = node->Data;
        CharacterSet::CharacterInfo* copy = new CharacterSet::CharacterInfo();
        copy->ID = source->ID;
        copy->IsRestart = source->IsRestart;
        copy->IsAutoSave = source->IsAutoSave;
        copy->Name = source->Name;
        copy->Description = source->Description;
        copy->DescripStrID = source->DescripStrID;
        copy->TimestampLow = source->TimestampLow;
        copy->TimestampHigh = source->TimestampHigh;
        copy->ShipArchetype = source->ShipArchetype;
        copy->Money = source->Money;
        copy->NumKills = source->NumKills;
        copy->NumMissionSuccesses = source->NumMissionSuccesses;
        copy->NumMissionFailures = source->NumMissionFailures;
        copy->HullStatus = source->HullStatus;
        copy->Equipment = source->Equipment;
        copy->CollisionGroups = source->CollisionGroups;
        copy->SystemID = source->SystemID;
        copy->BaseID = source->BaseID;
        copy->LocationID = source->LocationID;
        copy->VoiceID = source->VoiceID;
        copy->Rank = source->Rank;
        copy->ComCostume.CopyFrom(&source->ComCostume);
        copy->BaseCostume.CopyFrom(&source->BaseCostume);
        g_LoginMgr.Characters.Append(copy);
    }

    g_LoginMgr.SaveFailureCount = set.SaveFailureCount;
}

wchar_t* GetPlayerCharacterName()
{
    return s_PlayerCharacterName;
}

void NotifyCharacterSelectComplete(const ServerCharSelectVerifiedInfo& response)
{
    SetPlayerRepVibe(response.VibeHandle);
    ForgetPlayerReputations();

    if (!SinglePlayer())
    {
        Reputation::Vibe::SetClientID(response.VibeHandle, GetPlayerConnectionID());
    }

    double clientTime;
    BitCopy(clientTime, response.ServerTime);
    SeedClientAccumulatedTime(clientTime);
}
