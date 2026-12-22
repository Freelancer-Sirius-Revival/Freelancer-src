// BaseDB: the characters, behaviors, ambient scripts, mission offers and news of all bases and
// rooms, and the sessions that get their updates.
//
// Each of them is a record in a list of its room or base. A new record is sent at once, a changed
// one with the next update, to every session of the list that passes the filter of the record.
//
// Retail: Server.dll, Server\gf\BaseDB.cpp.

#pragma once

#include "Common/MetaList.h"
#include "Common/BaseData.h"
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include <map>

class BaseData;
class RoomData;
struct FmtStr;

// The sessions that get the updates of a base or room. The list owns the ids.
class SessionList
{
public:
    SessionList()
        : m_List(false)
    {
    }

    ~SessionList() { Free(); }

    void Free();

    bool Contains(unsigned int sessionID) const;

    // Does not test whether the session is in the list already.
    void Add(unsigned int sessionID);

    void Remove(unsigned int sessionID);

    bool empty() const { return m_List.GetHead() == nullptr; }

    bool Traverse(MetaNode<unsigned int>*& node, bool forward) const
    {
        return m_List.Traverse(node, forward);
    }

private:
    CMetaList<unsigned int> m_List;

    SessionList(SessionList const&) = delete;
    SessionList& operator=(SessionList const&) = delete;
};

// The base of all records. The destructor is not virtual: a record must be deleted with its own
// type.
class CBroadcastRecord  // retail: BroadcastRecord
{
public:
    CBroadcastRecord()
        : m_Filter(0)
        , Dirty(false)
    {
    }

    virtual void SendUpdate(unsigned int sessionID) = 0;
    virtual void SendDestroy(unsigned int sessionID) = 0;
    virtual bool Matches(unsigned int const& key) const = 0;

    // Whether the session may see the record. A session of 0 sees all records, and a filter of 0
    // lets all sessions pass.
    static bool SessionPasses(unsigned int sessionID, unsigned int recordFilter)
    {
        return sessionID == 0 || recordFilter == 0 || recordFilter == sessionID;
    }

    unsigned int GetFilter() const { return m_Filter; }
    void SetFilter(unsigned int value) { m_Filter = value; }

protected:
    ~CBroadcastRecord() {}

private:
    unsigned int m_Filter;
public:
    bool Dirty;
};

// A character in a room: an NPC or a player.
class CCharacterRecord : public CBroadcastRecord  // retail: CharacterRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return Props.GetKey() == key; }

    CharacterProperties Props;
};

// What a character does.
class CBehaviorRecord : public CBroadcastRecord  // retail: BehaviorRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)Props.BehaviorID == key; }

    ScriptBehavior Props;
};

class CAmbientScriptRecord : public CBroadcastRecord  // retail: AmbientScriptRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)Props.GetKey() == key; }

    AmbientScriptProperties Props;
};

class CMissionComputerRecord : public CBroadcastRecord  // retail: MissionComputerRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)Props.GetKey() == key; }

    MissionVendorProperties Props;
};

class CNewsBroadcastRecord : public CBroadcastRecord  // retail: NewsBroadcastRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)Props.GetKey() == key; }

    NewsBroadcastProperties Props;
};

// The records of one kind. The list owns them; Sessions belongs to the room or base and must be
// set first.
template <typename T>
class RecordList
{
public:
    RecordList()
        : Sessions(nullptr)
    {
    }

    ~RecordList() { Clear(); }

    void Clear()
    {
        MetaNode<T>* node = nullptr;
        while (m_Records.Traverse(node, true))
            delete node->Data;
        m_Records.Free();
    }

    // Tells the sessions and deletes the record. Nothing happens for an unknown key.
    void Remove(unsigned int const& key)
    {
        MetaNode<T>* node = nullptr;
        for (;;)
        {
            if (!m_Records.Traverse(node, true))
                return;
            if (node->Data->Matches(key))
                break;
        }
        T* record = node->Data;
        MetaNode<unsigned int>* session = nullptr;
        while (Sessions->Traverse(session, true))
        {
            unsigned int const sessionID = *session->Data;
            if (CBroadcastRecord::SessionPasses(sessionID, record->GetFilter()))
                record->SendDestroy(sessionID);
        }
        delete record;
        m_Records.Remove(node);
    }

    void Broadcast(T* record) const
    {
        MetaNode<unsigned int>* session = nullptr;
        while (Sessions->Traverse(session, true))
        {
            unsigned int const sessionID = *session->Data;
            if (CBroadcastRecord::SessionPasses(sessionID, record->GetFilter()))
                record->SendUpdate(sessionID);
        }
    }

    void BroadcastChanges()
    {
        MetaNode<T>* node = nullptr;
        while (m_Records.Traverse(node, true))
        {
            T* const record = node->Data;
            if (!record->Dirty)
                continue;
            Broadcast(record);
            record->Dirty = false;
        }
    }

    // Takes over the record and sends it at once.
    void Add(T* record, unsigned int recordFilter)
    {
        record->SetFilter(recordFilter);
        record->Dirty = true;
        m_Records.Append(record);
        Broadcast(record);
        record->Dirty = false;
    }

    // Does not delete the record.
    void RemoveNode(MetaNode<T>*& node) { m_Records.Remove(node); }

    CMetaList<T> const& GetRecords() const { return m_Records; }

    SessionList* Sessions;
private:
    CMetaList<T> m_Records;


    RecordList(RecordList const&) = delete;
    RecordList& operator=(RecordList const&) = delete;
};

class AmbientScriptList : public RecordList<CAmbientScriptRecord>
{
public:
    // Sends all scripts of the room and the message at the end of the list.
    void SendAll(unsigned int sessionID, unsigned int roomID);
};

