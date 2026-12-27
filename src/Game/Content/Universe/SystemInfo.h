// The systems with their zones, patrol paths, trade lanes, solar NPCs, players and space
// objects.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/ControllerMessages.h"
#include "Server/Pub.h"
#include "X86Math/X86Math.h"
#include "Encounters/PatrolPath.h"
#include "NPCs/SolarNpc.h"
#include "Encounters/EncounterParameters.h"
#include "SystemZoneEnumerator.h"
#include "TradeLane.h"

#include <cstdlib>
#include <list>
#include <map>
#include <utility>
#include <vector>

class INIReader;
class CContentNpcShip;
class CContentPlayerShip;
struct ContentNpcShipParams;
struct SpawnRequest;
struct CSystemInfo;
struct SystemZone;
struct ZonePathLabel;

// *outClosest is the point of the segment that is nearest to point.
double __cdecl DistanceSquaredToSegment(Vector const& point, Vector const& start,
                                        Vector const& end, Vector* outClosest);

// coneAngle is the full angle in degrees around the -z axis of the viewer.
bool __cdecl IsPointInViewCone(Vector const& point, SpaceObjPlacement const* viewer,
                               float maxDistance, float coneAngle);

struct CSystemInfo : public CCommReferrable
{
private:
    StarSystemID m_SystemID;
    int m_LoadCount = 0;
    // One for each path_label. They stay after Unload.
    std::vector<PatrolPath> m_Paths;
    std::vector<SystemZone> m_Zones;
    std::map<SpaceZoneID, SystemZone*> m_ZoneByID;
    ReputationGroupID m_LocalFaction = (ReputationGroupID)0;  // [System] local_faction
    // Only while the system is fully loaded.
    std::vector<CSolarNpc> m_SolarNpcs;
    // The objects that missions have created.
    std::vector<unsigned int> m_MissionObjects;
    // Lines of mission dialogs that have ended without being spoken.
    std::vector<pub::Controller::CommCompleteMessage> m_SkippedComms;
    // Mission objects that are destroyed when no player is near.
    std::vector<unsigned int> m_DeferredDestroyObjects;
    std::vector<CContentPlayerState*> m_Players;
    // NPC ships. The system owns them.
    std::list<CContentNpcShip*> m_SpaceObjs;
    std::vector<TradeLane> m_TradeLanes;
    // By ring id.
    std::map<unsigned int, TradeLane*> m_TradeLaneByRing;
    std::vector<SystemJump> m_Jumps;
    bool m_RpopSolarDetection = true;
    // Null except while the zones are read.
    std::map<unsigned int, EncounterParameters*>* m_EncounterParameters = nullptr;

    void LoadEncounterParameters(INIReader* reader);
    void LoadLaneRingOrJump(INIReader* reader, std::map<unsigned int, TradeLaneRingInfo>* rings);

public:
    explicit CSystemInfo(StarSystemID systemID);

    StarSystemID GetSystemID() const { return m_SystemID; }
    std::list<CContentNpcShip*> const& GetSpaceObjs() const { return m_SpaceObjs; }
    std::vector<SystemJump> const& GetJumps() const { return m_Jumps; }

    void Load(bool loadEncounters);
    // Counts the loads; only the first one reads the system.
    void LoadFromReader(INIReader* reader, bool loadEncounters);
    // The last call removes the jumps and the zones.
    void Unload();
    // Also reads rpop_solar_detection. Resets the reader.
    void LoadSolarNpcs(INIReader* reader);
    // With solar NPCs and encounters.
    void LoadFull();
    void UnloadFull();

    // Adds the player only once.
    void AddPlayer(CContentPlayerState* player);
    // In single player the space objects go too when no player's ship is left.
    void RemovePlayer(CContentPlayerState* player);
    // Single player only, else does nothing.
    void OnPlayerChanged();
    // Destroys all space objects and mission objects unless a player has a ship here.
    void DestroyObjectsIfUnoccupied();

