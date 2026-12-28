// The offers of the random missions. The vignette offer has four components with the ship
// groups, solars, objectives and conversations of the mission; the runtime machine
// (RandomMissionMachine.h) spawns them.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentInternal.h"
#include "Core/ContentRef.h"
#include "Comms/Gcs.h"
#include "Missions/MissionObject.h"
#include "NPCs/NpcNames.h"
#include "NPCs/NpcArchetypes.h"
#include "RandomMissionRuntime.h"
#include "Server/Pub.h"
#include "Common/FLIDMaker.h"
#include "X86Math/X86Math.h"

#include <list>
#include <map>
#include <memory>
#include <vector>

struct RmCriticalLoot;
struct RmKillableSolar;
struct CSystemInfo;
class CRandomMissionObject;
class CRmRuntimeMachine;

// Gives the values for the parameters of a text.
class IRmTextParamSource
{
public:
    // False when the source has no value for param.
    virtual bool GetTextParam(RmTextParam param, FmtStr* out) = 0;

protected:
    ~IRmTextParamSource() = default;
};

enum RmRecordFlags
{
    RM_RECORD_FLAG_INVINCIBLE = 0x1,   // only solars
    // The players must destroy it, or tractor it in.
    RM_RECORD_FLAG_TARGET = 0x2,
};

// The attitude towards the players; NO_ATTITUDE leaves it as it is.
constexpr float RM_ATTITUDE_FRIENDLY = 0.9f;
constexpr float RM_ATTITUDE_HOSTILE = -0.9f;

// Which offer the runtime machine runs. All three are vignette machines.
enum RmMachineType
{
    RM_MACHINE_DESTROY_SOLARS = 1,
    RM_MACHINE_ASSASSINATE_SHIP = 2,
    RM_MACHINE_ASSASSINATE_SOLAR = 3,
};

// What a runtime machine needs, and the texts of the offer.
class CRmOffer : public IRmTextParamSource, public CContentRefObject
{
public:
    explicit CRmOffer(RmMachineType machineType);
    CRmOffer(CRmOffer const&) = delete;
    CRmOffer& operator=(CRmOffer const&) = delete;
    ~CRmOffer() override;

    bool GetTextParam(RmTextParam param, FmtStr* out) override;

    // The mission that runs the offer.
    CRandomMissionObject* Mission = nullptr;
    // No machine runs an offer with another value.
    RmMachineType MachineType;
    CSystemInfo* MissionSystem = nullptr;
    // The costume of the mission commander, from [FactionProps].
    int McCostume = 0;
    VoiceProfileID VoiceID = NO_VOICE_ID;
    UniverseBaseID OfferBase = NO_BASE_ID;
    ReputationGroupID OfferGroup = NO_AFFILIATION;
    ReputationGroupID HostileGroup = NO_AFFILIATION;
    float Difficulty = 0.0f;                    // difficulty number shown to the player
    int Reward = 0;
    float RepHit = 0.0f;
    float RepReward = 0.0f;
    FmtStr Text;
    RmMissionType Type = RM_MISSION_TYPE_ASSASSINATE_SOLAR;
    CRmParamText RewardText;
    CRmParamText FailureText;
};

// Objectives by RmObjectiveKey.
class CRmObjectiveMap
{
public:
    CRmObjectiveMap();
    ~CRmObjectiveMap();

    std::map<int, std::unique_ptr<CRmObjective>> Objectives;
};

// The comm sequences of VignetteParams.ini as conversations: one conversation per sequence, one
// line per speaker and text. The component sends a copy to the runtime machine, which hands it
// to the conversation manager.

class CRmLine : public CGcsPlayerListLine
{
public:
    CRmLine();
    // False until the line is prepared.
    bool CanPlay() const override;
    CGcsCloneableLine* Clone() override;

    void SetText(char const* value) { Text = value; }

    RmCommTarget SpeakerKind;
    RmCommTarget TargetKind;
    FixedString<0x40> Text;
    bool Prepared;
};

