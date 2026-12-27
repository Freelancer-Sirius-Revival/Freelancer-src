// The list of saved characters that FLPACKET_SERVER_CHARACTERINFO carries. Server.dll,
// rpclocal.dll and freelancer.exe share it.
//
// Retail: Server.dll, class CCharacterSet (RTTI OwnerList<CCharacterSet::CharacterInfo>).

#pragma once

#include "IServerTypes.h"
#include "Common/Archetype.h"
#include "Common/Costume.h"
#include "Common/EquipDesc.h"
#include "Common/MetaList.h"

#include <list>
#include <string>

class CharacterSet
{
public:
    struct CharacterInfo;

    // Owns the records.
    COwnerList<CharacterInfo> Characters;

    // Saves that failed since the last list; the server then sets its counter to 0. The client
    // shows it. Stays 0 in the empty reply to CharacterInfoReq.
    unsigned int SaveFailureCount;

    // Defined below, behind the specialisation of OwnerListDeleteData, because it instantiates
    // Free.
    CharacterSet();
};

// One saved character, made from the members of PlayerData::SavedCharacter with the same names.
struct CharacterSet::CharacterInfo
{
    // The description of every autosave.
    enum : unsigned int { AUTOSAVE_DESCRIP_STRID = 0x65c };

    CharacterID ID;                // the key of SavedCharacters
    // "Restart.fl" and "AutoSave.fl", without regard to case. Both come first in the list.
    bool IsRestart;
    bool IsAutoSave;
    std::wstring Name;
    std::wstring Description;        // empty for the autosave
    unsigned int DescripStrID;       // AUTOSAVE_DESCRIP_STRID for the autosave
    // A FILETIME.
    unsigned int TimestampLow;
    unsigned int TimestampHigh;
    GameArchetypeID ShipArchetype;
    int Money;
    int NumKills;
    int NumMissionSuccesses;
    int NumMissionFailures;
    float HullStatus;
    EquipDescList Equipment;
    std::list<CollisionGroupDesc> CollisionGroups;
    StarSystemID SystemID;
    UniverseBaseID BaseID;
    BaseRoomID LocationID;
    VoiceProfileID VoiceID;          // the id of SavedCharacter::Voice
    unsigned int Rank;
    Costume ComCostume;
    Costume BaseCostume;

    // The accessory ids are not set; readers go only up to AccessoryCount.
    CharacterInfo()
        : IsRestart(false), IsAutoSave(false), DescripStrID(0), TimestampLow(0), TimestampHigh(0),
          ShipArchetype(NO_ARCHETYPE_ID), Money(0), NumKills(0), NumMissionSuccesses(0),
          NumMissionFailures(0), HullStatus(0.0f), SystemID(NO_SYSTEM_ID), BaseID(NO_BASE_ID), LocationID(NO_ROOM_ID),
          VoiceID(NO_VOICE_ID), Rank(0)
    {
        ComCostume.PartIDs[COSTUME_HEAD] = 0;
        ComCostume.PartIDs[COSTUME_BODY] = 0;
        ComCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
        ComCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
        ComCostume.AccessoryCount = 0;
        BaseCostume.PartIDs[COSTUME_HEAD] = 0;
        BaseCostume.PartIDs[COSTUME_BODY] = 0;
        BaseCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
        BaseCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
        BaseCostume.AccessoryCount = 0;
    }
};

// The record has members with destructors, so the list must delete it with its type.
template <>
inline void OwnerListDeleteData<CharacterSet::CharacterInfo>(CharacterSet::CharacterInfo* data)
{
    delete data;
}

inline CharacterSet::CharacterSet()
    : Characters(), SaveFailureCount(0)
{
}