    void AddMissionObject(unsigned int spaceObjID);
    // Also frees the reputation of a mission object. Does not destroy the object.
    void RemoveMissionObject(unsigned int spaceObjID);
    // Marks the object to be destroyed when no player is near, or removes the mark.
    void SetObjectFlag(unsigned int spaceObjID, bool flag);
    std::vector<unsigned int>* GetMissionObjects();
    void DestroyMissionObjects();
    void AddSpaceObj(CContentNpcShip* ship);
    // deleteFlag also deletes the object.
    void RemoveSpaceObj(unsigned int spaceObjID, bool deleteFlag);
    // A player's ship or a space object.
    CContentShipBase* FindShip(unsigned int spaceObjID);
    // Also finds solar NPCs.
    CContentSpaceObj* FindShipOrSolar(unsigned int spaceObjID);
    // Only space objects, not the ships of players.
    CContentNpcShip* FindSpaceObj(unsigned int spaceObjID);
    CContentNpcShip* FindSpaceObjByNickname(char const* nickname);
    // For space objects, solar NPCs and the ships of players. With skip the lines are not spoken.
    void SendPendingComms(unsigned int key, bool skip);
    // Stores the line for ReportSkippedComms.
    void AddSkippedComm(unsigned int speakerID, unsigned int listenerID, unsigned int textID);
    // Tells all controllers that the stored lines have ended, and stores the lines that wait for them.
    void ReportSkippedComms();

    // *outDistanceSq is -1 when a ship is near or no player has a ship, else the squared
    // distance of the nearest one.
    bool IsPlayerShipNear(Vector const& point, float radius, float* outDistanceSq);
    // Clears *out first.
    void FindPlayersNear(Vector const& point, float radius, std::vector<CContentPlayerState*>* out);
    // coneAngle is the full angle in degrees.
    bool IsSeenByPlayerShip(Vector const& point, float maxDistance, float coneAngle) const;
    // True near the ring where a player who travels in a trade lane will leave it.
    bool IsNearPlayerTradeLaneEndRing(Vector const& point, float radius) const;
    // True near the part of a trade lane that a player travels.
    bool IsNearPlayerTradeLaneSegment(Vector const& point, float radius) const;
    // With a dock target the ship waits in the launch queue. *outShip can then be null or
    // another ship, and the result is not 0 while ships wait. outShip is optional.
    int CreateNpcShip(ContentNpcShipParams const* params, unsigned int dockTarget,
                      CContentNpcShip** outShip);
    // Stops at the first SpacePop ship with a result other than 0 and returns that result.
    // outShips is optional.
    int CreateNpcShips(std::list<ContentNpcShipParams> const& paramsList,
                       unsigned int dockTarget, std::list<CContentNpcShip*>* outShips);
    // The ship arrives through the jump object gateID.
    void AddJumpingInSpaceObj(CContentNpcShip* ship, unsigned int gateID);

    // Switches the radio of all NPC ships off while a player is in combat.
    void SetNpcShipsCommEnabled(bool enabled);
    // Seconds of lifetime used per second; negative to give the ship its whole lifetime back.

    double GetNpcShipLifeRate(CContentNpcShip const* ship);
    void DestroyFlaggedObjectsAwayFromPlayers();
    // Destroys the NPC ships whose lifetime is over.
    void UpdateNpcShipLives(float deltaTime);

    // False when the system does not have the encounter. *out then stays as it is.
    bool GetEncounterParameters(unsigned int id, EncounterParameters* out);

    SystemZone* FindZone(SpaceZoneID zoneID);
    // The zone with the smallest radius around position, or null.
    SystemZone* FindSmallestZoneAt(Vector const& position);

    // Empties labels. Returns the number of paths.
    int BuildPatrolPaths(std::vector<ZonePathLabel>* labels);
    // Tells each path the dock objects near its zones.
    void RegisterPathObjects();

