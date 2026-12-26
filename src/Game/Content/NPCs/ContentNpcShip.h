// The ships that Content creates for missions, encounters and the population of the zones. The AI
// reports tether, lead, flee and combat events to them.
//
// Retail: Content.dll.

#pragma once

#include "ContentShipBase.h"
#include "Guides/Guides.h"
#include "Common/FLIDMaker.h"
#include "Common/PubAI.h"
#include "Common/Reputation.h"
#include "Common/Costume.h"
#include "Server/SpaceObjInfo.h"

#include <algorithm>
#include <list>
#include <vector>

class CContentGuide;
struct CGuideDesc;
class CGuideDescBase;
struct NpcShipArch;
struct CContentPlayerState;
class CContentNpcShip;

// After this many lines that call the player back, the mission fails (GUIDE_NOT_FOLLOWED).
constexpr int NPC_COMM_LINE_LIMIT = 5;

// The ship does not expire.
constexpr float NO_LONGEVITY = -1.0f;

// What created the ship.
enum NpcCreationKind : unsigned int
{
    NPC_CREATION_MISSION = 0,         // by a mission script
    NPC_CREATION_RANDOM_MISSION = 1,   // by a random mission
    NPC_CREATION_ENCOUNTER = 2        // by an encounter
};

struct ContentNpcShipParams : public ContentShipParams
{
    bool ExcludeFromShipCount = false;
    unsigned int Loadout = 0;
    std::vector<pub::SpaceObj::CargoDesc> Cargo;
    Matrix Orientation;
    Vector Position;
    int StateGraph = -1;                                 // -1 stands for "NOTHING"
    // Only the first AccessoryCount accessories are set.
    Costume CommCostume;
    VoiceProfileID Voice = NO_VOICE_ID;
    // Holds a reference.
    GuideDescHandle GuideDesc;
    IDString Pilot;
    float Longevity = NO_LONGEVITY;
    float InitialLifeTime = 24.0f;
    int DockIndex = -1;                                // the dock of Base where the ship starts
    // When set, the guide starts only if this object is a jump gate, an airlock gate or a jump
    // hole.
    WorldObjectID GuideTargetID = NO_OBJECT_ID;
    std::list<unsigned int> LabelIDs;
    pub::AI::Personality PilotPersonality;
    NpcCreationKind CreationType = NPC_CREATION_ENCOUNTER;
    int Level = 0;

    ContentNpcShipParams();
    ContentNpcShipParams(const ContentNpcShipParams& other) = default;
    ContentNpcShipParams& operator=(const ContentNpcShipParams&) = delete;
    ~ContentNpcShipParams();
};

// arch can be null. pilot replaces the pilot of the archetype, job its JobBlock; both can be
// null.
void __cdecl ApplyNpcShipArch(ContentNpcShipParams* params, const NpcShipArch* arch,
                              IDString* pilot, const IDString* job);
// False for an unknown archetype.
bool __cdecl ApplyNpcShipArchByID(ContentNpcShipParams* params, unsigned int npcArchID,
                                  IDString* pilot, const IDString* job);
// Sets a costume and a voice of the faction. False for an unknown faction.
bool __cdecl ApplyNpcShipFaction(ReputationGroupID factionID, CostumeGender gender, ContentNpcShipParams* params);

class CContentNpcShip : public CContentShipBase, public pub::AI::CContentCallback
{
public:
    explicit CContentNpcShip(const ContentNpcShipParams* params);
    ~CContentNpcShip() override;

    bool IsNpcShip() const override;
    virtual pub::AI::Personality* GetPersonality();
    // Returns the number of archetypes written to out.
    virtual int GetScanForCargo(GameArchetypeID* out, int maxCount);

    void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    void TetherObjectEvent(WorldObjectID objectID1, WorldObjectID objectID2, TetherStatusType status,
                             const Vector& position) override;
    void LeadObjectEvent(WorldObjectID objectID1, WorldObjectID objectID2, LeadProgressType progress,
                           float value, const Vector& position) override;
    void ShipInSightsEvent(WorldObjectID objectID) override;
    bool RequestFleeDestination(WorldObjectID objectID, FleeReason reason, FleeDestinationType& outType,
                                  Vector& outPosition, WorldObjectID& outParam,
                                  float& outFloat) override;
    void ScanStateChange(bool scanning) override;
    void CombatStateNotification(CSNType type, WorldObjectID objectID, WorldObjectID targetID) override;
    void CombatDriftEvent() override;
    CreationType GetCreationType() const override;

