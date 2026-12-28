// Random encounters of missions ([RandomEncounter] and [MsnRandEnc]). Each has an object with its
// parameters and a populator, which reads the section and decides when the encounter starts. TL
// is the attack in a trade lane (TL_Attack), SP the attack in open space (SP_Attack).
//
// Retail: Content.dll.

#pragma once

#include "Bases/BaseDB.h"
#include "RandomMissions/RandomMissionLoot.h"
#include "Core/ContentRef.h"
#include "Missions/ObjListDirective.h"
#include "Common/FLIDMaker.h"
#include "Server/Controller.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <cstdlib>
#include <list>
#include <map>
#include <utility>
#include <vector>

class INIReader;
struct CContentPlayerState;
struct Formation;
struct CSystemInfo;
struct SystemZone;

// formation_position
struct RandEncPosition
{
    Vector Position;
    float Weight;
};

// One of the ship classes a ship can have.
struct RandEncShipChoice
{
    std::vector<unsigned int> ShipClasses;
    float Weight = 0.0f;
};

// A formation line.
struct RandEncFormation
{
    Formation* FormationArch = nullptr;
    IDString Nickname{};
    // The weight as it is in the file, for Dump.
    float ParsedWeight = 0.0f;
    int MinCount = 0;                       // number of ships
    int MaxCount = 0;
    int Count = 0;
    std::list<RandEncShipChoice> ShipChoices;
    float Weight = 0.0f;
};

// The codes of CreateRandEncParamsByType.
enum RandEncParamsType
{
    RAND_ENC_PARAMS_SP = 2,
    RAND_ENC_PARAMS_TL = 3
};

class CRandEncParams : public CContentRefObject
{
public:
    CRandEncParams();
    ~CRandEncParams() override;

    virtual RandEncParamsType GetType() const = 0;
    // Creates the ships around TargetObjectID. With forced a lane attack also uses the spawn
    // point of the base class.
    virtual void Spawn(bool forced);
    // Writes the values as ini lines.
    virtual void Dump(FILE* file) = 0;

    // Creates a formation at placement, in the system of the player.
    // With count -1 the number of ships is drawn. Without choices each ship draws its class, else
    // ship i has the classes of element i. Without names the ships are numbered, else each ship
    // removes the first name from the list. directives go to the first ship only. False when the
    // player has no system, or a ship has no archetype.
    bool SpawnFormation(Transform const& placement, int count,
                        MissionDirectiveList const& directives,
                        std::list<RandEncShipChoice> const* choices,
                        std::list<FixedString<0x30>>* names, int priority, WorldObjectID dockTarget);

    // Null until the encounter is armed.
    CSystemInfo* System = nullptr;
    ContentControllerID ControllerID = NO_CONTROLLER_ID;
    CContentPlayerState* Player = nullptr;
    ReputationGroupID AttackerRep = NO_AFFILIATION;
    IDString PilotID{};
    std::list<unsigned int> Labels;
    std::list<RandEncPosition> Positions;
    int ShipsSpawned = 0;                   // also counts ships that could not be created
    int FormationsToSpawn = 0;              // 0 after Spawn
    int NumFormsMin = 0;                    // 0 without num_forms
    int NumFormsMax = 0;                    // 0 without num_forms
    std::list<RandEncFormation> Formations;
    FixedString<0x30> TargetShipName{};
    // The object that the formations fly to.
    WorldObjectID GotoTargetID = NO_OBJECT_ID;
    WorldObjectID TargetObjectID = NO_OBJECT_ID;
    // arrival_obj: the ships leave this dock.
    WorldObjectID DockTarget = NO_OBJECT_ID;
    float SpawnAngle = HALF_PI_FLOAT;          // radians, as seen from the target
    float SpawnDistance = 2500.0f;          // meters from the target
    // Free space needed around the spawn point, in meters. 0 or less needs none.
    int EmptyPosRadius = 7;
    int ShipNameCounter = 0;
};

class CRandEncTLParams : public CRandEncParams
{
public:
    CRandEncTLParams() = default;

    RandEncParamsType GetType() const override;
    // Drains the shields of the ring first.
    void Spawn(bool forced) override;
    void Dump(FILE* file) override;

