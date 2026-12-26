// BaseDB: the characters, behaviors, ambient scripts, mission offers and news of all bases and
// rooms, and the sessions that get their updates.
//
// Each of them is a record in a list of its room or base. A new record is sent at once, a changed
// one with the next update, to every session of the list that passes the filter of the record.
//
// Retail: Server.dll, Server\gf\BaseDB.cpp.

#pragma once

#include "Common/BaseData.h"
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include <algorithm>
#include <list>
#include <map>
#include <memory>
#include <utility>
#include <vector>

class BaseData;
class RoomData;
struct FmtStr;

// The base of all records. The destructor is not virtual: a record must be deleted with its own
// type.
class CBroadcastRecord  // retail: BroadcastRecord
{
public:
    CBroadcastRecord()
        : m_Filter(NO_CLIENT_ID)
        , Dirty(false)
    {
    }

    virtual void SendUpdate(GameClientID sessionID) = 0;
    virtual void SendDestroy(GameClientID sessionID) = 0;
    virtual bool Matches(const unsigned int& key) const = 0;

    // Whether the session may see the record. A session of 0 sees all records, and a filter of 0
    // lets all sessions pass.
    static bool SessionPasses(GameClientID sessionID, GameClientID recordFilter)
    {
        return sessionID == NO_CLIENT_ID || recordFilter == NO_CLIENT_ID || recordFilter == sessionID;
    }

    GameClientID GetFilter() const { return m_Filter; }
    void SetFilter(GameClientID value) { m_Filter = value; }

protected:
    ~CBroadcastRecord() {}

private:
    GameClientID m_Filter;
public:
    bool Dirty;
};

// A character in a room: an NPC or a player.
class CCharacterRecord : public CBroadcastRecord  // retail: CharacterRecord
{
public:
    void SendUpdate(GameClientID sessionID) override;
    void SendDestroy(GameClientID sessionID) override;
    bool Matches(const unsigned int& key) const override { return Props.GetKey() == key; }

    CharacterProperties Props;
};

// What a character does.
class CBehaviorRecord : public CBroadcastRecord  // retail: BehaviorRecord
{
public:
    void SendUpdate(GameClientID sessionID) override;
    void SendDestroy(GameClientID sessionID) override;
    bool Matches(const unsigned int& key) const override { return (unsigned int)Props.BehaviorID == key; }

    ScriptBehavior Props;
};

class CAmbientScriptRecord : public CBroadcastRecord  // retail: AmbientScriptRecord
{
public:
    void SendUpdate(GameClientID sessionID) override;
    void SendDestroy(GameClientID sessionID) override;
    bool Matches(const unsigned int& key) const override { return (unsigned int)Props.GetKey() == key; }

    AmbientScriptProperties Props;
};

class CMissionComputerRecord : public CBroadcastRecord  // retail: MissionComputerRecord
{
public:
    void SendUpdate(GameClientID sessionID) override;
    void SendDestroy(GameClientID sessionID) override;
    bool Matches(const unsigned int& key) const override { return (unsigned int)Props.GetKey() == key; }

    MissionVendorProperties Props;
};

class CNewsBroadcastRecord : public CBroadcastRecord  // retail: NewsBroadcastRecord
{
public:
    void SendUpdate(GameClientID sessionID) override;
    void SendDestroy(GameClientID sessionID) override;
    bool Matches(const unsigned int& key) const override { return (unsigned int)Props.GetKey() == key; }

    NewsBroadcastProperties Props;
};

// The records of one kind. sessions belongs to the room or base: the sessions that get the updates.
template <typename T>
class RecordList
{
public:
    explicit RecordList(const std::list<GameClientID>& sessions)
        : m_Sessions(sessions)
    {
    }

    // Takes over the record and sends it at once.
    void Add(std::unique_ptr<T> record, GameClientID recordFilter)
    {
        T* const added = record.get();
        added->SetFilter(recordFilter);
        added->Dirty = true;
        m_Records.push_back(std::move(record));
        Broadcast(*added);
        added->Dirty = false;
    }

    // Tells the sessions and deletes the record. Nothing happens for an unknown key.
    void Remove(unsigned int key)
    {
        const auto it = std::find_if(m_Records.begin(), m_Records.end(),
            [key](const std::unique_ptr<T>& record) { return record->Matches(key); });
        if (it == m_Records.end())
            return;
        for (const GameClientID sessionID : m_Sessions)
        {
            if (CBroadcastRecord::SessionPasses(sessionID, (*it)->GetFilter()))
                (*it)->SendDestroy(sessionID);
        }
        m_Records.erase(it);
    }

    // null for an unknown key.
    T* Find(unsigned int key) const
    {
        for (const std::unique_ptr<T>& record : m_Records)
        {
            if (record->Matches(key))
                return record.get();
        }
        return nullptr;
    }

    // Sends one session the records that it may see.
    void SendAll(GameClientID sessionID) const
    {
        for (const std::unique_ptr<T>& record : m_Records)
        {
            if (CBroadcastRecord::SessionPasses(sessionID, record->GetFilter()))
                record->SendUpdate(sessionID);
        }
    }

    // Sends all sessions the records that have changed. Without a session they stay changed.
    void BroadcastChanges()
    {
        if (m_Sessions.empty())
            return;
        for (const std::unique_ptr<T>& record : m_Records)
        {
            if (!record->Dirty)
                continue;
            Broadcast(*record);
            record->Dirty = false;
        }
    }

    const std::list<std::unique_ptr<T>>& GetRecords() const { return m_Records; }

private:
    void Broadcast(T& record) const
    {
        for (const GameClientID sessionID : m_Sessions)
        {
            if (CBroadcastRecord::SessionPasses(sessionID, record.GetFilter()))
                record.SendUpdate(sessionID);
        }
    }