    bool IsSpacePopShip() const;
    // Where the ship flees to: a position, an object, or the dock of an object.
    void SetFleePosition(const Vector& position, float distance);
    void SetFleeObject(WorldObjectID objectID, float distance, bool dock);
    void SetLastHailPlayer(CContentPlayerState* player);
    // The guide chooses where the ship flees to.
    void ClearFlee();
    // A muted ship has no tether events. Lead events reach the controller without a voice line.
    void SetCommMuted(bool value);
    bool IsCommMuted() const;
    // A line that calls the player back has been played.
    void OnCommLineDone();
    // With newSystem null the ship leaves all systems. position and orientation can be null.
    void Relocate(CSystemInfo* newSystem, const Vector* position, const Matrix* orientation);
    void SetGuideFromDesc(const CGuideDescBase* desc, bool start);
    // With newGuide null the old guide is cancelled.
    void SetGuide(CContentGuide* newGuide, bool start, bool reset);
    // The guide is removed when it is done.
    void ForwardToGuide(pub::Controller::Message msgID, const void* parms);
    // 0 without a guide.
    GuideType GetGuideType() const;
    CContentGuide* GetGuide() const;
    bool HasLabel(unsigned int labelID) const
    {
        return std::find(m_LabelIDs.begin(), m_LabelIDs.end(), labelID) != m_LabelIDs.end();
    }

    const std::list<unsigned int>& GetLabelIDs() const { return m_LabelIDs; }
    void AddLabelID(unsigned int labelID) { m_LabelIDs.push_back(labelID); }
    CContentPlayerState* GetLastHailPlayer() const { return m_LastHailPlayer; }
    double GetLastHailTime() const { return m_LastHailTime; }
    NpcCreationKind GetCreationKind() const { return m_CreationKind; }
    void SetCommLinesLeft(int value) { m_CommLinesLeft = value; }
    const IDString& GetPilotID() const { return m_PilotID; }
    bool IsExcludedFromShipCount() const { return m_ExcludeFromShipCount; }
    void SetEncounterParamsID(unsigned int id) { m_EncounterParamsID.ID = id; }

private:
    // Draws the line for the progress of a lead directive and starts what follows it. 0 for no
    // line.
    VoiceLineID StartLeadLine(WorldObjectID objectID, LeadProgressType progress, float value,
                              const Vector& position);
    // Asks the guide where to flee to. When it knows a place, the ship also gets a goto directive
    // to it.
    bool RequestGuideFleeDestination(FleeDestinationType& outType, Vector& outPosition,
                                     WorldObjectID& outParam, float& outFloat);

    ContentGuideHandle m_Guide;
    std::list<unsigned int> m_LabelIDs;
    // Who chooses where the ship flees to.
    enum FleeState
    {
        FLEE_STATE_GUIDE = 0,
        FLEE_STATE_POSITION = 1,
        FLEE_STATE_OBJECT = 2,
        FLEE_STATE_DOCK = 3
    };
    FleeState m_FleeState = FLEE_STATE_GUIDE;
    float m_FleeDistance = 0.0f;
    Vector m_FleePosition;
    WorldObjectID m_FleeObjectID = NO_OBJECT_ID;
    // The player who hailed the ship last, and when.
    CContentPlayerState* m_LastHailPlayer = nullptr;
    double m_LastHailTime = -1.0;
    bool m_CommMuted = false;
    NpcCreationKind m_CreationKind;
    // 0 sends GUIDE_NOT_FOLLOWED.
    int m_CommLinesLeft = NPC_COMM_LINE_LIMIT;
public:
    // Seconds. LifeTime returns to this value while a player is near or the ship flies in a
    // formation. -1 for a ship that does not expire.
    float Longevity;
private:
public:
    // Seconds left. The ship is destroyed when it falls below 0.
    float LifeTime;
private:
    // Empty; the pilot of the archetype is used.
    IDString m_PilotID;
    pub::AI::Personality m_Personality;
    // The ship does not count for the density of its zone.
    bool m_ExcludeFromShipCount;
    // The encounter that created the ship.
    IDString m_EncounterParamsID;
};