// Gives out the handles of one kind of record, at most 4096 at the same time.
class HandlePool
{
    static constexpr unsigned int CAPACITY = 4096;
    static constexpr unsigned int HANDLES_PER_WORD = 32;

public:
    bool Test(unsigned int position) const
    {
        return (m_Bits[position / HANDLES_PER_WORD] & (1u << (position % HANDLES_PER_WORD))) != 0;
    }

    // Throws std::out_of_range for a position outside the pool.
    void Set(unsigned int position, bool value);

    // For characters: position + 1, or -1 without a free one.
    int Allocate();

    // For the other kinds: the position, or NO_BASE_DB_HANDLE without a free one.
    unsigned int AllocateIndex();

private:
    unsigned int m_Bits[CAPACITY / HANDLES_PER_WORD];
    unsigned int m_Last;
};

constexpr int NO_CHARACTER_PLACEMENT = -1;

class RoomEntry
{
public:
    RoomEntry();
    ~RoomEntry();

    void Init();

    // Creates the character of the player.
    void Enter(unsigned int sessionID);

    int CreateCharacter(CharacterProperties const& props, unsigned int recordFilter);
    unsigned int CreateBehavior(ScriptBehavior const& props, unsigned int recordFilter);
    unsigned int CreateAmbientScript(AmbientScriptProperties const& props, unsigned int recordFilter);

    unsigned int GetCharacterOnPlacement(unsigned int sessionFilter, int placementIndex) const;

    void SetLocation(unsigned int baseID, unsigned int roomID, RoomData* data)
    {
        BaseID = baseID;
        RoomID = roomID;
        Data = data;
    }
    void SendAmbientScripts(unsigned int sessionID) { AmbientScripts.SendAll(sessionID, RoomID); }

    unsigned int BaseID;
    unsigned int RoomID;
    RoomData* Data;
    RecordList<CCharacterRecord> Characters;
    RecordList<CBehaviorRecord> Behaviors;
    AmbientScriptList AmbientScripts;
    SessionList Sessions;

private:
    RoomEntry(RoomEntry const&) = delete;
    RoomEntry& operator=(RoomEntry const&) = delete;
};

class BaseEntry
{
public:
    BaseEntry();
    ~BaseEntry();

    void Init();
    void Load(BaseData* source);

    void SendStartRoom(unsigned int sessionID);

    unsigned int CreateMissionVendor(MissionVendorProperties const& props, unsigned int recordFilter);
    void MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                   unsigned int sessionID);
    unsigned int CreateNewsBroadcast(NewsBroadcastProperties const& props, unsigned int recordFilter);

    unsigned int BaseID;
    BaseData* Data;
    RoomEntry* Rooms;                                 // new[] with NumRooms entries
    int NumRooms;
    RecordList<CMissionComputerRecord> MissionVendors;
    RecordList<CNewsBroadcastRecord> NewsBroadcasts;
    SessionList Sessions;

private:
    BaseEntry(BaseEntry const&) = delete;
    BaseEntry& operator=(BaseEntry const&) = delete;
};

class BaseDB
{
public:
    BaseDB();
    ~BaseDB();

    void Init();
    void Shutdown();
    // Sends the changes.
    void Update(float deltaTime);

    // null and an error in the log for an unknown id.
    BaseEntry* FindBase(unsigned int id);
    RoomEntry* FindLocation(unsigned int id);

    // LoadBase reads the data of all rooms. UnloadBase does not free it.
    void LoadBase(unsigned int id);
    void UnloadBase(unsigned int id);
    void EnterLocation(unsigned int sessionID, unsigned int id);
    void ExitLocation(unsigned int sessionID, unsigned int id);
    // full starts the updates and sends the lists; otherwise the updates stop.
    void BaseInfo(unsigned int sessionID, unsigned int id, bool full);
    void LocationInfo(unsigned int sessionID, unsigned int id, bool full);

    int CreateCharacter(CharacterProperties const& props, unsigned int recordFilter);
    void DestroyCharacter(unsigned int handle);
    void SetCharacterBehavior(unsigned int handle, unsigned long behavior);
    unsigned int CreateBehavior(ScriptBehavior const& props, unsigned int recordFilter);
    void DestroyBehavior(unsigned long handle);
    unsigned int CreateMissionVendor(MissionVendorProperties const& props, unsigned int recordFilter);
    void DestroyMissionVendor(unsigned long handle);
    int CountMissionVendors(unsigned int id, unsigned int sessionFilter);
    void MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                   unsigned int sessionID);
    unsigned int CreateNewsBroadcast(NewsBroadcastProperties const& props, unsigned int recordFilter);
    void DestroyNewsBroadcast(unsigned long handle);
    unsigned int CreateAmbientScript(AmbientScriptProperties const& props, unsigned int recordFilter);
    void DestroyAmbientScript(unsigned long handle);

private:
    BaseEntry* m_Bases;                                    // new[] with m_NumBases entries
    int m_NumBases;
    std::map<unsigned int, BaseEntry*> m_BaseMap;          // by base id
    std::map<unsigned int, RoomEntry*> m_LocationMap;      // by room id
    std::map<unsigned int, RoomEntry*> m_CharacterMap;     // by handle
    std::map<unsigned int, RoomEntry*> m_BehaviorMap;      // by handle
    std::map<unsigned int, BaseEntry*> m_MissionVendorMap; // by handle
    std::map<unsigned int, BaseEntry*> m_NewsMap;          // by handle
    std::map<unsigned int, RoomEntry*> m_AmbientScriptMap; // by handle

    BaseDB(BaseDB const&) = delete;
    BaseDB& operator=(BaseDB const&) = delete;
};

BaseDB* GetBaseDB();

void Server_InitBases();
void Server_ShutdownBases();
void Server_UpdateBases(float deltaTime);
