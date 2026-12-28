// The pub:: functions that Server.dll exports for Content.dll, FLServer.exe and plugins, and
// CPlayerGroup.
//
// Retail: Server.dll, pub:: exports.

#pragma once

#include "Common/PubTypes.h"
#include "Common/MetaList.h"
#include "Common/Exports.h"
#include "Exports.h"
#include "Common/FixedString.h"
#include "Common/FLIDMaker.h"
#include "Common/FmtStr.h"
#include "Server/GroupChat.h"
#include "Server/IServerTypes.h"
#include <windows.h>
#include <string>
#include <vector>
#include <map>
#include <list>
#include <set>

// The exported names contain these types, so struct, class and enum must not be exchanged.

struct CBaseHint; // BaseProperties.h (pub::Player::LoadHint)
struct AmbientScriptDescription; // BaseProperties.h (pub::GF::AmbientScriptCreate)
struct CharacterBehaviorDescription; // ScriptBehavior.h (pub::GF::CharacterBehaviorCreate)
struct NewsBroadcastDescription; // BaseProperties.h (pub::GF::NewsBroadcastCreate)
struct MissionVendorOfferDescription; // BaseProperties.h (pub::GF::MissionVendorOfferCreate)
struct EquipDescVector; // EquipDesc.h (pub::GetLoadout / pub::Player::SetShipAndLoadout)
struct IObjDB;  // IObjDB.h
struct DecompServerCallSignArgs;  // Decomp/PluginServer.h (pub::Player::ChangeCallSign)
namespace pub { namespace AI { class Personality; } }  // Personality.h
class Transform;
struct IFileSystem;  // ReadFile.h (pub::GetDataPath)
enum CostumeGender : int;  // Costume.h
enum BodypartType : int;  // Costume.h
enum SetpointPosture : int;  // RoomData.h
enum SetpointCharType : int;  // RoomData.h
struct SetpointProperties;  // RoomData.h
enum RequestSpaceScriptCameraMode : unsigned int;  // RPC/IClientArgs.h

// The level of pub::DebugPrint. Any other value prints nothing.
enum PubDebugLevel
{
    PUB_DEBUG_WARNING = 1,
    PUB_DEBUG_ERROR = 2,
};

// The results of the pub functions that return an int; 0 is success. -1 and -3 have several
// meanings, which the functions name. ActivateEquipment has its own EquipmentRtype.
enum PubResult
{
    // The player, object, zone, system, controller, group or archetype does not exist, or the id
    // has no value bits.
    PUB_RESULT_NOT_FOUND = -2,
    // An argument is not allowed: an id of 0, an empty name, a value out of range or an id that
    // cannot be used here.
    PUB_RESULT_INVALID_ARGUMENT = -4,
    // A pub::Phantom function was called while phantom events are sent.
    PUB_RESULT_BUSY = -5,
};

// What the client does with a mission message. FAILURE and SUCCESS show it under "Mission Result:
// Failure" (0x412) or "Mission Result: Success" (0x4cf); the RANDOM values remove the open
// objectives first. OBJECTIVE, HISTORY and OBJECTIVE_HISTORY are keywords of the mission scripts.
// PRUNE_HISTORY shortens the history.
enum MissionMessageType
{
    MISSION_MSG_FAILURE = 0,         // opens the mission log
    MISSION_MSG_SUCCESS = 1,
    MISSION_MSG_RANDOM_FAILURE = 2,  // why a random mission has failed
    MISSION_MSG_RANDOM_SUCCESS = 3,  // the reward of a random mission
    MISSION_MSG_SHIP_LOST = 5,       // made by the client: "You are dead."; opens the mission log
    MISSION_MSG_OBJECTIVE = 7,
    MISSION_MSG_HISTORY = 8,
    MISSION_MSG_OBJECTIVE_HISTORY = 9,
    MISSION_MSG_PRUNE_HISTORY = 0xa,
};

// The server ignores other values for its own list, but sends the low byte to the client.
enum MarkObjMode : int
{
    MARK_OBJ_UNMARK = 0,
    MARK_OBJ_MARK = 1
};

// The type of a mission. The client shows the text IDS_MISSION_TYPE_KILL_SHIPS + type; the save
// file counts the types in rm_*.
enum RmMissionType : unsigned char
{
    RM_MISSION_TYPE_ASSASSINATE_SOLAR = 0,
    RM_MISSION_TYPE_DESTROY_SOLARS = 1,
    RM_MISSION_TYPE_ASSASSINATE_SHIP = 2,
    RM_MISSION_TYPE_ASSASSINATE_SHIP_DESTROY_LOOT = 3,
    RM_MISSION_TYPE_ASSASSINATE_SHIP_BRING_BACK_LOOT = 4,
    RM_MISSION_TYPE_ASSASSINATE_SHIP_TRACTOR_IN_LOOT = 5,
    RM_MISSION_TYPE_COUNT = 6,
    // A mission of a script; it counts as a completed random mission.
    RM_MISSION_TYPE_SCRIPTED = 7,
    // Not sent. The client handles it like a scripted mission.
    RM_MISSION_TYPE_UNKNOWN_8 = 8,
};

// The state of a mission objective, with the keywords of Act_SetNNState.
enum NNObjectiveState
{
    NN_OBJECTIVE_ACTIVE = 1,
    NN_OBJECTIVE_FAILED = 2,
    NN_OBJECTIVE_COMPLETE = 3,
    NN_OBJECTIVE_INACTIVE = 4
};

// MissionObjective::Type: a state in the low four bits (NNObjectiveState or one of the values
// here) and flags. The client carries out an OBJECTIVE_REQUEST_ flag once and clears it. The
// OBJECTIVE_KEEP_ flags are for Content: when objectives are sent again it removes the requests,
// except where these flags keep them once more.
enum MissionObjectiveState
{
    OBJECTIVE_STATE_LISTED = 8,        // in the objective list of the nav map, without a number
    // On the nav map, but not in its list.
    OBJECTIVE_STATE_NO_NUMBER = 9,
    OBJECTIVE_STATE_NUMBERED = 0xa,    // a stop with a number
    OBJECTIVE_STATE_MASK = 0xf,
    OBJECTIVE_REQUEST_PENDING = 0x10,  // put into the queue of the mission log
    OBJECTIVE_REQUEST_HISTORY = 0x20,  // put into the history of the mission log
    OBJECTIVE_KEEP_PENDING = 0x40,     // keeps OBJECTIVE_REQUEST_PENDING for the next send
    OBJECTIVE_REQUEST_RESET = 0x80,    // reset the story star
    OBJECTIVE_KEEP_REQUESTS = 0x100,   // keeps all requests for the next send
};

