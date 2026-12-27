// What Content knows about a player: ship, location, mission, statistics, records of bar
// characters and rumors, and the rights to dock and to use trade lanes.
//
// Retail: Content.dll.

#pragma once

#include "NPCs/ContentShipBase.h"
#include "ContentRef.h"
#include "Common/IDTypes.h"

#include <cstdio>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct IDString;
class INIReader;
enum RmMissionType : unsigned char;
struct PlayerStatsShipKills;

// The result of the mission that a bar character gave. An active mission that another one
// replaces counts as aborted.
enum VnpcMissionState : unsigned int
{
    VNPC_MISSION_NONE = 0,
    VNPC_MISSION_ACTIVE = 1,
    VNPC_MISSION_SUCCEEDED = 2,
    VNPC_MISSION_FAILED = 3,
    VNPC_MISSION_ABORTED = 4,
};

// [mPlayer] vnpc: a conversation with a bar character.
struct VnpcRecord
{
    UniverseBaseID BaseID;
    unsigned int NpcID;           // CreateID of its nickname
    unsigned int TalkCount;       // number of conversations
    unsigned int MissionState;    // VnpcMissionState
};

// [mPlayer] rumor
struct RumorRecord
{
    unsigned int RumorID;
    unsigned int Count;
};

// [mPlayer] tlr_exception: the two rings at the ends of a stretch of a trade lane.
struct TlrException
{
    WorldObjectID FirstRingID;
    WorldObjectID SecondRingID;
};

enum TradelaneRouteResult
{
    TRADELANE_ROUTE_ALLOWED,
    TRADELANE_ROUTE_DENIED,
    TRADELANE_ROUTE_OUTSIDE_EXCEPTION
};

// Bits of m_EncounterFlags.
enum ContentPlayerFlags : unsigned int
{
    // No encounters with factions that are hostile to the player (-0.6 or less).
    PLAYER_FLAG_NO_HOSTILE_ENCOUNTERS = 0x1,
    // No encounters with any other faction.
    PLAYER_FLAG_NO_FRIENDLY_ENCOUNTERS = 0x2,
    // The player is near the place of a random mission. SpacePop then limits the attitude of the
    // other ships (SpacePopClampBlockAttitudes).
    PLAYER_FLAG_MISSION_AREA = 0x4,
    // The player is in the target system of a random mission: no attacks on trade lanes.
    PLAYER_FLAG_MISSION_DEST_SYSTEM = 0x8,
};

// Saved in the [mPlayer] section.
struct ContentPlayerStats
{
    std::map<GameArchetypeID, int> ShipTypesKilled;
    std::map<unsigned char, int> RandomMissionsCompleted;
    std::map<unsigned char, int> RandomMissionsAborted;
    std::map<unsigned char, int> RandomMissionsFailed;
    float TotalCashEarned = 0.0f;
    float TotalTimePlayed = 0.0f;
    std::vector<StarSystemID> SystemsVisited;
    std::vector<UniverseBaseID> BasesVisited;
    std::vector<WorldObjectID> HolesVisited;

    void Save(FILE* file) const;
    void LoadValue(INIReader* reader);
};

// m_Reputation is -1 until it is set.
struct CContentPlayerStateBase : public CContentRefObject
{
protected:
    int m_Reputation;

public:
    CContentPlayerStateBase();

    ReputationGroupID GetAffiliation() const;
    int GetReputation() const;
};

// Directives stays empty for a player.
struct ContentPlayerShipParams : public ContentShipParams
{
    WorldObjectID ShipID = NO_OBJECT_ID;
};

struct CSystemInfo;

// The ship of a player. Created at launch; the player state owns it.
class CContentPlayerShip : public CContentShipBase
{
public:
    // Starts the "PLAYER" state graph for the ship.
    explicit CContentPlayerShip(ContentPlayerShipParams const* params);
    ~CContentPlayerShip() override;

    // The player leaves the system through targetID.
    void OnTargetChanged(WorldObjectID targetID);
    // Searches the system for hostile objects near the ship. When the first one comes or the last
    // one goes, the NPC ships of the system are muted or unmuted.
    void UpdateHostileContacts(float deltaTime);
    void ResetHostileState();
    double GetCalmSince() const;
    int GetHostileContactCount() const;
    WorldObjectID GetTargetID() const { return m_TargetID; }

private:
    // The attitude of the object towards this ship is -0.6 or less.
    bool IsHostileToShip(CContentSpaceObj const& object) const;