class CRmConversationBase : public CGcsConversation
{
public:
    CRmConversationBase() = default;
    // Copies the lines too.
    CRmConversationBase(CRmConversationBase const& other);
    virtual CRmConversationBase* Clone() = 0;
};

class CRmConversation : public CRmConversationBase
{
public:
    CRmConversation() = default;
    bool IsValid() const override;
    CRmConversationBase* Clone() override;
    virtual void SetTrigger(RmCommTrigger trigger);
    virtual RmCommTrigger GetTrigger() const;
    virtual void MarkReady();
    virtual float GetDelay() const;
    virtual void SetDelay(float delay);

private:
    bool m_Ready = false;
    float m_Delay = 0.0f;                         // seconds
    RmCommTrigger m_Trigger = RM_COMM_NONE;
};

// A part of an offer with its conversations and objectives.
struct CContentPlayerState;

class CRmOfferComponent : public CMessageHandler
{
public:
    CRmOfferComponent();
    CRmOfferComponent(CRmOfferComponent const&) = delete;
    CRmOfferComponent& operator=(CRmOfferComponent const&) = delete;
    ~CRmOfferComponent() override;

    void ReceiveMessage(CStateMachineMessage* msg) override;

    // Sends a copy of every conversation of this trigger, after its delay.
    virtual void SendConversations(RmCommTrigger trigger, CRmRuntimeMachine* machine,
                                   CContentPlayerState const* player);
    // Sets the speaker, the listeners and the voice of each line.
    virtual void PrepareConversation(CRmConversation* conversation, CRmRuntimeMachine* machine,
                                     CContentPlayerState const* player);
    virtual bool ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                             CContentPlayerState const* player);


    bool Active = false;
    // Only the General component of the vignette offer has conversations.
    std::list<CRmConversation> Conversations;
    CRmObjectiveMap Objectives;
};

// When a ship group spawns.
enum RmSpawnTriggerMode : int
{
    // The first group at once, a later one when the ships before it are dead.
    RM_SPAWN_DEFAULT = 0,
    RM_SPAWN_PHASE_DELAY = 1,    // that many seconds after the phase starts
    RM_SPAWN_WAVE_DELAY = 2,     // that many seconds after the group before it
    RM_SPAWN_SHIPS_LEFT = 3,     // when that many ships of the groups before it are left
};

// What ends the target battle.
enum RmEndTriggerMode
{
    RM_END_NONE = 0,
    RM_END_TIMER = 1,           // EndTriggerParam in seconds
    RM_END_SHIP_COUNT = 2,       // ships left
    RM_END_SHIP_HEALTH = 3,      // health in percent
};

enum RmLootKind
{
    RM_LOOT_NONE = 0,
    RM_LOOT_BONUS = 1,
    RM_LOOT_CRITICAL = 2,
};

// The first ship of a block with a target ship is the big ship.
enum RmShipKind : int
{
    RM_SHIP_KIND_NONE = 0,
    RM_SHIP_KIND_DEFENSIVE = 1,
    RM_SHIP_KIND_BIG = 2,
};

struct RmLootSpawn : public MissionLoot
{
    RmLootKind Kind = RM_LOOT_NONE;
    RmCriticalLootMode CriticalLootMode = RM_CRITICAL_LOOT_NONE;
    RmCriticalLoot const* CriticalLoot = nullptr;
};

class CRmShipSpawn : public CMissionShip
{
public:
    CRmShipSpawn();
    ~CRmShipSpawn() override;

    MsnNpc Npc;
    // The name of an assassination target, else null. The name stays reserved while a ship
    // carries it.
    NpcNameParams* TargetName = nullptr;
    int TargetFlags = RM_RECORD_FLAG_TARGET;       // 0 for a ship that need not be killed
    RmShipKind ShipKind = RM_SHIP_KIND_DEFENSIVE;
    std::vector<RmLootSpawn> Loot;
};

struct RmShipGroup
{
    RmShipGroup();