// The answer to a dock request. pub::SpaceObj::Dock turns on the docking lights for BUSY and
// PROCEED; a request answered with BUSY stays open. The names are those of the decomp.
enum DockHostResponse // retail: DOCK_HOST_RESPONSE
{
    DOCK_HOST_RESPONSE_DENIED_HOSTILE = 0,      // the target is hostile to the ship
    DOCK_HOST_RESPONSE_ACCESS_DENIED = 1,       // the gate is locked for the ship, or docking is not
                                                // allowed
    DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL = 2, // no terminal for the size of the ship
    DOCK_HOST_RESPONSE_BUSY = 3,                // all terminals are in use, or the target moves
    // NO_TERMINAL is also sent when a docking is cancelled.
    DOCK_HOST_RESPONSE_PROCEED = 4,
    DOCK_HOST_RESPONSE_NO_TERMINAL = 5,
};

// The shapes of Universe::IZone.
enum ZoneShape
{
    ZONE_SHAPE_SPHERE = 1,
    ZONE_SHAPE_ELLIPSOID = 2,
    ZONE_SHAPE_BOX = 3,
    ZONE_SHAPE_CYLINDER = 4,
    ZONE_SHAPE_RING = 5,
    ZONE_SHAPE_MESH = 6,
};

// Why a mission vendor has no offers. The client shows a text for it.
enum MVEmptyReason
{
    MV_EMPTY_REASON_NONE = 0,             // "No missions available at this time."
    MV_EMPTY_REASON_REPUTATION = 1,       // no faction of the base offers work: "... friendlier with the
                                          // factions"
    MV_EMPTY_REASON_LEVEL = 2,            // no difficulty that suits the player: "... a more advanced
                                          // pilot"
    MV_EMPTY_REASON_TOO_MANY_PLAYERS = 3, // no free zone for the objective: "Too many players ..."
    MV_EMPTY_REASON_CREATE_FAILED = 4,    // another failure; the text of MV_EMPTY_REASON_NONE
};

template <typename T>
class WeightedVector;

// Gets the cargo from EnumerateCargo. IObjInspect::CCargoEnumerator is another type with the
// order (id, archID, count).
namespace pub
{
struct CCargoEnumerator // retail: CargoEnumerator
{
    virtual void NotifyCargo(TradeGoodID const& goodID, int count, unsigned short id) = 0;
};
} // namespace pub

struct Costume; // Costume.h
struct CharacterDescription; // BaseProperties.h

namespace pub
{
namespace Reputation
{
struct CEnumerator // retail: Enumerator
{
    // false stops the enumeration.
    virtual bool Execute(ReputationGroupID groupID) = 0;
};

SERVER_API int __cdecl EnumerateGroups(CEnumerator& groupEnumerator);

SERVER_API int __cdecl SetRank(int const& vibeHandle, float rank);

SERVER_API int __cdecl Alloc(int& vibeHandle, FmtStr const& name, FmtStr const& nickname);

SERVER_API int __cdecl GetName(int const& vibeHandle, FmtStr& outName, FmtStr& outNickname);

SERVER_API int __cdecl GetAffiliation(int const& vibeHandle, ReputationGroupID& outAffiliation);

SERVER_API int __cdecl SetAffiliation(int const& vibeHandle, ReputationGroupID const& affiliation);

SERVER_API int __cdecl SetAttitude(int const& vibeA, int const& vibeB, float attitude);

SERVER_API int __cdecl GetReputationGroup(ReputationGroupID& outID, char const* name);

SERVER_API int __cdecl GetGroupName(ReputationGroupID const& groupID, unsigned int& outNameID);

SERVER_API int __cdecl GetShortGroupName(ReputationGroupID const& groupID, unsigned int& outNameID);

SERVER_API int __cdecl GetReputation(int& outRep, char const* name);

// Sets what the group thinks of the vibe.
SERVER_API int __cdecl SetReputation(int const& vibeHandle, ReputationGroupID const& groupID,
                                     float value);

SERVER_API int __cdecl GetRank(int const& vibeHandle, float& outRank);

SERVER_API int __cdecl GetGroupFeelingsTowards(int const& vibeHandle, ReputationGroupID const& groupID,
                                               float& outFeeling);

// What the group thinks of the vibe.
SERVER_API int __cdecl GetReputation(int const& vibeHandle, ReputationGroupID const& groupID,
                                     float& outValue);

SERVER_API int __cdecl Free(int const& vibeHandle);

// What group A thinks of group B. PUB_RESULT_INVALID_ARGUMENT leaves outValue unchanged.
SERVER_API int __cdecl GetReputation(ReputationGroupID const& groupA, ReputationGroupID const& groupB,
                                     float& outValue);

SERVER_API int __cdecl GetAttitude(int const& vibeA, int const& vibeB, float& outAttitude);
} // namespace Reputation

namespace GF
{
// The id of the room name on the base.
SERVER_API BaseRoomID __cdecl FindLocation(UniverseBaseID baseID, char const* name);

SERVER_API BaseRoomID __cdecl GetSpaceflightLocation();

// The id of the name. Does not test whether the base exists.
SERVER_API UniverseBaseID __cdecl FindBase(const char* name);

// The position of the solar that belongs to the base.
SERVER_API int __cdecl GetBasePosition(const StarSystemID& systemID, const UniverseBaseID& baseID,
                                       Vector& outPos);

SERVER_API int __cdecl GetCharacterPlacementByName(BaseRoomID locationID, char const* name,
                                                   int& outIndex);

SERVER_API int __cdecl GetBodyPart(char const* name, BodypartType typeID);
SERVER_API int __cdecl GetAccessory(char const* name);

SERVER_API void __cdecl GetCostumeByID(int id, Costume& outCostume);

SERVER_API void __cdecl AmbientScriptDestroy(unsigned long* handle);

SERVER_API unsigned long __cdecl AmbientScriptCreate(AmbientScriptDescription const& description);

SERVER_API int __cdecl GetCostumeSkeletonGender(Costume const& desc, CostumeGender& outGender);
SERVER_API unsigned int __cdecl CharacterCreate(CharacterDescription const& description);
SERVER_API void __cdecl CharacterDestroy(unsigned int* handle);
SERVER_API void __cdecl CharacterSetBehavior(unsigned int characterID, unsigned long behaviorHandle);
SERVER_API unsigned long __cdecl CharacterBehaviorCreate(CharacterBehaviorDescription const& description);
SERVER_API void __cdecl CharacterBehaviorDestroy(unsigned long* handle);
SERVER_API int __cdecl GetNumCharacterPlacements(BaseRoomID locationID);
SERVER_API char const* __cdecl GetCharacterPlacementName(BaseRoomID locationID, int index);
SERVER_API int __cdecl GetCharacterPlacementPosture(BaseRoomID locationID, int index,
                                                    SetpointPosture& outPosture);
// SETPOINT_CHAR_NPC for an unknown room.
SERVER_API SetpointCharType __cdecl GetCharacterPlacementOccupancy(BaseRoomID locationID, int index);
// A placement of a zone group, "zg/", and of a zone script, "zs/".
SERVER_API bool __cdecl IsCharacterPlacementNormal(BaseRoomID locationID, int index);
SERVER_API bool __cdecl IsCharacterPlacementSpecial(BaseRoomID locationID, int index);
SERVER_API void __cdecl EnumerateCharacterPlacementINI(BaseRoomID locationID,
                                                       void (__cdecl *callback)(int, INIReader*, void*),
                                                       void* context);
// The key of the first character that filterID can see, 0 for none.
SERVER_API unsigned int __cdecl GetCharacterOnPlacement(BaseRoomID locationID, GameClientID filterID,
                                                        int placementIndex);
// false for a placement without a name.
SERVER_API bool __cdecl GetCharacterPlacementProperties(BaseRoomID locationID, int index,
                                                        SetpointProperties* outProps);
SERVER_API const char* __cdecl FormCharacterPlacementName(SetpointProperties const* props);
SERVER_API unsigned long __cdecl NewsBroadcastCreate(NewsBroadcastDescription const& description);
SERVER_API void __cdecl NewsBroadcastDestroy(unsigned long* handle);
SERVER_API unsigned long __cdecl MissionVendorOfferCreate(MissionVendorOfferDescription const& description);
SERVER_API void __cdecl MissionVendorOfferDestroy(unsigned long* handle);
// The offers that the session can see; 0 counts all.
SERVER_API int __cdecl GetMissionVendorOfferCount(UniverseBaseID baseID, GameClientID sessionFilter);
// Tells the client why its mission vendor is empty.
SERVER_API int __cdecl ReportWhyMissionVendorEmpty(GameClientID clientID, MVEmptyReason reason);
SERVER_API void __cdecl MissionVendorAcceptance(unsigned long handle, bool accepted,
                                                FmtStr const& reason, GameClientID playerID);
// 1.0 on a multiplayer server.
SERVER_API float __cdecl GetRTCPerformanceSlider();
} // namespace GF
} // namespace pub