    std::vector<TradeLane>* GetTradeLanes();
    // Clears *out first. A radius of -1 stands for every lane.
    void FindTradeLanesNear(Vector const& position, float radius, std::vector<TradeLane*>* out);
    // As FindTradeLanesNear, with the rings of the lanes.
    void FindTradeLaneRingListsNear(Vector const& position, float radius,
                                    std::vector<std::vector<TradeLaneRing>>* out);
    // False and null for an unknown ring.
    bool FindTradeLaneByRing(unsigned int ringID, TradeLane** outLane);
    // False for an unknown ring. *outRings then stays as it is.
    bool GetTradeLaneRingsByRing(unsigned int ringID, std::vector<TradeLaneRing>* outRings);
    // From the [Object] sections. Empties rings and returns the number of lanes.
    int BuildTradeLanes(std::map<unsigned int, TradeLaneRingInfo>* rings);
    // From the live rings, with the zones that can attack each ring. Returns the number of
    // lanes.
    int RebuildTradeLanes();
    // Finds the patrol zones at position that have a tradelane_attack and factions hostile to
    // affiliation.
    void CollectRingCandidates(Vector const& position, ReputationGroupID affiliation,
                               TradeLaneRingCandidates* out);
    // A player enters the lane at ring entryIndex. By chance, at most every 180 s, NPCs hostile
    // to the owner of a ring ahead stop the lane there and attack. No attack in the destination
    // system of the player's mission, near another player or in a lane with a destroyed ring.
    void SpawnTradeLaneAttack(CContentPlayerShip const* playerShip, int direction, int entryIndex,
                              TradeLane* lane);
    // The ring must be known.
    void AddTradeLaneShip(unsigned int ringID, int direction, unsigned int shipID);
    // Ring 0 stands for every lane. The time the ship leaves is kept.
    void RemoveTradeLaneShip(unsigned int shipID, unsigned int ringID);
    std::vector<CContentPlayerState*>* GetPlayers();

    // Sends one line. Returns the result of pub::SpaceObj::SendComm.
    int SendComm(unsigned int senderID, unsigned int targetID, unsigned int textID,
                 unsigned int voiceID, unsigned int captionIDs, Costume const* commCostume,
                 float duration);

    // Player stands for the ship of the player on the mission controllerID; in single player,
    // without such a player, for the ship of the first one. 0 when there is no object of this
    // name.
    unsigned int FindObjectIDByName(FixedString<0x30> const& name, unsigned int controllerID) const;

    // The objects within range of position where ships of classIDs can dock, except excludeID
    // and gates locked for NPCs. An object that is no jump object must have a base of the
    // faction group. At most 32 objects are searched. Returns the size of *out.
    int CollectDockTargets(std::vector<unsigned int> const& classIDs,
                           ReputationGroupID group, unsigned int excludeID,
                           Vector const& position, float range, unsigned int typeMask,
                           std::vector<unsigned int>* out);
    // 0 when there is none.
    unsigned int PickDockTarget(std::vector<unsigned int> const& classIDs,
                                ReputationGroupID group, unsigned int excludeID,
                                Vector const& position, float range,
                                unsigned int typeMask);
    // As PickDockTarget, for the objects at the points first to last of the path. They must be
    // at least minDistanceSq, a squared distance, from excludeID. 0 when there is none.
    unsigned int PickPathDockTarget(std::vector<unsigned int> const& classIDs,
                                    ReputationGroupID group,
                                    unsigned int excludeID, PatrolPath* path,
                                    int first, int last, float minDistanceSq,
                                    unsigned int typeMask);
    // 1 when secondRing follows firstRing in its lane, else -1; 0 when an id is 0. firstRing
    // must be known.
    int GetTradeLaneRingOrder(unsigned int firstRing, unsigned int secondRing) const;
    // The distance to the nearest ship that travels the lane in direction, negative when
    // position is behind it. False when there is none. The ring must be known.
    bool GetLaneShipDistance(int direction, unsigned int ringID,
                             Vector const& position, float* outDistance);
    // Seconds since a ship last left the lane in direction, -1 when none has. The ring must be
    // known.
    double GetTimeSinceLaneLeave(int direction, unsigned int ringID) const;
};

int __cdecl SendSpaceComm(unsigned int senderID, unsigned int targetID,
                          unsigned int const* textIDs, int textCount, unsigned int voiceID,
                          unsigned int captionIDs, Costume const* commCostume, unsigned int permutationIDs,
                          float duration, bool interrupt);

extern std::map<StarSystemID, CSystemInfo> g_SystemInfos;

std::map<StarSystemID, CSystemInfo>* __cdecl GetSystemInfos();
CSystemInfo* __cdecl FindSystemInfo(StarSystemID systemID);
// The size of rings when the ring is not in it.
size_t FindRingIndex(std::vector<TradeLaneRing> const& rings, unsigned int ringID);
void __cdecl BuildSystemInfos();
void __cdecl ClearSystemInfos();
void __cdecl LoadDynSysInfo(INIReader* reader);