    // The ships follow the path of the zone around the ring. A ship without an archetype is left
    // out. Always returns true.
    bool SpawnLaneFormation(Transform const& placement, int count,
                            MissionDirectiveList const& directives,
                            std::list<RandEncShipChoice> const* choices,
                            std::list<FixedString<0x30>>* names);

    // Percent at each trade lane entry. It grows by 15 each time there is no attack.
    int TlAttackChance = 20;
    int TlAttackChanceReadIn = 20;          // the start value
    // 1, or -1 when the player flies towards the first ring.
    int Direction = 1;
    WorldObjectID EntryRing = NO_OBJECT_ID;  // where the player entered the lane
    WorldObjectID ExitRing = NO_OBJECT_ID;  // where the player leaves the lane
    // The ring that is attacked. 0 until one is drawn.
    WorldObjectID TargetTradelane = NO_OBJECT_ID;
    // The smallest zone around the ring.
    SystemZone* TargetZone = nullptr;
};

enum RandEncActivation
{
    RAND_ENC_ACTIVATION_TIME_CUMULATIVE = 0,
    RAND_ENC_ACTIVATION_LOCATION = 1,
    RAND_ENC_ACTIVATION_TIME = 2
};

class CRandEncSPParams : public CRandEncParams
{
public:
    CRandEncSPParams() = default;

    RandEncParamsType GetType() const override;
    void Dump(FILE* file) override;

    RandEncActivation ActivationType = RAND_ENC_ACTIVATION_TIME_CUMULATIVE;
    Vector ActivationLocation = {0.0f, 0.0f, 0.0f};
    int ActivationRange = 6250000;          // meters, squared
    // High and low value, in seconds.
    float ActivationTime[2] = {300.0f, 180.0f};
    // Seconds until the attack, 0 until it is drawn.
    float CumulativeTime = 0.0f;
    SystemZone* TargetZone = nullptr;
};

class CRandEncPopulator : public CContentRefObject
{
public:
    // True when the encounter starts. SPACE_EXIT resets it.
    virtual bool Accept(CRandEncParams* params, pub::Controller::Message messageID,
                        void const* messageParms) = 0;
    virtual void Parse(INIReader* reader, CRandEncParams* params) = 0;
    virtual void Reset(CRandEncParams* params) = 0;
};

class CRandEncTLPopulator : public CRandEncPopulator
{
public:
    // SYSTEM_ENTER restores the start chance when the chance is 50 % or less.
    bool Accept(CRandEncParams* params, pub::Controller::Message messageID,
                void const* messageParms) override;
    void Parse(INIReader* reader, CRandEncParams* params) override;
    void Reset(CRandEncParams* params) override;

private:
    bool m_AttackArmed = false;
};

class CRandEncSPPopulator : public CRandEncPopulator
{
public:
    // Handles only HEARTBEAT, with the elapsed seconds as a float, and SPACE_EXIT.
    bool Accept(CRandEncParams* params, pub::Controller::Message messageID,
                void const* messageParms) override;
    void Parse(INIReader* reader, CRandEncParams* params) override;
    void Reset(CRandEncParams* params) override;

private:
    // In seconds.
    float m_ElapsedTime = 0.0f;
};

// Draws an element by its weight. The end when the list is empty or the weights add up to 0.
template <typename ElementType>
typename std::list<ElementType>::iterator RandEncPickWeighted(std::list<ElementType>* elements,
                                                           float ElementType::*weight)
{
    float sum = 0.0f;
    for (ElementType const& element : *elements)
        sum = sum + element.*weight;
    if (sum == 0.0f)
        return elements->end();
    double const scaled = (double)std::rand() * (double)(3.0517578125e-05f);
    float const pick = (float)((double)sum * scaled);
    sum = 0.0f;
    for (typename std::list<ElementType>::iterator it = elements->begin(); it != elements->end();
         ++it)
    {
        sum = sum + (*it).*weight;
        if (pick < sum || pick == sum)
            return it;
    }
    return elements->end();
}

// "TLParams" or "SPParams". False, with *out null, for another name.
bool __cdecl CreateRandEncParams(char const* name, CRandEncParams** out);
bool __cdecl CreateRandEncParamsByType(RandEncParamsType type, CRandEncParams** out);
// "TLPzr" or "SPPzr". False, with *out null, for another name.
bool __cdecl CreateRandEncPopulator(char const* name, CRandEncPopulator** out);