enum ConnectionType
{
    CONN_TYPE_ALL = 0,
    CONN_TYPE_JUMP_GATE = 1,
    CONN_TYPE_JUMP_HOLE = 2,
    CONN_TYPE_TRADELANE = 3,
};

namespace pub
{
namespace System
{
// The connections of a system. Each array holds one field.
struct ConnectionEnumerator
{
    static unsigned int const CAPACITY = 10;
    StarSystemID GotoSystemID[CAPACITY];
    IDString Object[CAPACITY];
    WorldObjectID ObjectID[CAPACITY];
    Vector Pos[CAPACITY];
    unsigned int Count;
};

// Adds connections from enumerator.Count on; set Count to 0 and clear Object first. Connections
// beyond CAPACITY are left out.
SERVER_API int __cdecl EnumerateConnections(const StarSystemID& systemID,
                                            ConnectionEnumerator& enumerator,
                                            ConnectionType connectionType);

// One object of a system file. The name of the type is that of the decomp.
struct SysObj
{
    char Nickname[0x20];        // cut to 31 characters
    Vector Pos;
    GameArchetypeID ArchetypeID;
    int IDsName;
    int IDsInfo;
    char Reputation[0x20];      // cut to 31 characters
    UniverseBaseID DockWith;
    StarSystemID GotoSystemID;
    StarSystemID SystemID;
};

// false ends the enumeration.
struct CSysObjEnumerator // retail: SysObjEnumerator
{
    virtual bool OnObject(SysObj const* object) = 0;
};

// reader stands at the start of the [Zone] section.
struct CZoneEnumerator // retail: ZoneEnumerator
{
    virtual void OnZone(SpaceZoneID const* zoneID, INIReader* reader) = 0;
};

SERVER_API int __cdecl EnumerateObjects(const StarSystemID& systemID, CSysObjEnumerator& enumerator);

SERVER_API int __cdecl EnumerateZones(StarSystemID const& systemID, CZoneEnumerator& enumerator);

SERVER_API int __cdecl GetNestedProperties(StarSystemID const& systemID, Vector const& position,
                                           unsigned long& outProps);

SERVER_API int __cdecl GetName(StarSystemID systemID, unsigned int& outNameID);

// The zones within radius of position.
SERVER_API int __cdecl InZones(StarSystemID systemID, const Vector& position, float radius,
                               SpaceZoneID* const outZones, unsigned int maxZones,
                               unsigned int& outCount);
// The zones in the view of transform.
SERVER_API int __cdecl InZones(StarSystemID systemID, const Transform& transform,
                               float angleX, float angleY, float distance,
                               SpaceZoneID* const outZones, unsigned int maxZones,
                               unsigned int& outCount);

SERVER_API int __cdecl ScanObjects(const StarSystemID& systemID, WorldObjectID* const buffer,
                                   unsigned int maxResults, const Vector& position, float radius,
                                   unsigned int typeMask, unsigned int& outCount);
// The solar with this nickname. outID is set only on success.
SERVER_API int __cdecl Find(const StarSystemID& systemID, const char* name, WorldObjectID& outID);
// Loads the objects of the system. -1 for an unknown system.
SERVER_API int __cdecl LoadSystem(const StarSystemID& systemID);
} // namespace System

namespace Zone
{
SERVER_API float __cdecl GetRadius(SpaceZoneID zoneID);
// Negative inside the zone.
SERVER_API float __cdecl GetDistance(SpaceZoneID zoneID, const Vector& point);
SERVER_API int __cdecl GetSize(SpaceZoneID zoneID, Vector& outSize);
SERVER_API int __cdecl GetShape(SpaceZoneID zoneID, ZoneShape& outShape);
SERVER_API Vector __cdecl GetPos(SpaceZoneID zoneID);
SERVER_API int __cdecl GetOrientation(const SpaceZoneID& zoneID, Matrix& outMatrix);
SERVER_API int __cdecl GetProperties(SpaceZoneID zoneID, unsigned long& outProps);
// 0 for an unknown zone.
SERVER_API StarSystemID __cdecl GetSystem(SpaceZoneID zoneID);
// The factions of the zone. null for an unknown zone.
SERVER_API int __cdecl GetPopulation(SpaceZoneID zoneID,
                                     WeightedVector<ReputationGroupID> const*& outPopulation);
// Below 1.0 inside the zone; 1.0 for an unknown zone.
SERVER_API float __cdecl ClassifyPoint(SpaceZoneID zoneID, const Vector& point);
SERVER_API int __cdecl GetName(SpaceZoneID zoneID, unsigned int& outNameID);
SERVER_API bool __cdecl VerifyID(SpaceZoneID zoneID);
SERVER_API SpaceZoneID __cdecl GetID(StarSystemID systemID, const char* name);
SERVER_API bool __cdecl InZone(SpaceZoneID zoneID, const Vector& point, float margin);
SERVER_API bool __cdecl Intersect(SpaceZoneID zoneID, const Vector& start, const Vector& end,
                                  Vector& hitPoint);
// 0 with empty ids and counts for a zone without loot.
SERVER_API int __cdecl GetLootableInfo(SpaceZoneID zoneID, IDString& outAsteroidLoot,
                                       IDString& outDynamicLoot, int& outDifficulty,
                                       int& outCountMin, int& outCountMax);
} // namespace Zone
} // namespace pub

