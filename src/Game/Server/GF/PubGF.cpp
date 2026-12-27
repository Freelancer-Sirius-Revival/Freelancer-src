// The pub::GF functions: bases, rooms, characters, mission offers, news and ambient scripts. What
// they create is in the BaseDB.
//
// Retail: Server.dll, Server\gf\pubGF.cpp.

#include "Server/Pub.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "BaseDB.h"
#include "Common/PhySys.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "RPC/IClient.h"
#include "Common/AsteroidSystem.h"
#include "../ServerInternal.h"
#include <windows.h>
#include <cstring>

// Constants local to this file.
namespace
{
    constexpr int PLACEMENT_ZONE_GROUP = 0; // zg/
    constexpr int PLACEMENT_ZONE_SCRIPT = 1; // zs/
} // namespace

namespace pub
{
namespace GF
{

// Does not test whether the base exists.
// Retail: 0x06d17ca0
SERVER_API UniverseBaseID __cdecl FindBase(const char* name)
{
    return (UniverseBaseID)CreateID(name);
}

// Does not test whether the room exists.
// Retail: 0x06d17cc0
SERVER_API BaseRoomID __cdecl FindLocation(UniverseBaseID baseID, const char* name)
{
    return MakeLocationID(baseID, name);
}

// Retail: 0x06d17ce0
SERVER_API BaseRoomID __cdecl GetSpaceflightLocation()
{
    return (BaseRoomID)g_SpaceflightLocationID.ID;
}

// The base found last.
static UniverseBaseID s_CachedBasePosID = NO_BASE_ID;

static Vector s_CachedBasePos = { 0, 0, 0 };

// The system must exist.
// Retail: 0x06d17d20
SERVER_API int __cdecl GetBasePosition(const StarSystemID& systemID, const UniverseBaseID& baseID, Vector& outPos)
{
    if (!IsSetID(baseID)) return PUB_RESULT_NOT_FOUND;
    if (!IsSetID(systemID)) return PUB_RESULT_NOT_FOUND;

    if (baseID == s_CachedBasePosID)
    {
        outPos = s_CachedBasePos;
        return 0;
    }

    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    Universe::SystemObject record;

    unsigned int const count = (unsigned int)sys->GetObjectCount();
    for (unsigned int index = 0; index < count; ++index)
    {
        if (!sys->GetSystemObject(index, &record)) continue;
        if (record.DockWith != baseID) continue;
        s_CachedBasePosID = baseID;
        s_CachedBasePos = record.Pos;
        outPos = record.Pos;
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

// Retail: 0x06d17e70
SERVER_API void __cdecl GetCostumeByID(int id, Costume& outCostume)
{
    GetCostumeDescriptions()->GetCostume(id, outCostume);
}

// 0 for an unknown name.
// Retail: 0x06d17e90
SERVER_API int __cdecl GetBodyPart(const char* name, BodypartType typeID)
{
    Bodypart const* bodyPart = GetCostumeDescriptions()->FindBodypart(typeID, name);
    if (bodyPart) return (int)bodyPart->ID;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find bodypart %s\n",
          __FILE__, __LINE__, name);
    return 0;
}

// 0 for an unknown name.
// Retail: 0x06d17ee0
SERVER_API int __cdecl GetAccessory(const char* name)
{
    Accessory const* accessory = GetCostumeDescriptions()->FindAccessory(name);
    if (accessory) return (int)accessory->ID;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find accessory %s\n",
          __FILE__, __LINE__, name);
    return 0;
}

// Retail: 0x06d17f30
SERVER_API unsigned int __cdecl CharacterCreate(const CharacterDescription& description)
{
    CharacterProperties props;
    props.Init(description);
    return (unsigned int)GetBaseDB()->CreateCharacter(props, description.Filter);
}

// Sets *handle to 0.
// Retail: 0x06d17fb0
SERVER_API void __cdecl CharacterDestroy(unsigned int* handle)
{
    if (IsSetID(*handle))
    {
        GetBaseDB()->DestroyCharacter(*handle);
        *handle = 0;
    }
}

// Retail: 0x06d17fe0
SERVER_API void __cdecl CharacterSetBehavior(unsigned int characterID, unsigned long behaviorHandle)
{
    GetBaseDB()->SetCharacterBehavior(characterID, behaviorHandle);
}

// Retail: 0x06d18000
SERVER_API unsigned long __cdecl CharacterBehaviorCreate(const CharacterBehaviorDescription& description)
{
    ScriptBehavior behavior;
    behavior.Init(description);
    return GetBaseDB()->CreateBehavior(behavior, description.Filter);
}

// Sets *handle to NO_BASE_DB_HANDLE.
// Retail: 0x06d18090
SERVER_API void __cdecl CharacterBehaviorDestroy(unsigned long* handle)
{
    if (*handle != NO_BASE_DB_HANDLE)
    {
        GetBaseDB()->DestroyBehavior(*handle);
        *handle = NO_BASE_DB_HANDLE;
    }
}

// Retail: 0x06d180c0
SERVER_API int __cdecl GetCostumeSkeletonGender(Costume const& desc, CostumeGender& outGender)
{
    outGender = (CostumeGender)GetCostumeDescriptions()->GetCostumeGender(desc);
    return 0;
}

// Placements of characters in a room. index is not tested.

// Retail: 0x06d180e0
SERVER_API int __cdecl GetNumCharacterPlacements(BaseRoomID locationID)
{
    RoomEntry const* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return 0;
    RoomData const* room = entry->Data;
    return (int)room->CharacterPlacements.size();
}

// -1 in outIndex and the result -3 for an unknown name; PUB_RESULT_NOT_FOUND for an unknown room
// leaves outIndex unchanged.
// Retail: 0x06d18100
SERVER_API int __cdecl GetCharacterPlacementByName(BaseRoomID locationID, const char* name, int& outIndex)
{
    RoomEntry const* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return PUB_RESULT_NOT_FOUND;
    RoomData const* room = entry->Data;
    for (unsigned int i = 0; i < room->CharacterPlacements.size(); i++)
    {
        CharPlaceInfo const* placement = room->CharacterPlacements[i];
        if (_stricmp(placement->Name.c_str(), name) == 0)
        {
            outIndex = (int)i;
            return 0;
        }
    }
    outIndex = NO_CHARACTER_PLACEMENT;
    return -3;
}

// "" for an unknown room.
// Retail: 0x06d18140
SERVER_API const char* __cdecl GetCharacterPlacementName(BaseRoomID locationID, int index)
{
    RoomEntry const* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return "";
    RoomData const* room = entry->Data;
    return room->CharacterPlacements[index]->Name.c_str();
}

// SETPOINT_CHAR_NPC for an unknown room.
// Retail: 0x06d18170
SERVER_API SetpointCharType __cdecl GetCharacterPlacementOccupancy(BaseRoomID locationID, int index)
{
    RoomEntry const* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return SETPOINT_CHAR_NPC;
    RoomData const* room = entry->Data;
    return (SetpointCharType)room->CharacterPlacements[index]->CharType;
}

// An unknown room leaves outPosture unchanged.
// Retail: 0x06d181a0
SERVER_API int __cdecl GetCharacterPlacementPosture(BaseRoomID locationID, int index, SetpointPosture& outPosture)
{
    RoomEntry const* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return PUB_RESULT_NOT_FOUND;
    RoomData const* room = entry->Data;
    outPosture = (SetpointPosture)room->CharacterPlacements[index]->Posture;
    return 0;
}

// A placement of a zone group, "zg/".
// Retail: 0x06d181e0
SERVER_API bool __cdecl IsCharacterPlacementNormal(BaseRoomID locationID, int index)
{
    RoomEntry const* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return true;
    RoomData const* room = entry->Data;
    return room->CharacterPlacements[index]->ZoneScript == PLACEMENT_ZONE_GROUP;
}

// A placement of a zone script, "zs/".
// Retail: 0x06d18210
SERVER_API bool __cdecl IsCharacterPlacementSpecial(BaseRoomID locationID, int index)
{
    RoomEntry const* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return false;
    RoomData const* room = entry->Data;
    return room->CharacterPlacements[index]->ZoneScript == PLACEMENT_ZONE_SCRIPT;
}

// retail: EnumerateCharacterPlacementIni
// Retail: 0x06d18250
SERVER_API void __cdecl EnumerateCharacterPlacementINI(BaseRoomID locationID,
    void (__cdecl *callback)(int, INIReader*, void*), void* context)
{
    RoomEntry const* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return;
    RoomData const* room = entry->Data;
    room->EnumerateCharacterPlacementINI(callback, context);
}

// The key of the first character that filterID can see, 0 for none.
// Retail: 0x06d18280
SERVER_API unsigned int __cdecl GetCharacterOnPlacement(BaseRoomID locationID, GameClientID filterID, int placementIndex)
{
    RoomEntry const* room = GetBaseDB()->FindLocation(locationID);
    if (!room) return 0;
    return room->GetCharacterOnPlacement(filterID, placementIndex);
}

// false for a placement without a name.
// Retail: 0x06d182b0
SERVER_API bool __cdecl GetCharacterPlacementProperties(BaseRoomID locationID, int index, SetpointProperties* outProps)
{
    RoomEntry const* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return false;
    RoomData const* room = entry->Data;
    CharPlaceInfo const* placement = room->CharacterPlacements[index];
    outProps->ExtractFromName(placement->Name.c_str());
    return outProps->Valid;
}

// Retail: 0x06d18300
SERVER_API const char* __cdecl FormCharacterPlacementName(SetpointProperties const* props)
{
    return props->CombineToName();
}

// Retail: 0x06d18310
SERVER_API unsigned long __cdecl MissionVendorOfferCreate(const MissionVendorOfferDescription& description)
{
    MissionVendorProperties props;
    props.Init(description);
    return GetBaseDB()->CreateMissionVendor(props, description.Filter);
}

// Retail: 0x06d18390
SERVER_API void __cdecl MissionVendorOfferDestroy(unsigned long* handle)
{
    if (*handle != NO_BASE_DB_HANDLE)
    {
        GetBaseDB()->DestroyMissionVendor(*handle);
        *handle = NO_BASE_DB_HANDLE;
    }
}

// The offers that the session can see; 0 counts all.
// Retail: 0x06d183c0
SERVER_API int __cdecl GetMissionVendorOfferCount(UniverseBaseID baseID, GameClientID sessionFilter)
{
    return GetBaseDB()->CountMissionVendors(baseID, sessionFilter);
}

// Retail: 0x06d183e0
SERVER_API void __cdecl MissionVendorAcceptance(unsigned long handle, bool accepted, const FmtStr& reasonFmtstr, GameClientID sessionID)
{
    GetBaseDB()->MissionVendorAcceptance(handle, accepted, reasonFmtstr, sessionID);
}

// Retail: 0x06d18410
SERVER_API int __cdecl ReportWhyMissionVendorEmpty(GameClientID clientID, MVEmptyReason reason)
{
    g_ClientInterface->SendServerGFMissionVendorWhyEmpty(clientID, (unsigned int)reason);
    return 0;
}

// Retail: 0x06d18430
SERVER_API unsigned long __cdecl NewsBroadcastCreate(const NewsBroadcastDescription& description)
{
    NewsBroadcastProperties props;
    props.Init(description);
    return GetBaseDB()->CreateNewsBroadcast(props, description.Filter);
}

// Retail: 0x06d184b0
SERVER_API void __cdecl NewsBroadcastDestroy(unsigned long* handle)
{
    if (*handle != NO_BASE_DB_HANDLE)
    {
        GetBaseDB()->DestroyNewsBroadcast(*handle);
        *handle = NO_BASE_DB_HANDLE;
    }
}

// Retail: 0x06d184e0
SERVER_API unsigned long __cdecl AmbientScriptCreate(const AmbientScriptDescription& description)
{
    AmbientScriptProperties props;
    props.Init(description);
    return GetBaseDB()->CreateAmbientScript(props, description.Filter);
}

// Retail: 0x06d18560
SERVER_API void __cdecl AmbientScriptDestroy(unsigned long* handle)
{
    if (*handle != NO_BASE_DB_HANDLE)
    {
        GetBaseDB()->DestroyAmbientScript(*handle);
        *handle = NO_BASE_DB_HANDLE;
    }
}

// 1.0 on a multiplayer server.
// Retail: 0x06d18590
SERVER_API float __cdecl GetRTCPerformanceSlider() // retail: GetRtcPerformanceSlider
{
    if (!IsMPServer())
    {
        return RtcSlider::GetSlider();
    }
    return 1.0f;
}

} // namespace GF
} // namespace pub