    WorldObjectID m_TargetID = NO_OBJECT_ID;
    // Game time when the last hostile contact was lost, -1.0 while there are contacts.
    double m_CalmSince = -1.0;
    // A hostile object near the ship.
    struct HostileContact
    {
        CContentSpaceObj* Object;
        float TimeNear;                                       // seconds
        float TimeSinceSeen;                                  // seconds
    };
    std::list<HostileContact> m_HostileContacts;
    // Contacts found since the ship last had none.
    int m_HostileContactCount = 0;
};

struct CContentBase;

struct CContentPlayerState : CContentPlayerStateBase
{
private:
    GameClientID m_PlayerID;
    CContentPlayerShip* m_ShipObject = nullptr;                 // owned
    BaseRoomID m_LocationID = NO_ROOM_ID;
    CSystemInfo* m_SystemRecord = nullptr;
    CContentBase* m_BaseRecord = nullptr;
    bool m_CanDock;
    std::vector<WorldObjectID> m_DockExceptions;
    bool m_CanTradelane;
    std::vector<TlrException> m_TradelaneExceptions;
public:
    ContentPlayerStats Stats;
private:
    unsigned int m_EncounterFlags;                              // ContentPlayerFlags
    // Seconds until PLAYER_FLAG_MISSION_AREA is cleared, -1 when it is not set.
    float m_MissionAreaTimeout;
    // The player's mission.
    ContentControllerID m_LiveMissionID;
    unsigned int m_MissionNumber;
    unsigned int m_NextVendorOfferID;
    // The last maneuver of the player: a BehaviorTypes value and its target. 0 when the player
    // has left the formation, or when the target was destroyed.
    unsigned int m_ManeuverBehaviorID;
    WorldObjectID m_ManeuverTargetID;
    std::vector<VnpcRecord> m_Vnpcs;
    std::vector<RumorRecord> m_Rumors;

public:
    // The destructor does not delete m_ShipObject.
    explicit CContentPlayerState(GameClientID playerID);

    GameClientID GetPlayerID() const { return m_PlayerID; }
    CContentPlayerShip* GetShipObject() const { return m_ShipObject; }
    BaseRoomID GetLocationID() const { return m_LocationID; }
    unsigned int GetMissionNumber() const { return m_MissionNumber; }

    // Does not delete the object: the map of the player states owns it.
    unsigned int Release() override;

    // can_dock. The targets in exceptions have the opposite right.
    void SetDockAccess(bool allowed, std::vector<WorldObjectID> const* exceptions);
    // can_tl. The stretches in exceptions have the opposite right.
    void SetTradelaneAccess(bool allowed, std::vector<TlrException> const* exceptions);
    // Also refuses a route that starts at an exception but does not end inside it.
    TradelaneRouteResult CheckTradelaneRoute(WorldObjectID ringA, WorldObjectID ringB);
    bool CanDockAt(WorldObjectID dockTargetID) const;
    void SetShipObject(CContentPlayerShip* newShip);
    CSystemInfo* GetSystemRecord() const;
    CContentBase* GetBaseRecord() const;
    StarSystemID GetSystemID() const;
    // 0 without a ship.
    WorldObjectID GetShipID() const;
    // The position of the ship, or of the base while docked. 0 without either.
    Vector* GetPosition(Vector* out) const;
    // 0 when the player left the system.
    void OnSystemChange(StarSystemID systemID);
    // 0 when the player left the base.
    void OnBaseChange(UniverseBaseID baseID);
    void SetLocation(BaseRoomID locationID);
    // Also counts down m_MissionAreaTimeout.
    void UpdateTime(float deltaTime);
    void Save(FILE* file);