// Sends a formatted chat message from the server to target.
void __cdecl Server_SendStyledChat(unsigned short style, unsigned int target,
                                   const wchar_t* fmt, ...);

namespace CmnAsteroid
{
    class AsteroidSystem;
    class AsteroidField;
}

namespace SrvAsteroid
{
    // One field with the server's data (SrvAsteroid.cpp).
    struct SrvAsteroidField;

    class SERVER_API SrvAsteroidSystem
    {
    public:
        SrvAsteroidSystem();
        SrvAsteroidSystem(const SrvAsteroidSystem&) = delete;
        ~SrvAsteroidSystem();
        SrvAsteroidSystem& operator=(const SrvAsteroidSystem&) = delete;

        // Creates a field for each [Asteroids] section with a file and a known zone.
        void Load(const char* path);  // retail: load
        void Update();  // retail: update
        void SetSysID(StarSystemID systemID);  // retail: set_sys_id
        // Uses the shared asteroid system and its id. Takes a reference.
        void SetCmnSystem(CmnAsteroid::AsteroidSystem* sys);  // retail: set_cmn_system
        // Adds an entry for each field that the client has loaded.
        void MapAsteroidFields();  // retail: map_asteroid_fields
        int AddRef();
        // Does not delete the object; the system map owns it.
        int Release();

    protected:
        CmnAsteroid::AsteroidSystem* m_CmnSystem;
        std::list<SrvAsteroidField*> m_Fields;
        StarSystemID m_SystemID;
        int m_RefCount;

        friend void SrvAsteroid_LoadSystem(StarSystemID systemID, const char* path);
        friend void SrvAsteroid_UnloadSystem(StarSystemID systemID);
        friend void SrvAsteroid_UpdateSystem(IObjDB const* db);
        friend void SrvAsteroid_MapSystem(StarSystemID systemID);
    };

    // The asteroid systems by system id; not exported.

    // Multiplayer: loads the system or takes another reference.
    void SrvAsteroid_LoadSystem(StarSystemID systemID, const char* path);

    // Releases a reference; the last one removes the system.
    void SrvAsteroid_UnloadSystem(StarSystemID systemID);

    void SrvAsteroid_UpdateSystem(IObjDB const* db);

    // Single player: uses the fields that the client has loaded.
    void SrvAsteroid_MapSystem(StarSystemID systemID);
}

// Sends a group message to every active player.
void Server_BroadcastGroupControl(BaseGroupMessage::Type msgType, unsigned int param);

struct MissionObjectives;  // retail: CMissionObjectives

struct SetMissionMessageInfo;

// A group of up to 8 players.
class SERVER_API CPlayerGroup
{
public:
    CPlayerGroup();
    CPlayerGroup(const CPlayerGroup&) = delete;
    virtual ~CPlayerGroup();
    CPlayerGroup& operator=(const CPlayerGroup&) = delete;
    static CPlayerGroup* __cdecl FromGroupID(PlayerGroupID groupID);
    // Tells the members and the new player. Always true: a full group is not tested.
    bool AddMember(GameClientID playerID);
    // The controllers get GROUP_MEMBER_LEFT while the player is still a member. An empty group is
    // not deleted.
    bool DelMember(GameClientID playerID);
    // DelMember for a player who leaves. A group without members deletes itself.
    void RemoveMember(GameClientID playerID);
    bool IsMember(GameClientID playerID) const;
    bool AddInvite(GameClientID playerID);
    bool DelInvite(GameClientID playerID);
    bool IsInvited(GameClientID playerID) const;
    unsigned int GetMemberCount() const;
    // Members in the order of their ids. 0 for an invalid index.
    GameClientID GetMember(int index) const;
    unsigned int GetInviteCount() const;
    PlayerGroupID GetID() const;
    bool IsFull() const;
    // Removes the player and the invitation. A group without members deletes itself.
    void HandleClientLogout(GameClientID playerID);
    // Removes the invitations of a player who leaves: the next player gets the same id.
    static void DelAllInvites(GameClientID playerID);
    void SendGroup(BaseGroupMessage::Type msgType, unsigned int param);
    void SendChat(int style, const wchar_t* msg, ...);
    void DeliverChat(unsigned long size, const void* data);
    void SetMissionObjectives(MissionObjectives const& objs);
    void SetMissionMessage(SetMissionMessageInfo const& msg);
    // Adds the ids to outMembers.
    void StoreMemberList(std::vector<GameClientID>& outMembers);
    // Each member gets the full amount.
    void RewardMembers(int amount);
    // The first value that is not 0 among the members.
    ContentControllerID GetMissionID() const;
    GameClientID GetMissionSetBy() const;
    void SetMissionID(ContentControllerID missionID, GameClientID setBy);
protected:
    PlayerGroupID m_GroupID;
    std::set<GameClientID> m_Members;
    std::set<GameClientID> m_Invites;

