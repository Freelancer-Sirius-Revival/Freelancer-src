// The bases and rooms of the server with their characters, behaviors, ambient scripts, mission
// offers and news. See BaseDB.h.
//
// Retail: Server.dll, Server\gf\BaseDB.cpp.

#include "BaseDB.h"
#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/PlayerData.h"
#include "Common/Reputation.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "RPC/IClient.h"
#include "DACOM/DACOM.h"
#include "../AntiCheat.h"
#include "../HandlePool.h"
#include "../ServerInternal.h"
#include <cstring>

// Helpers local to this file.
namespace
{
    HandlePool s_CharacterHandles;
    HandlePool s_BehaviorHandles;
    HandlePool s_AmbientScriptHandles;
    HandlePool s_MissionVendorHandles;
    HandlePool s_NewsHandles;

    // The key of a character is its handle + 1. -1 without a free handle.
    int AllocateCharacterKey()
    {
        unsigned int const handle = s_CharacterHandles.Allocate();
        return handle != HandlePool::NO_HANDLE ? (int)handle + 1 : (int)NO_BASE_DB_HANDLE;
    }

    // The room or base of a record. null and an error in the log for an unknown handle.
    template <typename TOwner>
    TOwner* FindOwner(std::map<unsigned int, TOwner*> const& owners, unsigned int handle, char const* kind)
    {
        auto const it = owners.find(handle);
        if (it != owners.end())
            return it->second;
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find %s %u\n", __FILE__, __LINE__, kind, handle);
        return nullptr;
    }

    // false when the list has the session already.
    bool AddSession(std::list<GameClientID>& sessions, GameClientID sessionID)
    {
        if (std::find(sessions.begin(), sessions.end(), sessionID) != sessions.end())
            return false;
        sessions.push_back(sessionID);
        return true;
    }
} // namespace

