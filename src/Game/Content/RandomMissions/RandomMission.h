// The data of a random mission and the loader that creates it for a mission vendor or bar
// offer, or reads it from a saved game.
//
// Retail: Content.dll.

#pragma once

#include "Bases/BaseDB.h"
#include "Core/ContentRef.h"
#include "Server/Controller.h"
#include "Common/FmtStr.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <list>
#include <vector>

class INIReader;
class CRmOffer;
struct CSystemInfo;
struct MissionVendorOfferDescription;

// The way from the offer base to the mission's system is blocked.
constexpr int RM_REFUSAL_ROUTE_BLOCKED = 2;

// Why a mission failed or a player had to leave it. CDestroyMission::GetReasonIDs gives the
// text.
enum RmFailReason : int
{
    RM_FAIL_UNKNOWN_0 = 0,
    RM_FAIL_LEFT_GROUP = 1,
    RM_FAIL_PLAYER_LOST_SP = 2,             // also when the last player left the area
    RM_FAIL_PLAYER_LOST_MP = 3,
    RM_FAIL_TRACTOR_LOOT_DESTROYED = 4,
    RM_FAIL_RETURN_LOOT_DESTROYED = 5,
    RM_FAIL_DESTROY_LOOT_LOST = 6,
    RM_FAIL_TRACTOR_LOOT_LOST = 7,
    RM_FAIL_RETURN_LOOT_LOST = 8,
    RM_FAIL_LOOT_HOLDER_DIED = 9,           // he had tractored in the loot
    RM_FAIL_LOOT_DOCKED_ELSEWHERE = 10,     // at another base than the offer base
    RM_FAIL_LEFT_COMBAT_SP = 11,            // stayed out of the combat area too long
    RM_FAIL_LEFT_COMBAT_MP = 12,
    RM_FAIL_DOCKED = 13,
    RM_FAIL_LOGGED_OUT = 14,
};

// A path from the root of the vignette tree to an offer. True is the first child, false the
// second. Saved as "tree_path = TFFT...".
struct CRmTreePath
{
    std::vector<bool> Bits;

    virtual void Save(FILE* file);
    virtual void Load(INIReader* reader);
};

// What every random mission saves.
class CRmMissionDataBase : public pub::Controller::CCreateParms, public CContentRefObject
{
public:
    unsigned int PlayerID = 0;
    unsigned int DestSys = 0;
    int OfferGroup = -1;
    unsigned int EnemyGroup = NO_AFFILIATION;
    unsigned int OfferBase = 0;
    int OfferIDs = 0;
    FmtStr Description;
    int Reward = 0;
    float RepReward = 0.0f;
    float RepHit = 0.0f;
    // Seconds during which the players' system flags are kept up to date; not saved.
    float FlagTime = 360.0f;
    float Difficulty = 0.0f;
    int JumpPref = 0;

    CRmMissionDataBase() = default;
    ~CRmMissionDataBase() override;
    virtual void Save(FILE* file);
    // Reads one key of [RandomMission].
    virtual void LoadValue(INIReader* reader);
};

// A random mission. It is also the create parameter of the "DestroyMission" controller, which
// holds a reference.
struct CRandomMissionData final : public CRmMissionDataBase
{
public:
    Vector ObjectivePos = {};
    unsigned int ObjectiveZone = 0;
    // The offer is built from it again on load; 0 when the save has no seed.
    unsigned int RandomSeed = 0;
    CRmTreePath TreePath;
    // Each holds a reference. Only the first one is used for the description.
    std::list<CRmOffer*> Offers;

    static bool Create(CRandomMissionData** outMission);

    ~CRandomMissionData() override;
    void Save(FILE* file) override;
    void LoadValue(INIReader* reader) override;

private:
    CRandomMissionData() = default;
};

inline void RmRefAddRef(CRmMissionDataBase* object)
{
    static_cast<CContentRefObject*>(object)->AddRef();
}

inline void RmRefRelease(CRmMissionDataBase* object)
{
    static_cast<CContentRefObject*>(object)->Release();
}

// The objective zones of the running missions. No new mission gets one of them.
extern std::vector<unsigned int> g_RmObjectiveZones;

enum RmCreateResult
{
    RM_CREATE_OK = 0,
    RM_CREATE_NO_ENEMY_GROUP = 1,
    RM_CREATE_NO_OFFER = 2,
    RM_CREATE_NO_OBJECTIVE = 3
};

// What a new mission is made from.
struct RmMissionRequest
{
    unsigned int PlayerID;
    unsigned int OfferBase;
    int OfferGroup;
    float Difficulty;
};

// Creates a random mission, describes its offer and tests whether a player can accept it.
class CRandomMissionLoader : public CContentRefObject
{
private:
    CRandomMissionData* m_Mission = nullptr;      // holds a reference

public:
    ~CRandomMissionLoader() override;

    // Returns an RmCreateResult. outMission gets no reference of its own.
    virtual int CreateMission(RmMissionRequest const* request,
                              CRandomMissionData** outMission);
    // Reads [RandomMission] of a saved game.
    virtual bool Load(INIReader* reader, CRandomMissionData** outMission,
                      unsigned int playerID);
    // Does nothing. The offers call it before they release the loader.
    virtual void ReleaseMission(CRandomMissionData* mission);
    virtual void GetOfferDescription(CRandomMissionData const* mission,
                                     MissionVendorOfferDescription* outDescription);
    // False, with a reason, when the way to the mission's system is blocked. Tests m_Mission,
    // not the argument.
    virtual bool CanAccept(CRandomMissionData const* mission, FmtStr* outReason, int* outCode);

private:
    // Builds the offer from the seed. Returns RM_CREATE_OK or RM_CREATE_NO_OFFER.
    int FinalizeMission();
    // True when there is no way, or a gate on it is locked for the player.
    bool IsRouteBlocked(unsigned int fromSystem, unsigned int toSystem, unsigned int playerID);
    // 0 when there is none.
    unsigned int PickObjectiveZone(unsigned int playerID, CSystemInfo* system,
                                   Vector const* position, float range);
    // Zones near the position, along the trade lanes and behind the jumps.
    void CollectZonesInRange(unsigned int playerID, CSystemInfo* system,
                             Vector const* position, float range,
                             std::vector<unsigned int>* outZones);
    void CollectZonesAlongTradeLanes(unsigned int playerID, CSystemInfo* system,
                                     Vector const* position, float range,
                                     std::vector<unsigned int>* outZones);
    void CollectZonesThroughJumps(unsigned int playerID, CSystemInfo* system,
                                  Vector const* position, float range,
                                  std::vector<unsigned int>* outZones);
    // A random faction of the system that is hostile to offerGroup, or NO_AFFILIATION.
    unsigned int PickEnemyGroup(CSystemInfo* system, Vector const* position, int offerGroup);
};

// missionType is not used. Always true; *outLoader is null when there is no memory.
bool __cdecl CreateRandomMissionLoader(char const* missionType, CRandomMissionLoader** outLoader);