    // Both are exported.
    typedef std::map<PlayerGroupID, CPlayerGroup*> GroupMapType;
    static GroupMapType s_GroupIDToGroupPtrMap;
    static PlayerGroupID s_UIGroupID;  // retail: s_uiGroupID
};

namespace pub
{

SERVER_API int __cdecl IsCommodity(const TradeGoodID& goodID, bool& outCommodity);
SERVER_API int __cdecl GetCargoHoldSize(const GameArchetypeID& shipArchID, unsigned int& outSize);
SERVER_API int __cdecl GetGoodProperties(const TradeGoodID& goodID, float& outVolume, float& outMass);
SERVER_API int __cdecl GetLoadoutName(const unsigned int& loadoutID, char* outBuffer, int maxLen);
SERVER_API int __cdecl GetLoadoutID(unsigned int& outID, const char* nickname);
SERVER_API int __cdecl GetLoadout(EquipDescVector& outLoadout, const unsigned int& loadoutID);
SERVER_API int __cdecl GetEquipmentID(GameArchetypeID& outID, const char* nickname);
SERVER_API int __cdecl GetGoodID(TradeGoodID& outID, const char* nickname);
SERVER_API int __cdecl GetShipID(GameArchetypeID& outShipArch, const char* shipName);
SERVER_API int __cdecl TranslateArchToGood(const GameArchetypeID& archID, TradeGoodID& outGoodID);
SERVER_API int __cdecl GetVoiceID(VoiceProfileID& outID, const char* nickname);
SERVER_API int __cdecl GetCostumeID(int& outID, const char* nickname);
SERVER_API struct IFileSystem* __cdecl GetDataPath();
// In game days, with the time base.
SERVER_API int __cdecl GetTime(double& outTime);
// In seconds, with the time base.
SERVER_API int __cdecl GetRwTime(double& outTime);
SERVER_API bool __cdecl SinglePlayer();
// 0 starts. Each call searches from the start.
SERVER_API bool __cdecl NextSystemID(StarSystemID& outID);
// 0 starts. Each call searches from the start.
SERVER_API bool __cdecl NextBaseID(UniverseBaseID& outID);
SERVER_API int __cdecl GetSystemID(StarSystemID& outID, const char* nickname);
SERVER_API int __cdecl GetSystemGateConnection(const WorldObjectID& gateID, StarSystemID& outConnectedSystemID);
SERVER_API int __cdecl GetBaseID(UniverseBaseID& outID, const char* nickname);
// Single player only. Type 1 writes the autosave; any other value is the description id of a
// mission save.
SERVER_API int __cdecl Save(GameClientID playerID, unsigned int saveType);
SERVER_API int __cdecl BuildSystemReader(INIReader& reader, const StarSystemID& systemID);
SERVER_API int __cdecl BuildBaseReader(INIReader& reader, const UniverseBaseID& baseID);
SERVER_API unsigned int __cdecl GetSystemNickname(char* outBuffer, unsigned int maxLen, const StarSystemID& systemID);
SERVER_API unsigned int __cdecl GetBaseNickname(char* outBuffer, unsigned int maxLen, const UniverseBaseID& baseID);
SERVER_API int __cdecl GetBaseStridName(unsigned int& outStrid, const UniverseBaseID& baseID);
SERVER_API int __cdecl GetLocations(const UniverseBaseID& baseID, BaseRoomID* const outLocations, unsigned int maxCount, unsigned int& outCount);
SERVER_API unsigned int __cdecl GetLocationNickname(char* outBuffer, unsigned int maxLen, const BaseRoomID& roomID);
SERVER_API int __cdecl GetBases(const StarSystemID& systemID, UniverseBaseID* const outBases, unsigned int maxCount, unsigned int& outCount);
SERVER_API int __cdecl GetSystem(StarSystemID& outSystemID, const UniverseBaseID& baseID);
SERVER_API unsigned int __cdecl GetNicknameID(const char* nickname);  // retail: GetNicknameId
// retail: TranslateSystemToMsgIdPrefix
SERVER_API int __cdecl TranslateSystemToMsgIDPrefix(StarSystemID systemID, FixedString<64>& outPrefix);
// retail: TranslateShipToMsgIdPrefix
SERVER_API int __cdecl TranslateShipToMsgIDPrefix(GameArchetypeID shipArchID, FixedString<64>& outPrefix);
// retail: TranslateGoodToMsgIdPrefix
SERVER_API int __cdecl TranslateGoodToMsgIDPrefix(TradeGoodID goodID, FixedString<64>& outPrefix);
SERVER_API int __cdecl GetType(const GameArchetypeID& shipArchID, unsigned int& outType);
SERVER_API int __cdecl GetShipArchSTRID(const GameArchetypeID& shipArchID, unsigned int& outStrid);
SERVER_API int __cdecl GetFullHealth(const GameArchetypeID& shipArchID, unsigned int& outHealth);
SERVER_API int __cdecl GetSolarType(const GameArchetypeID& solarArchID, unsigned int& outType);
SERVER_API int __cdecl GetMaxHitPoints(GameArchetypeID const& solarArchID, int& outHP);
SERVER_API unsigned short __cdecl MakeID(const char* nickname);  // retail: MakeId
SERVER_API void __cdecl DebugPrint(const char* msg, PubDebugLevel level);
SERVER_API int __cdecl GetNavMapScale(StarSystemID systemID, float& outScale);
SERVER_API int __cdecl ReportFreeTerminal(int terminalIndex);
SERVER_API HINSTANCE __cdecl DLLLoadLibrary(const char* dllPath);  // retail: DLL_LoadLibrary

namespace Market
{
    SERVER_API int __cdecl GetMinInventory(UniverseBaseID baseID, TradeGoodID goodID, int& outInv);
    SERVER_API int __cdecl GetPrice(UniverseBaseID baseID, TradeGoodID goodID, float& outPrice);
    SERVER_API int __cdecl GetNominalPrice(TradeGoodID goodID, float& outPrice);
    SERVER_API int __cdecl GetGoodJumpDist(TradeGoodID goodID, unsigned int& outDist);
    SERVER_API int __cdecl IsGoodInDemand(UniverseBaseID baseID, TradeGoodID goodID, bool& outDemand);
    SERVER_API int __cdecl GetNumCommoditiesForSale(UniverseBaseID baseID, int* outCount);
    // outCount: the size of outGoods, then the ids written.
    SERVER_API int __cdecl GetCommoditiesForSale(UniverseBaseID baseID, TradeGoodID* const outGoods,
                                                 int* outCount);
    SERVER_API int __cdecl GetNumCommoditiesInDemand(UniverseBaseID baseID, int* outCount);
    // outCount: the size of outGoods, then the ids written.
    SERVER_API int __cdecl GetCommoditiesInDemand(UniverseBaseID baseID, TradeGoodID* const outGoods,
                                                  int* outCount);
}

namespace Audio
{
    struct Tryptich
    {
        unsigned int SpaceMusic;
        unsigned int DangerMusic;
        unsigned int BattleMusic;
        unsigned int OverrideMusic;
        // The music does not loop.
        bool PlayOnce;
        // The bits of a float: the fade time, -1.0f for none.
        unsigned int FadeBits;
    };