// Retail: 0x06d118c0
void CCharacterRecord::SendUpdate(GameClientID sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateChar(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// Retail: 0x06d11910
void CCharacterRecord::SendDestroy(GameClientID sessionID)
{
    g_ClientInterface->SendServerGFDestroyCharacter(sessionID, Props.RoomID, Props.GetKey());
}

// Retail: 0x06d11950
void CBehaviorRecord::SendUpdate(GameClientID sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    Props.Marshal(&buf);
    g_ClientInterface->SendServerGFScriptBehavior(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
    AntiCheat::OnRoomSent(sessionID, Props.RelocateLocationID);
}

// Retail: 0x06d119a0
void CBehaviorRecord::SendDestroy(GameClientID sessionID)
{
    g_ClientInterface->SendServerGFDestroyScriptBehavior(sessionID, Props.LocationID, (unsigned int)Props.BehaviorID);
}

// Retail: 0x06d119d0
void CAmbientScriptRecord::SendUpdate(GameClientID sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateAmbientScript(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// Retail: 0x06d11a20
void CAmbientScriptRecord::SendDestroy(GameClientID sessionID)
{
    g_ClientInterface->SendServerGFDestroyAmbientScript(sessionID, Props.RoomID, (unsigned int)Props.GetKey());
}

// Retail: 0x06d11a50
void CMissionComputerRecord::SendUpdate(GameClientID sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateMissionComputer(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// Retail: 0x06d11aa0
void CMissionComputerRecord::SendDestroy(GameClientID sessionID)
{
    g_ClientInterface->SendServerGFDestroyMissionComputer(sessionID, Props.BaseID, (unsigned int)Props.GetKey());
}

// Retail: 0x06d11ad0
void CNewsBroadcastRecord::SendUpdate(GameClientID sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateNewsBroadcast(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// Retail: 0x06d11b20
void CNewsBroadcastRecord::SendDestroy(GameClientID sessionID)
{
    g_ClientInterface->SendServerGFDestroyNewsBroadcast(sessionID, Props.BaseID, (unsigned int)Props.GetKey());
}

// Creates the character of the player.
// Retail: 0x06d11ee0
void RoomEntry::Enter(GameClientID sessionID)
{
    int const handle = AllocateCharacterKey();
    std::unique_ptr<CCharacterRecord> record = std::make_unique<CCharacterRecord>();
    record->Props.Key = (unsigned int)handle;
    record->Props.SessionID = sessionID;
    record->Props.RoomID = RoomID;
    PlayerData const& slot = g_Players[sessionID];
    MallocWstrcpy(&record->Props.NameWide, slot.GetCharacterName());

    record->Props.Cost.CopyFrom(&slot.BaseCostume);

    MallocStrcpy(&record->Props.Script, "scripts\\extras\\player_fidget.thn");
    record->Props.VoiceID = (VoiceProfileID)CreateID(slot.Voice);
    record->Props.CharType = SETPOINT_CHAR_PC;
    Characters.Add(std::move(record), NO_CLIENT_ID);
}

// Retail: 0x06d120b0
int RoomEntry::CreateCharacter(CharacterProperties const& props, GameClientID recordFilter)
{
    int const handle = AllocateCharacterKey();
    std::unique_ptr<CCharacterRecord> record = std::make_unique<CCharacterRecord>();
    record->Props = props;
    record->Props.Key = (unsigned int)handle;

    // The posture comes from the placement with the name props.NameAnsi; without one it is
    // SETPOINT_POSTURE_UNSET.
    unsigned int posture = (unsigned int)SETPOINT_POSTURE_UNSET;
    char const* const placementName = props.NameAnsi;
    if (placementName != nullptr)
    {
        int const count = (int)Data->CharacterPlacements.size();
        for (int index = 0; index < count; ++index)
        {
            CharPlaceInfo const* const placement = Data->CharacterPlacements[index];
            if (_stricmp(placement->Name.c_str(), placementName) == 0)
            {
                posture = (unsigned int)placement->Posture;
                break;
            }
        }
    }

    record->Props.CharType = SETPOINT_CHAR_NPC;
    record->Props.Posture = posture;
    Characters.Add(std::move(record), recordFilter);
    return handle;
}

// Retail: 0x06d122f0
unsigned int RoomEntry::CreateBehavior(ScriptBehavior const& props, GameClientID recordFilter)
{
    unsigned int const handle = s_BehaviorHandles.Allocate();
    std::unique_ptr<CBehaviorRecord> record = std::make_unique<CBehaviorRecord>();
    record->Props = props;
    record->Props.BehaviorID = (int)handle;
    Behaviors.Add(std::move(record), recordFilter);
    return handle;
}

// Retail: 0x06d12520
unsigned int RoomEntry::CreateAmbientScript(AmbientScriptProperties const& props, GameClientID recordFilter)
{
    unsigned int const handle = s_AmbientScriptHandles.Allocate();
    std::unique_ptr<CAmbientScriptRecord> record = std::make_unique<CAmbientScriptRecord>();
    record->Props = props;
    record->Props.Key = (int)handle;
    AmbientScripts.Add(std::move(record), recordFilter);
    return handle;
}

// The key of the first character on the placement that the session can see, 0 for none.
// placementIndex is not tested.
// Retail: 0x06d127d0
unsigned int RoomEntry::GetCharacterOnPlacement(GameClientID sessionFilter, int placementIndex) const
{
    char const* const placementName = Data->CharacterPlacements.data()[placementIndex]->Name.c_str();
    for (std::unique_ptr<CCharacterRecord> const& record : Characters.GetRecords())
    {
        if (record->Props.NameAnsi == nullptr)
            continue;
        if (_stricmp(record->Props.NameAnsi, placementName) != 0)
            continue;
        if (CBroadcastRecord::SessionPasses(sessionFilter, record->GetFilter()))
            return record->Props.GetKey();
    }
    return 0;
}

// The data of the rooms still belongs to source.
// Retail: 0x06d12b30
void BaseEntry::Load(BaseData* source)
{
    Data = source;
    BaseID = source->BaseID;
    Rooms = std::vector<RoomEntry>(source->Rooms.size());
    size_t index = 0;
    for (RoomData* const room : source->Rooms)
        Rooms[index++].SetLocation(room->BaseID, room->RoomID, room);
}

// The start room of the first behavior that has one, otherwise 0.
BaseRoomID BaseEntry::FindBehaviorStartRoom() const
{
    for (RoomEntry const& room : Rooms)
    {
        for (std::unique_ptr<CBehaviorRecord> const& behavior : room.Behaviors.GetRecords())
        {
            if (behavior->Props.StartRoomLocationID != NO_ROOM_ID)
                return behavior->Props.StartRoomLocationID;
        }
    }
    return NO_ROOM_ID;
}

// A start room of a behavior replaces that of the base.
// Retail: 0x06d12be0
void BaseEntry::SendStartRoom(GameClientID sessionID)
{
    BaseRoomID const defaultRoom = Data->StartRoomID;
    if (defaultRoom == NO_ROOM_ID)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No start room in base %s\n", __FILE__, __LINE__, FormatLogID((unsigned int)Data->BaseID));
    }

    BaseRoomID const behaviorRoom = FindBehaviorStartRoom();
    g_ClientInterface->SendServerSetStartRoom(sessionID, BaseID, behaviorRoom != NO_ROOM_ID ? behaviorRoom : defaultRoom);
}

// Retail: 0x06d13070
unsigned int BaseEntry::CreateMissionVendor(MissionVendorProperties const& props, GameClientID recordFilter)
{
    unsigned int const handle = s_MissionVendorHandles.Allocate();
    std::unique_ptr<CMissionComputerRecord> record = std::make_unique<CMissionComputerRecord>();
    record->Props = props;
    record->Props.Key = (int)handle;
    MissionVendors.Add(std::move(record), recordFilter);
    return handle;
}

// Only to this session.
// Retail: 0x06d13270
void BaseEntry::MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                           GameClientID sessionID)
{
    MissionVendorAcceptanceInfo acceptance;
    acceptance.Key = (int)handle;
    acceptance.TargetID = BaseID;
    acceptance.Accepted = accepted;
    acceptance.Reason = reason;
    MarshalBuffer buf;
    buf.UseDefault();
    acceptance.Marshal(&buf);
    g_ClientInterface->SendServerGFMissionVendorAcceptance(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// Retail: 0x06d13350
unsigned int BaseEntry::CreateNewsBroadcast(NewsBroadcastProperties const& props, GameClientID recordFilter)
{
    unsigned int const handle = s_NewsHandles.Allocate();
    std::unique_ptr<CNewsBroadcastRecord> record = std::make_unique<CNewsBroadcastRecord>();
    record->Props = props;
    record->Props.Key = (int)handle;
    NewsBroadcasts.Add(std::move(record), recordFilter);
    return handle;
}

// Variables local to this file.
namespace
{
    BaseDB s_BaseDB;
} // namespace

// Retail: 0x06d15650
BaseDB* GetBaseDB()
{
    return &s_BaseDB;
}

// Retail: 0x06d18840
void Server_InitBases()
{
    GetBaseDB()->Init();
}

// Retail: 0x06d18850
void Server_ShutdownBases()
{
    GetBaseDB()->Shutdown();
}

// Retail: 0x06d18860
void Server_UpdateBases(float deltaTime)
{
    GetBaseDB()->Update(deltaTime);
}

// Must not be called twice without Shutdown.
// Retail: 0x06d13cc0
void BaseDB::Init()
{
    std::list<BaseData*> const& baseData = *BaseDataListGet()->GetBaseDataList();
    m_Bases = std::vector<BaseEntry>(baseData.size());
    size_t index = 0;
    for (BaseData* const data : baseData)
        m_Bases[index++].Load(data);

    for (BaseEntry& base : m_Bases)
    {
        m_BaseMap.emplace(base.BaseID, &base);
        for (RoomEntry& room : base.Rooms)
            m_LocationMap.emplace(room.RoomID, &room);
    }
}

// Retail: 0x06d13bf0
void BaseDB::Shutdown()
{
    m_BaseMap.clear();
    m_LocationMap.clear();
    m_CharacterMap.clear();
    m_BehaviorMap.clear();
    m_MissionVendorMap.clear();
    m_NewsMap.clear();
    m_AmbientScriptMap.clear();
    m_Bases.clear();
}

// The rooms come before their base.
// Retail: 0x06d13ef0
void BaseDB::Update(float deltaTime)
{
    (void)deltaTime;
    for (BaseEntry& base : m_Bases)
    {
        if (base.Sessions.empty())
            continue;

        for (RoomEntry& room : base.Rooms)
        {
            room.Characters.BroadcastChanges();
            room.Behaviors.BroadcastChanges();
            room.AmbientScripts.BroadcastChanges();
        }
        base.MissionVendors.BroadcastChanges();
        base.NewsBroadcasts.BroadcastChanges();
    }
}

// Retail: 0x06d140f0
BaseEntry* BaseDB::FindBase(UniverseBaseID id)
{
    std::map<UniverseBaseID, BaseEntry*>::iterator it = m_BaseMap.find(id);
    if (it != m_BaseMap.end())
        return it->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %s is invalid\n", __FILE__, __LINE__, FormatLogID((unsigned int)id));
    return nullptr;
}

// Retail: 0x06d14170
RoomEntry* BaseDB::FindLocation(BaseRoomID id)
{
    std::map<BaseRoomID, RoomEntry*>::iterator it = m_LocationMap.find(id);
    if (it != m_LocationMap.end())
        return it->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %s is invalid\n", __FILE__, __LINE__, FormatLogID((unsigned int)id));
    return nullptr;
}

// Loads the data of all rooms.
// Retail: 0x06d14230
void BaseDB::LoadBase(UniverseBaseID id)
{
    BaseEntry const* const base = FindBase(id);
    if (base == nullptr)
        return;
    for (RoomEntry const& room : base->Rooms)
        room.Data->Load();
}

// Only tests the id; the rooms stay loaded.
// Retail: 0x06d142c0
void BaseDB::UnloadBase(UniverseBaseID id)
{
    FindBase(id);
}

// Creates the character of the player. LocationInfo starts the updates.
// Retail: 0x06d14350
void BaseDB::EnterLocation(GameClientID sessionID, BaseRoomID id)
{
    RoomEntry* const room = FindLocation(id);
    if (room != nullptr)
        room->Enter(sessionID);
}

// Removes the character of the player.
// Retail: 0x06d143e0
void BaseDB::ExitLocation(GameClientID sessionID, BaseRoomID id)
{
    RoomEntry* const room = FindLocation(id);
    if (room == nullptr)
        return;

    for (std::unique_ptr<CCharacterRecord> const& record : room->Characters.GetRecords())
    {
        if (record->Props.SessionID != sessionID)
            continue;
        unsigned int const key = record->Props.GetKey();
        if (IsSetID(key))
        {
            room->Characters.Remove(key);
            s_CharacterHandles.Free(key - 1);
        }
        return;
    }
}

// full starts the updates and sends the start room, offers and news, each list with a message at
// its end. Otherwise the updates stop.
// Retail: 0x06d14570
void BaseDB::BaseInfo(GameClientID sessionID, UniverseBaseID id, bool full)
{
    BaseEntry* const base = FindBase(id);
    if (base == nullptr)
        return;
    if (!full)
    {
        base->Sessions.remove(sessionID);
        return;
    }
    if (!AddSession(base->Sessions, sessionID))
        return;
    base->SendStartRoom(sessionID);
    base->MissionVendors.SendAll(sessionID);
    g_ClientInterface->SendServerGFCompleteMissionComputerList(sessionID, base->BaseID);
    base->NewsBroadcasts.SendAll(sessionID);
    g_ClientInterface->SendServerGFCompleteNewsBroadcastList(sessionID, base->BaseID);
}

// The same for a room: characters, behaviors and ambient scripts.
// Retail: 0x06d146e0
void BaseDB::LocationInfo(GameClientID sessionID, BaseRoomID id, bool full)
{
    RoomEntry* const room = FindLocation(id);
    if (room == nullptr)
        return;
    if (!full)
    {
        room->Sessions.remove(sessionID);
        return;
    }
    if (!AddSession(room->Sessions, sessionID))
        return;
    room->Characters.SendAll(sessionID);
    g_ClientInterface->SendServerGFCompleteCharList(sessionID, room->RoomID);
    room->Behaviors.SendAll(sessionID);
    g_ClientInterface->SendServerGFCompleteScriptBehaviorList(sessionID, room->RoomID);
    room->AmbientScripts.SendAll(sessionID);
    g_ClientInterface->SendServerGFCompleteAmbientScriptList(sessionID, room->RoomID);
}

void BaseDB::RemoveSession(GameClientID sessionID)
{
    for (BaseEntry& base : m_Bases)
    {
        base.Sessions.remove(sessionID);
        for (RoomEntry& room : base.Rooms)
            room.Sessions.remove(sessionID);
    }
}

// NO_BASE_DB_HANDLE for an unknown room or when there is no free handle.
// Retail: 0x06d14870
int BaseDB::CreateCharacter(CharacterProperties const& props, GameClientID recordFilter)
{
    RoomEntry* const room = FindLocation(props.RoomID);
    if (room == nullptr)
        return (int)NO_BASE_DB_HANDLE;
    int const key = room->CreateCharacter(props, recordFilter);
    m_CharacterMap.emplace((unsigned int)key, room);
    return key;
}

// Retail: 0x06d149c0
void BaseDB::DestroyCharacter(unsigned int handle)
{
    RoomEntry* const room = FindOwner(m_CharacterMap, handle, "npc character");
    if (room == nullptr)
        return;
    room->Characters.Remove(handle);
    s_CharacterHandles.Free(handle - 1);
    m_CharacterMap.erase(handle);
}

// Sent with the next update.
// Retail: 0x06d14ac0
void BaseDB::SetCharacterBehavior(unsigned int handle, unsigned long behavior)
{
    RoomEntry const* const room = FindOwner(m_CharacterMap, handle, "npc character");
    if (room == nullptr)
        return;
    // Without free handles several characters have the handle -1, and the room can be the wrong
    // one.
    CCharacterRecord* const record = room->Characters.Find(handle);
    if (record == nullptr)
        return;
    record->Props.BehaviorID = (unsigned int)behavior;
    record->Dirty = true;
}

// NO_BASE_DB_HANDLE for an unknown room or when there is no free handle.
// Retail: 0x06d14b70
unsigned int BaseDB::CreateBehavior(ScriptBehavior const& props, GameClientID recordFilter)
{
    RoomEntry* const room = FindLocation(props.LocationID);
    if (room == nullptr)
        return NO_BASE_DB_HANDLE;
    unsigned int const handle = room->CreateBehavior(props, recordFilter);
    m_BehaviorMap.emplace(handle, room);
    return handle;
}

// Retail: 0x06d14cc0
void BaseDB::DestroyBehavior(unsigned long handle)
{
    RoomEntry* const room = FindOwner(m_BehaviorMap, handle, "behavior");
    if (room == nullptr)
        return;
    room->Behaviors.Remove(handle);
    s_BehaviorHandles.Free(handle);
    m_BehaviorMap.erase(handle);
}

// NO_BASE_DB_HANDLE for an unknown base or when there is no free handle.
// Retail: 0x06d14dc0
unsigned int BaseDB::CreateMissionVendor(MissionVendorProperties const& props, GameClientID recordFilter)
{
    BaseEntry* const base = FindBase(props.BaseID);
    if (base == nullptr)
        return NO_BASE_DB_HANDLE;
    unsigned int const handle = base->CreateMissionVendor(props, recordFilter);
    m_MissionVendorMap.emplace(handle, base);
    return handle;
}

// Retail: 0x06d14f10
void BaseDB::DestroyMissionVendor(unsigned long handle)
{
    BaseEntry* const base = FindOwner(m_MissionVendorMap, handle, "mission vendor offer");
    if (base == nullptr)
        return;
    base->MissionVendors.Remove(handle);
    s_MissionVendorHandles.Free(handle);
    m_MissionVendorMap.erase(handle);
}

// 0 for an unknown base.
// Retail: 0x06d15010
int BaseDB::CountMissionVendors(UniverseBaseID id, GameClientID sessionFilter)
{
    BaseEntry const* const base = FindBase(id);
    if (base == nullptr)
        return 0;
    int count = 0;
    for (std::unique_ptr<CMissionComputerRecord> const& offer : base->MissionVendors.GetRecords())
    {
        if (CBroadcastRecord::SessionPasses(sessionFilter, offer->GetFilter()))
            ++count;
    }
    return count;
}

// Retail: 0x06d150a0
void BaseDB::MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                       GameClientID sessionID)
{
    BaseEntry* const base = FindOwner(m_MissionVendorMap, handle, "mission vendor offer");
    if (base != nullptr)
        base->MissionVendorAcceptance(handle, accepted, reason, sessionID);
}

// NO_BASE_DB_HANDLE for an unknown base or when there is no free handle.
// Retail: 0x06d15140
unsigned int BaseDB::CreateNewsBroadcast(NewsBroadcastProperties const& props, GameClientID recordFilter)
{
    BaseEntry* const base = FindBase(props.BaseID);
    if (base == nullptr)
        return NO_BASE_DB_HANDLE;
    unsigned int const handle = base->CreateNewsBroadcast(props, recordFilter);
    m_NewsMap.emplace(handle, base);
    return handle;
}

// Retail: 0x06d15290
void BaseDB::DestroyNewsBroadcast(unsigned long handle)
{
    BaseEntry* const base = FindOwner(m_NewsMap, handle, "news broadcast");
    if (base == nullptr)
        return;
    base->NewsBroadcasts.Remove(handle);
    s_NewsHandles.Free(handle);
    m_NewsMap.erase(handle);
}

// NO_BASE_DB_HANDLE for an unknown room or when there is no free handle.
// Retail: 0x06d15390
unsigned int BaseDB::CreateAmbientScript(AmbientScriptProperties const& props, GameClientID recordFilter)
{
    RoomEntry* const room = FindLocation(props.RoomID);
    if (room == nullptr)
        return NO_BASE_DB_HANDLE;
    unsigned int const handle = room->CreateAmbientScript(props, recordFilter);
    m_AmbientScriptMap.emplace(handle, room);
    return handle;
}

// Retail: 0x06d15510
void BaseDB::DestroyAmbientScript(unsigned long handle)
{
    RoomEntry* const room = FindOwner(m_AmbientScriptMap, handle, "ambient script");
    if (room == nullptr)
        return;
    room->AmbientScripts.Remove(handle);
    s_AmbientScriptHandles.Free(handle);
    m_AmbientScriptMap.erase(handle);
}