    std::list<std::unique_ptr<T>> m_Records;
    const std::list<GameClientID>& m_Sessions;

    RecordList(const RecordList&) = delete;
    RecordList& operator=(const RecordList&) = delete;
};

constexpr int NO_CHARACTER_PLACEMENT = -1;

class RoomEntry
{
public:
    RoomEntry() = default;

    // Creates the character of the player.
    void Enter(GameClientID sessionID);

    int CreateCharacter(const CharacterProperties& props, GameClientID recordFilter);
    unsigned int CreateBehavior(const ScriptBehavior& props, GameClientID recordFilter);
    unsigned int CreateAmbientScript(const AmbientScriptProperties& props, GameClientID recordFilter);

    unsigned int GetCharacterOnPlacement(GameClientID sessionFilter, int placementIndex) const;

    void SetLocation(UniverseBaseID baseID, BaseRoomID roomID, RoomData* data)
    {
        BaseID = baseID;
        RoomID = roomID;
        Data = data;
    }

    UniverseBaseID BaseID = NO_BASE_ID;
    BaseRoomID RoomID = NO_ROOM_ID;
    RoomData* Data = nullptr;
    // The sessions that get the updates of the room, each one once.
    std::list<GameClientID> Sessions;
    RecordList<CCharacterRecord> Characters{Sessions};
    RecordList<CBehaviorRecord> Behaviors{Sessions};
    RecordList<CAmbientScriptRecord> AmbientScripts{Sessions};

private:
    RoomEntry(const RoomEntry&) = delete;
    RoomEntry& operator=(const RoomEntry&) = delete;
};

class BaseEntry
{
public:
    BaseEntry() = default;

    void Load(BaseData* source);

    BaseRoomID FindBehaviorStartRoom() const;
    void SendStartRoom(GameClientID sessionID);

    unsigned int CreateMissionVendor(const MissionVendorProperties& props, GameClientID recordFilter);
    void MissionVendorAcceptance(unsigned long handle, bool accepted, const FmtStr& reason,
                                   GameClientID sessionID);
    unsigned int CreateNewsBroadcast(const NewsBroadcastProperties& props, GameClientID recordFilter);

    UniverseBaseID BaseID = NO_BASE_ID;
    BaseData* Data = nullptr;
    std::vector<RoomEntry> Rooms;
    // The sessions that get the updates of the base, each one once.
    std::list<GameClientID> Sessions;
    RecordList<CMissionComputerRecord> MissionVendors{Sessions};
    RecordList<CNewsBroadcastRecord> NewsBroadcasts{Sessions};

private:
    BaseEntry(const BaseEntry&) = delete;
    BaseEntry& operator=(const BaseEntry&) = delete;
};

class BaseDB
{
public:
    BaseDB() = default;

    void Init();
    void Shutdown();
    // Sends the changes.
    void Update(float deltaTime);

    // null and an error in the log for an unknown id.
    BaseEntry* FindBase(UniverseBaseID id);
    RoomEntry* FindLocation(BaseRoomID id);

    // LoadBase reads the data of all rooms. UnloadBase does not free it.
    void LoadBase(UniverseBaseID id);
    void UnloadBase(UniverseBaseID id);
    void EnterLocation(GameClientID sessionID, BaseRoomID id);
    void ExitLocation(GameClientID sessionID, BaseRoomID id);
    // full starts the updates and sends the lists; otherwise the updates stop.
    void BaseInfo(GameClientID sessionID, UniverseBaseID id, bool full);
    void LocationInfo(GameClientID sessionID, BaseRoomID id, bool full);
    // Decomp-only: the updates of all bases and rooms stop.
    void RemoveSession(GameClientID sessionID);

    int CreateCharacter(const CharacterProperties& props, GameClientID recordFilter);
    void DestroyCharacter(unsigned int handle);
    void SetCharacterBehavior(unsigned int handle, unsigned long behavior);
    unsigned int CreateBehavior(const ScriptBehavior& props, GameClientID recordFilter);
    void DestroyBehavior(unsigned long handle);
    unsigned int CreateMissionVendor(const MissionVendorProperties& props, GameClientID recordFilter);
    void DestroyMissionVendor(unsigned long handle);
    int CountMissionVendors(UniverseBaseID id, GameClientID sessionFilter);
    void MissionVendorAcceptance(unsigned long handle, bool accepted, const FmtStr& reason,
                                   GameClientID sessionID);
    unsigned int CreateNewsBroadcast(const NewsBroadcastProperties& props, GameClientID recordFilter);
    void DestroyNewsBroadcast(unsigned long handle);
    unsigned int CreateAmbientScript(const AmbientScriptProperties& props, GameClientID recordFilter);
    void DestroyAmbientScript(unsigned long handle);

private:
    std::vector<BaseEntry> m_Bases;
    std::map<UniverseBaseID, BaseEntry*> m_BaseMap;        // by base id
    std::map<BaseRoomID, RoomEntry*> m_LocationMap;        // by room id
    std::map<unsigned int, RoomEntry*> m_CharacterMap;     // by handle
    std::map<unsigned int, RoomEntry*> m_BehaviorMap;      // by handle
    std::map<unsigned int, BaseEntry*> m_MissionVendorMap; // by handle
    std::map<unsigned int, BaseEntry*> m_NewsMap;          // by handle
    std::map<unsigned int, RoomEntry*> m_AmbientScriptMap; // by handle

    BaseDB(const BaseDB&) = delete;
    BaseDB& operator=(const BaseDB&) = delete;
};

BaseDB* GetBaseDB();

void Server_InitBases();
void Server_ShutdownBases();
void Server_UpdateBases(float deltaTime);