    // 0 for a type without a mission.
    int GetRandomMissionsCompleted(RmMissionType missionType) const;
    int GetRandomMissionsAborted(RmMissionType missionType) const;
    int GetRandomMissionsFailed(RmMissionType missionType) const;
    int GetBasesVisitedCount() const;
    int GetHolesVisitedCount() const;
    int GetSystemsVisitedCount() const;
    // Rounded towards zero.
    int GetTotalCashEarned() const;
    int GetTotalTimePlayed() const;
    // The number of different ship types.
    unsigned int GetShipTypesKilledCount() const;
    // out has room for GetShipTypesKilledCount entries. They are ordered by ship type.
    void CopyShipTypesKilled(PlayerStatsShipKills* out) const;
    unsigned int FindRumor(unsigned int id) const;
    void AddRumor(unsigned int id);
    // Counts a conversation with a bar character. The result of a finished mission is cleared.
    // Nothing happens for npcID 0.
    void RecordVnpcTalk(UniverseBaseID baseID, unsigned int npcID);
    // The mission of the player, or of the first group member who has one. 0 without one.
    ContentControllerID GetGroupLiveMission() const;
    // Each mission vendor offer gets its own id.
    unsigned int AllocateVendorOfferID();
    // Cash plus the asset value, in credits.
    double GetWorth() const;

    void AdjustCash(int amount);

    // Pays amount to the group.
    void RewardGroup(int amount);
    // 1 without a group.
    unsigned int GetGroupSize() const;
    ContentControllerID GetLiveMission() const;
    // vnpcState goes to the records of the bar characters who gave the mission. With group, the
    // mission ends for all members of the group.
    void EndLiveMission(VnpcMissionState vnpcState, bool group);

    unsigned int GetFlags() const;
    void SetFlags(unsigned int flags);
    void SetCountdown(float countdown);
    std::wstring* GetName(std::wstring* out) const;
    // Also true for the player himself.
    bool IsGroupMember(GameClientID otherPlayerID) const;
    void GetGroupMembers(std::vector<GameClientID>* out) const;
    // Also tells all controllers and the client. With subID 0 the player's own id is used.
    void JoinMission(ContentControllerID controllerID, GameClientID subID, bool notify,
                     unsigned int notifyArg);
    void CountRandomMissionCompleted(RmMissionType missionType);
    void CountRandomMissionAborted(RmMissionType missionType);
    void CountRandomMissionFailed(RmMissionType missionType);

    // The two values of the last maneuver.
    void SetManeuverBehaviorID(unsigned int value);
    void SetManeuverTargetID(WorldObjectID value);
    unsigned int GetManeuverBehaviorID() const;
    WorldObjectID GetManeuverTargetID() const;
    void CountShipTypeKilled(GameArchetypeID shipArchID);
    // All group members join the mission of controllerID. The record of the bar character vnpc at
    // base vnpcOwner becomes VNPC_MISSION_ACTIVE; vnpcOwner 0 means that no bar character gave
    // the mission.
    void JoinMissionAsGroup(ContentControllerID controllerID, UniverseBaseID vnpcOwner,
                            IDString const* vnpc, bool notify, unsigned int notifyArg);
    // *outValue stays as it is without a record.
    bool FindVnpcMissionState(UniverseBaseID baseID, unsigned int npcID,
                              VnpcMissionState* outValue) const;
    unsigned int GetVnpcTalkCount(UniverseBaseID baseID, unsigned int npcID) const;

    // From the player's worth and [PlayerToughnessScale].
    void RecalculateRank();

    bool HasShip() const;

    // Reads the [mPlayer] section.
    void Load(INIReader* reader);
    // With advanceRank, a chapter that completes a rank first raises the rank of the player.
    void SetMissionNumber(unsigned int missionNumber, bool advanceRank);

private:
    void LeaveLiveMission();
    void LoadValue(INIReader* reader);
    void RestartRandomMission(INIReader* reader);
};

CContentPlayerState* FindContentPlayerState(GameClientID playerID);
// The player with the lowest id, or null.
CContentPlayerState* GetFirstContentPlayerState();
CContentPlayerState* FindContentPlayerStateByShip(WorldObjectID shipID);
// The player with the lowest id, or null.
CContentPlayerState* FindContentPlayerStateByLiveMission(ContentControllerID controllerID);
std::map<GameClientID, std::unique_ptr<CContentPlayerState>>& GetContentPlayerStates();
// The system must be known.
bool IsContentSystemOccupied(StarSystemID systemID);
CContentPlayerState* ReplaceContentPlayerState(GameClientID playerID);
void RemoveContentPlayerState(GameClientID playerID);
void UpdateAllContentPlayerTimes(float deltaTime);

// [PlayerToughnessScale] ptough_graph_pt.
void LoadPlayerToughnessScale(INIReader* reader);