    SERVER_API int __cdecl SetMusic(GameClientID playerID, const Tryptich& track);
    SERVER_API int __cdecl CancelMusic(GameClientID playerID);
    SERVER_API int __cdecl PlaySoundEffect(GameClientID playerID, unsigned int soundID);
}

namespace Phantom
{
    SERVER_API int __cdecl Create(StarSystemID systemID, const Vector& size, const Vector& pos, const Matrix& orient, unsigned int typeMask, void*& outHandle);
    SERVER_API int __cdecl Create(StarSystemID systemID, float radius, const Vector& center, unsigned int typeMask, void*& outHandle);
    SERVER_API int __cdecl Destroy(void* handle);
    SERVER_API int __cdecl SetActive(void* handle, bool active);
    SERVER_API int __cdecl Attach(const WorldObjectID& objID, void* handle);
    SERVER_API int __cdecl Detach(void* handle);
}

namespace AI
{
    SERVER_API OpRtype __cdecl SubmitState(WorldObjectID flid, CBaseOp* op);
    SERVER_API OpRtype __cdecl SubmitDirective(WorldObjectID flid, CBaseOp* op);
    // retail: set_directive_priority
    SERVER_API OpRtype __cdecl SetDirectivePriority(WorldObjectID flid, DirectivePriority priority);
    SERVER_API int __cdecl GetBehaviorID(WorldObjectID flid);  // retail: get_behavior_id
    SERVER_API int __cdecl GetStateGraphID(WorldObjectID flid);  // retail: get_state_graph_id
    // retail: get_personality
    SERVER_API bool __cdecl GetPersonality(WorldObjectID flid, Personality& outPersonality);
    // retail: enable_maneuver
    SERVER_API bool __cdecl EnableManeuver(WorldObjectID flid, int maneuverID, bool enable);
    SERVER_API bool __cdecl EnableAllManeuvers(WorldObjectID flid);  // retail: enable_all_maneuvers
    SERVER_API bool __cdecl LockManeuvers(WorldObjectID flid, bool lock);  // retail: lock_maneuvers
    // retail: get_scan_response
    SERVER_API ScanResponse __cdecl GetScanResponse(WorldObjectID scannerFlid, WorldObjectID targetFlid, TradeGoodID goodID);
    // retail: submit_forced_target
    SERVER_API bool __cdecl SubmitForcedTarget(WorldObjectID shipID, WorldObjectID targetID);
    // retail: remove_forced_target
    SERVER_API bool __cdecl RemoveForcedTarget(WorldObjectID shipID, WorldObjectID targetID);
    // retail: set_player_enemy_clamp
    SERVER_API bool __cdecl SetPlayerEnemyClamp(WorldObjectID shipID, int minRep, int maxRep);
    // shipFlid gets a new leader and offset.
    // retail: update_formation_state
    SERVER_API FormationRtype __cdecl UpdateFormationState(WorldObjectID shipFlid, WorldObjectID leaderFlid, const Vector& offset);
    SERVER_API void __cdecl RefreshStateGraph(WorldObjectID flid);  // retail: refresh_state_graph
}

namespace Player
{
    struct MissionObjective
    {
        unsigned int Type = 0;
        FmtStr Description;
    };