    bool Required = true;                       // must spawn before the mission can succeed
    bool Spawned = false;
    bool ClearPriorTargets = false;             // the targets before it need not be killed any more
    RmSpawnTriggerMode SpawnTriggerMode = RM_SPAWN_DEFAULT;
    int SpawnTriggerParam = -1;                 // seconds or number of ships
    CSystemInfo* System = nullptr;
    Matrix Orientation;
    Vector Position;                            // the objective position
    float Attitude = NO_ATTITUDE;          // towards the players
    FixedString<0x30> Name;                         // nickname of a solar the ships launch from
    WorldObjectID ArrivalObjID = NO_OBJECT_ID;  // dock when Name is empty
    int ArrivalDockIndex = -1;
    IDString Formation;
    std::vector<CRmShipSpawn> Ships;
    unsigned int Serial;
};

struct RmSolarSpawn : public MissionSolar
{
    RmSolarSpawn() = default;

    // Towards the players.
    float Attitude = NO_ATTITUDE;
    RmKillableSolar const* Arch = nullptr;
    RmSolarType SolarType = RM_SOLAR_NONE;
    StarSystemID DestSys = NO_SYSTEM_ID;
    // RM_RECORD_FLAG_TARGET for a solar that the players must destroy, else 0.
    int ModeFlag = RM_RECORD_FLAG_INVINCIBLE;
    // The largest loss for an invincible solar, as a fraction.
    float MaxHPLoss = 0.0f;
    bool PlayerCanDamage = false;
    int Hitpoints = -1;
    std::vector<RmLootSpawn> Loot;
};

// The hostile and friendly ship groups of the main battle.
class CRmShipComponent : public CRmOfferComponent
{
public:
    CRmShipComponent() = default;
    ~CRmShipComponent() override;

    // Finds the listeners in range of the player's ship; the machine resolves the others.
    bool ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                     CContentPlayerState const* player) override;

    std::vector<RmShipGroup> Groups;
    // The objective position.
    Vector Position = {};
};

// The target ships and the groups that fight with them before the main battle.
class CRmTargetShipComponent : public CRmShipComponent
{
public:
    CRmTargetShipComponent() = default;
    ~CRmTargetShipComponent() override;

    RmEndTriggerMode EndTriggerMode = RM_END_NONE;
    int EndTriggerParam = -1;                   // seconds, number of ships or health in percent
};

// The solars of the main battle.
class CRmSolarComponent : public CRmOfferComponent
{
public:
    CRmSolarComponent() = default;
    ~CRmSolarComponent() override;

    // As CRmShipComponent::ResolveLine, but the listeners in range include the limit, and
    // without a player the machine resolves the listeners.
    bool ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                     CContentPlayerState const* player) override;

    Vector Position = {};
    std::list<RmSolarSpawn> Solars;
};

// The offer of a vignette mission.
class CRmVignetteOffer : public CRmOffer
{
public:
    explicit CRmVignetteOffer(RmMachineType machineType);
    // Gives the target's name back.
    ~CRmVignetteOffer() override;

    bool GetTextParam(RmTextParam param, FmtStr* out) override;

    // The conversations of the path and the objectives that belong to no target.
    CRmOfferComponent General;
    CRmTargetShipComponent TargetShips;
    CRmSolarComponent Solars;
    CRmShipComponent Ships;
    NpcNameParams TargetName;                  // of the assassination target

private:
    // Gives the name back to the faction unless a ship carries it.
    void ReleaseTargetName();
    // Adds the critical loot to *outCount. *outLoot is the last one found. Stops at a ship or a
    // solar when more than one was found.
    void CountCriticalLoot(std::vector<RmShipGroup> const& groups,
                           RmCriticalLoot const** outLoot, int* outCount) const;
    void CountSolarCriticalLoot(RmCriticalLoot const** outLoot, int* outCount) const;

    // The values of GetTextParam. False when the offer has none.
    bool AppendBigSolar(FmtStr* out) const;
    bool AppendOtherSolar(FmtStr* out) const;
    bool AppendCriticalLoot(FmtStr* out) const;
    void AppendTargetFullName(FmtStr* out) const;
    void AppendTargetZone(FmtStr* out) const;
};