    SERVER_API int __cdecl GetRep(const GameClientID& playerID, int& outRep);
    // Lets the plugins of the server change how NPCs call a player. Decomp-only.
    SERVER_API void __cdecl ChangeCallSign(DecompServerCallSignArgs& callSign);
    SERVER_API int __cdecl SendNNMessage(GameClientID playerID, VoiceLineID messageID);
    SERVER_API int __cdecl ForceLand(GameClientID playerID, UniverseBaseID baseID);
    SERVER_API int __cdecl RevertCamera(GameClientID playerID);
    SERVER_API int __cdecl SetCamera(GameClientID playerID, const Transform& transform, float fov,
                                     float aspect);
    SERVER_API int __cdecl EnumerateCargo(const GameClientID& playerID,
                                          CCargoEnumerator& enumerator);
    SERVER_API int __cdecl RemoveCargo(const GameClientID& playerID, unsigned short cargoSlot,
                                       unsigned int quantity);
    // Into the ship in space or, on a base, into the equipment of the player.
    SERVER_API int __cdecl AddCargo(const GameClientID& playerID, const TradeGoodID& goodID,
                                    unsigned int quantity, float health, bool missionFlag);
    SERVER_API int __cdecl SetShipAndLoadout(const GameClientID& playerID, GameArchetypeID shipArchID,
                                             const EquipDescVector& loadout);
    // The volume of the hold minus the cargo. Below 0 for an overloaded ship.
    SERVER_API int __cdecl GetRemainingHoldSize(const GameClientID& playerID, float& outRemaining);
    SERVER_API int __cdecl InspectCash(const GameClientID& playerID, int& outCash);
    SERVER_API int __cdecl GetNumMissionSuccesses(const GameClientID& playerID, int& outCount);
    SERVER_API int __cdecl SetNumMissionSuccesses(const GameClientID& playerID, int count);
    SERVER_API int __cdecl GetNumMissionFailures(const GameClientID& playerID, int& outCount);
    SERVER_API int __cdecl SetNumMissionFailures(const GameClientID& playerID, int count);
    // Always 0. An unknown player leaves outMsnID unchanged.
    SERVER_API int __cdecl GetMsnID(GameClientID playerID, ContentControllerID& outMsnID);
    SERVER_API int __cdecl SetStoryCue(const GameClientID& playerID, unsigned int cueID);
    SERVER_API int __cdecl CfgInterfaceNotification(GameClientID playerID, unsigned int notifType,
                                                    bool enable, int param);
    SERVER_API int __cdecl SetInitialPos(const GameClientID& playerID, const Vector& position);
    SERVER_API int __cdecl SetInitialOrnt(const GameClientID& playerID, const Matrix& orientation);
    SERVER_API int __cdecl AdjustCash(const GameClientID& playerID, int amount);
    // The archetype, also on a base.
    SERVER_API int __cdecl GetShipID(const GameClientID& playerID, GameArchetypeID& outShipArch);
    // The object in space.
    SERVER_API int __cdecl GetShip(const GameClientID& playerID, WorldObjectID& outShipObjID);
    // Also on a base.
    SERVER_API int __cdecl GetSystem(const GameClientID& playerID, StarSystemID& outSystemID);
    SERVER_API int __cdecl GetBase(const GameClientID& playerID, UniverseBaseID& outBaseID);
    SERVER_API int __cdecl GetAssetValue(const GameClientID& playerID, float& outValue);
    SERVER_API int __cdecl GetRank(const GameClientID& playerID, int& outRank);
    SERVER_API int __cdecl SetRank(GameClientID playerID, int rank);
    // The players that this player has killed.
    SERVER_API int __cdecl GetNumKills(const GameClientID& playerID, int& outKills);
    SERVER_API int __cdecl SetNumKills(const GameClientID& playerID, int kills);
    // Stores both ids and tells the client. notify sends MissionSaveA first.
    SERVER_API int __cdecl SetMsnID(GameClientID playerID, ContentControllerID missionID,
                                   GameClientID subID, bool notify, unsigned int notifyArg);
    SERVER_API int __cdecl DisplayMissionMessage(GameClientID const& playerID, FmtStr const& text,
                                                MissionMessageType msgType, bool broadcast);
    SERVER_API int __cdecl PopUpDialog(GameClientID playerID, FmtStr const& title,
                                      FmtStr const& text, unsigned int buttons);
    SERVER_API int __cdecl LoadHint(GameClientID playerID, CBaseHint* hint);
    SERVER_API int __cdecl MarkObj(GameClientID playerID, WorldObjectID objectID, MarkObjMode markType);
    SERVER_API int __cdecl SetMoneyNeededToNextRank(GameClientID playerID, int money);
    SERVER_API int __cdecl GetMoneyNeededToNextRank(const GameClientID& playerID, int& outMoney);
    SERVER_API int __cdecl ReturnPlayerStats(GameClientID playerID, unsigned char const* data, int dataLen);
    SERVER_API int __cdecl ReturnBestPath(GameClientID playerID, unsigned char const* data, int dataLen);
    // Replaces the list. A player without a group is the only member.
    SERVER_API int __cdecl GetGroupMembers(GameClientID playerID, std::vector<GameClientID>& outMembers);
    // 1 without a group.
    SERVER_API int __cdecl GetGroupSize(GameClientID playerID, unsigned int& outSize);
    // Each member gets the full amount; a player without a group too.
    SERVER_API int __cdecl RewardGroup(GameClientID playerID, int amount);
    SERVER_API int __cdecl GetName(GameClientID playerID, std::wstring& outName);
    SERVER_API int __cdecl IsGroupMember(GameClientID playerID, GameClientID otherID, bool& outResult);
    SERVER_API int __cdecl RemoveFromGroup(GameClientID playerID);
    // The client shows the costume from the next landing on.
    SERVER_API int __cdecl SetMonkey(GameClientID playerID);
    SERVER_API int __cdecl SetRobot(GameClientID playerID);
    SERVER_API int __cdecl SetTrent(GameClientID playerID);
    SERVER_API int __cdecl SetMissionObjectives(const GameClientID& playerID,
                                                const ContentControllerID& missionID,
                                                const MissionObjective* objs, unsigned int count,
                                                const FmtStr& title, RmMissionType type,
                                                const FmtStr& desc);
    SERVER_API int __cdecl ReplaceMissionObjective(const GameClientID& playerID, const ContentControllerID& missionID, unsigned int index, const MissionObjective& obj);
    SERVER_API int __cdecl SetMissionObjectiveState(const GameClientID& playerID, const ContentControllerID& missionID, int index, unsigned int state);
}

} // namespace pub

// COwnerList<CargoDesc> is exported by Common.dll, Server.dll and Freelancer.exe. Each of them
// expands OWNERLIST_CARGODESC_EXPORTS once.
namespace pub
{
namespace SpaceObj
{
    // SpaceObjInfo.h.
    struct CargoDesc;

    // maxHPLoss: the part of the maximum hit points that the object can still lose.
    SERVER_API int __cdecl SetInvincible(WorldObjectID objID, bool invincible, bool playerCanDamage,
                                        float maxHPLoss);
    // The same with the two flags passed on unchanged.
    SERVER_API int __cdecl SetInvincible2(WorldObjectID objID, bool invincible, bool fromPlayers,
                                         float maxHPLoss);
    SERVER_API int __cdecl GetInvincible(WorldObjectID objID, bool& outFromPlayers, bool& outProtect,
                                         float& outMaxHPLoss);

    SERVER_API int __cdecl GetType(WorldObjectID objID, unsigned int& outType);
    SERVER_API int __cdecl GetJumpTarget(const WorldObjectID& objID, StarSystemID& outSystemID,
                                         WorldObjectID& outGateID);

    SERVER_API int __cdecl GetDockingTarget(const WorldObjectID& objID, UniverseBaseID& outTarget);

    SERVER_API int __cdecl GetRep(WorldObjectID objID, int& outRep);

    SERVER_API int __cdecl GetRelativeHealth(WorldObjectID const& objID, float& outRatio);

    SERVER_API int __cdecl SetRelativeHealth(const WorldObjectID& objID, float ratio);

    SERVER_API int __cdecl GetHealth(const WorldObjectID& objID, float& outCurrent, float& outMax);

    SERVER_API int __cdecl GetShieldHealth(const WorldObjectID& objID, float& outCurrent, float& outMax,
                                           bool& outActive);

    SERVER_API int __cdecl GetMass(const WorldObjectID& objID, float& outMass);
    SERVER_API int __cdecl GetCenterOfMass(const WorldObjectID& objID, Vector& outCenter);
    SERVER_API int __cdecl AddImpulse(const WorldObjectID& objID, const Vector& impulse, const Vector& point);

    // From the surface. 0 for an object that is no solar.
    SERVER_API int __cdecl GetAtmosphereRange(const WorldObjectID& objID, float& outRange);
    // -1 when outName is too short.
    SERVER_API int __cdecl GetSolarArchetypeNickname(char* outName, int maxLen, GameArchetypeID archID);

    SERVER_API int __cdecl LightFuse(const WorldObjectID& objID, const char* fuseName, float delay);

    // Sends the request to clientID.
    SERVER_API int __cdecl RequestSpaceScript(const WorldObjectID& objID, const Vector& pos,
                                              RequestSpaceScriptCameraMode cameraMode,
                                              GameClientID clientID, const char* scriptName);

    SERVER_API int __cdecl GetLocation(WorldObjectID objID, Vector& outPos, Matrix& outOrient);

    SERVER_API int __cdecl GetSystem(WorldObjectID objID, StarSystemID& outSystemID);

    SERVER_API int __cdecl GetRadius(WorldObjectID const& objID, float& outRadius,
                                     Vector& outCenter);

    // The range of the atmosphere around the object.
    SERVER_API int __cdecl GetBurnRadius(const WorldObjectID& objID, float& outRadius,
                                         Vector& outCenter);

    // Of a ship or solar.
    SERVER_API int __cdecl GetSolarArchetypeID(WorldObjectID objID, GameArchetypeID& outArchID);

    SERVER_API int __cdecl GetTarget(WorldObjectID const& objID, WorldObjectID& outTargetID);

    SERVER_API int __cdecl GetSolarRep(WorldObjectID solarID, int& outRep);

    SERVER_API int __cdecl GetSolarParent(WorldObjectID const& objID, WorldObjectID& outParentID);

    SERVER_API int __cdecl GetTradelaneNextAndPrev(const WorldObjectID& objIDRef,
                                                   WorldObjectID& outNext, WorldObjectID& outPrev);

    SERVER_API int __cdecl GetMotion(WorldObjectID objID, Vector& outLinear, Vector& outAngular);

    // goodID is a good, not an object.
    SERVER_API int __cdecl GetArchetypeID(TradeGoodID const& goodID, GameArchetypeID& outArchID);

    SERVER_API int __cdecl GetCargoSpaceOccupied(WorldObjectID const& objID, unsigned int& outOccupied);

    SERVER_API int __cdecl SendComm(WorldObjectID senderID, WorldObjectID targetID,
                                     VoiceProfileID voiceID, const Costume* commCostume,
                                     unsigned int captionIDs, VoiceLineID const* textIDs,
                                     int textCount, unsigned int permutationIDs, float duration,
                                     bool interrupt);

    SERVER_API int __cdecl DrainShields(WorldObjectID objID);

    // 0 when the object exists and is not destroyed.
    SERVER_API int __cdecl ExistsAndAlive(WorldObjectID objID);

    SERVER_API int __cdecl GetVoiceID(WorldObjectID const& objID, VoiceProfileID& outVoiceID);

    SERVER_API int __cdecl DockRequest(const WorldObjectID& objID, const WorldObjectID& targetID);

    // dockPort is -1 for any port.
    SERVER_API int __cdecl Dock(const WorldObjectID& shipID, const WorldObjectID& targetID,
                                int dockPort, DockHostResponse response);

    // Docks without a flight. The result is the same for a refused request.
    SERVER_API int __cdecl InstantDock(const WorldObjectID& shipID, const WorldObjectID& targetID,
                                       int dockPort);

    SERVER_API int __cdecl Relocate(const WorldObjectID& objID, const StarSystemID& systemID,
                                    const Vector& position, const Matrix& orientation);

    SERVER_API int __cdecl JumpIn(const WorldObjectID& shipID, const WorldObjectID& gateID);

    SERVER_API int __cdecl GetHardpoint(const WorldObjectID& objID, const char* hardpointName,
                                        Vector* outPosition, Matrix* outOrientation);

    SERVER_API int __cdecl Launch(const WorldObjectID& launchObjID, const WorldObjectID& dockObjID,
                                  int dockPortIndex);

    // param is the terminal of a dock target or the ship at a trade-lane ring.
    SERVER_API int __cdecl Activate(const WorldObjectID& objID, bool activate, int param);

    SERVER_API int __cdecl FormationResponse(const WorldObjectID& objID, FormationRtype response);

    SERVER_API int __cdecl LaneResponse(const WorldObjectID& objID, DockHostResponse response);

    SERVER_API int __cdecl GetScannerRange(WorldObjectID objID, int& outRadarRange,
                                           int& outCargoScanRange);

    SERVER_API int __cdecl JettisonEquipment(const WorldObjectID& objID,
                                             const unsigned short& equipID, const int& quantity);
} // namespace SpaceObj

// -3 when the archetype has no such hardpoint, PUB_RESULT_NOT_FOUND without the archetype.
SERVER_API int __cdecl FindHardpoint(char const* name, GameArchetypeID shipArchID, Vector& outPos,
                                     Matrix& outRot);
} // namespace pub

// Exports only these members. An export of the whole class would also export MetaList<CargoDesc>.
#define OWNERLIST_CARGODESC_EXPORTS                                                               \
    template SHARED_INLINE_API COwnerList<pub::SpaceObj::CargoDesc>::COwnerList();                  \
    template SHARED_INLINE_API COwnerList<pub::SpaceObj::CargoDesc>::COwnerList(                    \
        COwnerList<pub::SpaceObj::CargoDesc> const&);                                              \
    template SHARED_INLINE_API COwnerList<pub::SpaceObj::CargoDesc>::~COwnerList();                 \
    template SHARED_INLINE_API COwnerList<pub::SpaceObj::CargoDesc>&                               \
        COwnerList<pub::SpaceObj::CargoDesc>::operator=(COwnerList<pub::SpaceObj::CargoDesc> const&); \
    template SHARED_INLINE_API void COwnerList<pub::SpaceObj::CargoDesc>::Free();
