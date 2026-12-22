// The random encounters of the missions: TL_Attack attacks the player in a trade lane, SP_Attack
// in open space.
//
// Retail: Content.dll.

#include "RandomEncounters.h"

#include "NPCs/Cargo.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/StaticIDs.h"
#include "SpaceSupport/DockQueues.h"
#include "EncounterParameters.h"
#include "Formations.h"
#include "Guides/Guides.h"
#include "Missions/MissionObject.h"
#include "NPCs/NpcNames.h"
#include "NPCs/ContentNpcShip.h"
#include "NPCs/NpcArchetypes.h"
#include "PatrolPath.h"
#include "Core/ContentRef.h"
#include "Core/RandomIndex.h"
#include "Missions/MissionCnd.h"
#include "Missions/MissionObjList.h"
#include "Missions/ObjListDirective.h"
#include "RandomMissions/RandomMissionDB.h"
#include "SpaceSupport/SpawnPlacement.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/WeightedVector.h"
#include "Decomp/MsvcrtCompat.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string.h>

// Helpers local to this file.
namespace
{
    // Half a turn: the formation faces its target.
    double const RAND_ENC_TURN_ANGLE = PI_FLOAT;

    // Percent.
    constexpr int TL_ATTACK_CHANCE_RESET_LIMIT = 50;
    // Percent. The chance grows with each trade lane entry without an attack.
    constexpr int TL_ATTACK_ROLL_RANGE = 101;
    constexpr int TL_ATTACK_CHANCE_STEP = 15;
    // 10 km, squared.
    constexpr int TL_ATTACK_TRIGGER_DISTANCE_SQUARED = 100000000;
    // Seconds.
    constexpr float TL_ATTACK_LEADER_DELAY = 25.0f;
    // Meters.
    constexpr float GOTO_TARGET_RANGE = 200.0f;
    // Without num_forms.
    constexpr int DEFAULT_FORMATIONS_MIN = 1;
    constexpr int DEFAULT_FORMATIONS_MAX = 3;
    // Default spawn points lie less than this many meters above their target.
    constexpr int DEFAULT_SPAWN_HEIGHT_RANGE = 201;

    // Formations that an error line has named, by id.
    std::set<unsigned int> s_ReportedFormations;
    // Zones without a usable path that an error line has named, by id. 0 stands for no zone.
    std::set<unsigned int> s_ReportedLaneZones;

    // False for a formation that formations.ini does not define.
    bool HasFormationLayout(RandEncFormation const& formation)
    {
        if (formation.FormationArch != nullptr)
            return true;
        if (s_ReportedFormations.insert(formation.Nickname.ID).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: Random encounter formation 0x%08x does not exist; the "
                    "formation is not spawned\n",
                    __FILE__, __LINE__, formation.Nickname.ID);
        }
        return false;
    }

    template <typename ElementType>
    typename std::list<ElementType>::iterator PickWeighted(std::list<ElementType>* elements,
                                                        float ElementType::*weight)
    {
        return RandEncPickWeighted(elements, weight);
    }
} // namespace

// Retail: 0x06efb550
CRandEncParams::CRandEncParams()
{
    PilotID.Clear();
}

// Retail: 0x06efb710
CRandEncParams::~CRandEncParams()
{
}

// All formations start at the same point. A position is drawn for each, but it has no effect.
// Retail: 0x06efc2d0
void CRandEncParams::Spawn(bool forced)
{
    (void)forced;
    ShipNameCounter = 0;
    ShipsSpawned = 0;
    Vector targetPosition;
    Matrix targetRotation;
    pub::SpaceObj::GetLocation(TargetObjectID, targetPosition, targetRotation);
    std::list<RandEncPosition> freePositions(Positions);

    float const turnCos = (float)std::cos(RAND_ENC_TURN_ANGLE);
    float const turnSin = (float)std::sin(RAND_ENC_TURN_ANGLE);
    Matrix turn;
    turn.e[0][0] = turnCos;
    turn.e[0][1] = 0.0f;
    turn.e[0][2] = turnSin;
    turn.e[1][0] = 0.0f;
    turn.e[1][1] = 1.0f;
    turn.e[1][2] = 0.0f;
    turn.e[2][0] = -turnSin;
    turn.e[2][1] = 0.0f;
    turn.e[2][2] = turnCos;

    MissionDirectiveList leaderDirectives;
    RefHandle<CObjListDirective> leader;
    CreateObjListDirective(OBJLIST_GOTO_SHIP, &leader.Pointer);
    CObjListGotoShip* const objListGotoShip = static_cast<CObjListGotoShip*>(leader.Pointer);
    objListGotoShip->SetTarget(&GotoTargetID, GOTO_TARGET_RANGE, -1.0f);
    objListGotoShip->Op.GotoCruise = 0;
    objListGotoShip->Op.FlyThrough = 1;
    leaderDirectives.Items.push_back(leader.Pointer);
    leader->AddRef();

    for (int index = 0; index < FormationsToSpawn; ++index)
    {
        std::list<RandEncPosition>::iterator const picked =
            PickWeighted(&freePositions, &RandEncPosition::Weight);

        Transform target;
        target.rotation = targetRotation;
        target.translation = targetPosition;
        Transform around;
        SetMatrixIdentity(&around.rotation);
        around.translation = {0.0f, 0.0f, 0.0f};
        PlaceFacingAnchor(&target, &SpawnAngle, &SpawnDistance, &around);

        CSystemInfo* const spawnSystem = Player->GetSystemRecord();
        if (spawnSystem != nullptr && EmptyPosRadius > 0)
        {
            unsigned int const systemID = spawnSystem->GetSystemID();
            float const radius = (float)EmptyPosRadius;
            Vector point = around.translation;
            bool empty = true;
            pub::SpaceObj::IsPosEmpty(systemID, point, radius, empty);
            if (!empty)
            {
                Transform aroundTransform = around;
                pub::SpaceObj::PosSelectionType const selection =
                    pub::SpaceObj::POS_SEL_3D_VOLUME;
                pub::SpaceObj::GetEmptyPos(systemID, aroundTransform, radius, radius, selection,
                                           point);
                around.translation = point;
            }
        }

        Transform placement = around;
        if (picked != freePositions.end())
            freePositions.erase(picked);
        placement.rotation = MultiplyMatrices(turn, target.rotation);
        SpawnFormation(&placement, -1, &leaderDirectives.Items, nullptr, nullptr, 0, DockTarget);
    }
    FormationsToSpawn = 0;
    if (leader.Pointer != nullptr)
    {
        leader.Pointer->Release();
        leader.Pointer = nullptr;
    }
}

// A ship class with exactly the chosen classes is tried first, then the classes themselves. False
// when a ship has no archetype.
// Retail: 0x06efba30
bool CRandEncParams::SpawnFormation(Transform const* placement, int count,
                                    std::list<CObjListDirective*> const* directives,
                                    std::list<RandEncShipChoice> const* choices,
                                    std::list<FixedString<0x30>>* names, int priority,
                                    unsigned int formationDockTarget)
{
    CSystemInfo* const spawnSystem = Player->GetSystemRecord();
    if (spawnSystem == nullptr)
        return false;
    std::list<RandEncFormation>::iterator const picked =
        PickWeighted(&Formations, &RandEncFormation::Weight);
    if (picked == Formations.end())
        return false;
    RandEncFormation& formation = *picked;
    if (!HasFormationLayout(formation))
        return false;
    if (count == -1)
    {
        int const range = formation.MaxCount - formation.MinCount + 1;
        formation.Count = RandomIndex(range) + formation.MinCount;
    }
    else
    {
        formation.Count = count;
    }

    std::list<CContentNpcShipParams> blocks;
    ShipsSpawned += formation.Count;
    bool const noDockTarget = !IsSetID(formationDockTarget);
    for (int index = 0; index < formation.Count; ++index)
    {
        CContentNpcShipParams params;
        NpcNameParams unusedName;
        if (names == nullptr)
        {
            char nickname[0x60];
            std::sprintf(nickname, "rand_enc_ship_%d", ShipNameCounter);
            ++ShipNameCounter;
            params.Nickname = nickname;
        }
        else
        {
            params.Nickname = names->front().Data;
            names->pop_front();
        }
        params.ControllerID = ControllerID;
        params.Orientation = placement->rotation;
        params.Position = placement->translation;
        params.Longevity = noDockTarget ? 24.0f : NO_LONGEVITY;
        params.Priority = priority;
        for (unsigned int labelID : Labels)
            params.LabelIDs.push_back(labelID);

        EncounterShip memberLine;
        if (choices == nullptr)
        {
            std::list<RandEncShipChoice>::iterator const choice =
                PickWeighted(&formation.ShipChoices, &RandEncShipChoice::Weight);
            if (choice != formation.ShipChoices.end())
                memberLine.ShipClasses = choice->ShipClasses;
        }
        else
        {
            std::list<RandEncShipChoice>::const_iterator choice = choices->begin();
            for (int step = 0; step < index; ++step)
                ++choice;
            memberLine.ShipClasses = choice->ShipClasses;
        }
        IDString classID;
        classID.Clear();
        FindShipClassByMembers(&classID.ID, memberLine.ShipClasses);
        EncounterShip classLine;
        if (std::find(classLine.ShipClasses.begin(), classLine.ShipClasses.end(), classID.ID) ==
            classLine.ShipClasses.end())
            classLine.ShipClasses.insert(classLine.ShipClasses.end(), classID.ID);

        NpcShipArch* arch = PickFactionShipLineArch((unsigned int)AttackerRep,
                                                     &classLine, -1);
        if (arch == nullptr)
            arch = PickFactionShipLineArch((unsigned int)AttackerRep, &memberLine, -1);
        if (arch == nullptr)
            return false;

        {
            NpcNameParams name;
            PickNpcNameGender((unsigned int)AttackerRep, &name);
            NpcNameRequest request;
            if (BuildNpcName((unsigned int)AttackerRep, &request, &name, true))
            {
                ApplyNpcShipFaction((unsigned int)AttackerRep, name.Gender,
                                    &params);
                ApplyNpcShipArch(&params, arch, nullptr, nullptr);
                if (params.ReputationHandle != nullptr)
                    params.ReputationHandle->Release();
                params.ReputationHandle = nullptr;
                CreateNpcNameReputation(&name, &params.ReputationHandle);
            }
            params.Level = arch->Level;
        }

        if (index == 0)
        {
            for (CObjListDirective* directive : *directives)
            {
                params.Directives.Items.push_back(directive);
                directive->AddRef();
            }
        }
        blocks.push_back(params);
    }

    PlaceFormationBlocks(&blocks, formation.FormationArch, placement);
    spawnSystem->CreateNpcShips(&blocks, formationDockTarget, nullptr);
    return true;
}

// Retail: 0x06efb830
bool __cdecl CreateRandEncParams(char const* name, CRandEncParams** out)
{
    CRandEncParams* created = nullptr;
    if (_stricmp(name, "TLParams") == 0)
        created = new CRandEncTLParams();
    else if (_stricmp(name, "SPParams") == 0)
        created = new CRandEncSPParams();
    *out = created;
    return created != nullptr;
}

// Retail: 0x06efb8e0
bool __cdecl CreateRandEncParamsByType(RandEncParamsType type, CRandEncParams** out)
{
    *out = nullptr;
    if (type == RAND_ENC_PARAMS_SP)
        *out = new CRandEncSPParams();
    else if (type == RAND_ENC_PARAMS_TL)
        *out = new CRandEncTLParams();
    return *out != nullptr;
}

// Retail: 0x06efb980
bool __cdecl CreateRandEncPopulator(char const* name, CRandEncPopulator** out)
{
    CRandEncPopulator* created = nullptr;
    if (_stricmp(name, "TLPzr") == 0)
        created = new CRandEncTLPopulator();
    else if (_stricmp(name, "SPPzr") == 0)
        created = new CRandEncSPPopulator();
    *out = created;
    return created != nullptr;
}

// Helpers local to this file.
namespace
{
    // nameAsNumber writes the id of the formation instead of its text.
    void DumpRandEncFormations(FILE* file, CRandEncParams* params, char const* header,
                               bool nameAsNumber)
    {
        for (RandEncFormation const& formation : params->Formations)
        {
            if (nameAsNumber)
                std::fprintf(file, header, formation.Nickname.ID, (double)formation.ParsedWeight,
                             formation.MinCount, formation.MaxCount);
            else
                std::fprintf(file, header, formation.Nickname.GetString(),
                             (double)formation.ParsedWeight, formation.MinCount, formation.MaxCount);
            for (RandEncShipChoice const& choice : formation.ShipChoices)
            {
                IDString classID;
                classID.Clear();
                FindShipClassByMembers(&classID.ID, choice.ShipClasses);
                std::fprintf(file, ", %u, %f", classID.ID, (double)choice.Weight);
            }
            std::fprintf(file, "\n");
        }
    }

    double const RAND_ENC_LANE_TURN_ANGLE = PI_FLOAT;

    // Retail: 0x06f24370
    double GetObjectDistanceSqTo(unsigned int const* objectID, Vector point)
    {
        Vector position;
        Matrix orientation;
        if (pub::SpaceObj::GetLocation(*objectID, position, orientation) != 0)
            return -1.0;
        double const dx = (double)position.x - (double)point.x;
        double const dy = (double)position.y - (double)point.y;
        double const dz = (double)position.z - (double)point.z;
        return (dz * dz + dy * dy) + dx * dx;
    }

    // In the coordinates of the target.
    void PushDefaultSpawnPoint(CRandEncParams* params, float x, float z, float weight)
    {
        int const y = RandomIndex(DEFAULT_SPAWN_HEIGHT_RANGE);
        RandEncPosition point;
        point.Position = {x, (float)(long long)(unsigned int)y, z};
        point.Weight = weight;
        params->Positions.push_back(point);
    }

    void TrimTravelledRings(CRandEncTLParams* lane, std::vector<TradeLaneRing>* rings)
    {
        std::vector<TradeLaneRing>::iterator exit = rings->begin();
        while (exit != rings->end() && exit->ObjectID != lane->ExitRing)
            ++exit;
        if (exit == rings->end())
            return;
        unsigned int next = 0;
        unsigned int prev = 0;
        pub::SpaceObj::GetTradelaneNextAndPrev(exit->ObjectID, next, prev);
        if (next == lane->EntryRing)
        {
            lane->Direction = -1;
            rings->erase(exit, rings->end());
            if (!rings->empty())
                rings->erase(rings->begin());
        }
        else
        {
            lane->Direction = 1;
            rings->erase(rings->begin(), exit);
            if (!rings->empty())
                rings->erase(rings->end() - 1);
        }
    }

    void PushLaneSpawnPoint(CRandEncTLParams* lane, float x, int zScale, float weight)
    {
        RandEncPosition point;
        point.Position = {x, 0.0f, (float)(lane->Direction * zScale)};
        point.Weight = weight;
        lane->Positions.push_back(point);
    }

    // The factions that are hostile to vibe.
    void CollectHostilePairs(std::list<std::pair<unsigned int, float>> const* populated,
                             int vibe, std::list<std::pair<unsigned int, float>>* allowed)
    {
        std::list<std::pair<unsigned int, float>> copy(*populated);
        allowed->clear();
        for (std::pair<unsigned int, float> const& faction : copy)
        {
            if ((GetVibeFeelingMask(faction.first, vibe) & FEELING_HOSTILE) != 0)
                allowed->push_back(faction);
        }
    }

    // Does not call rand for a single element.
    int RandomIndexUnlessSingle(int count)
    {
        int index = 0;
        if (count - 1 != 0)
            index = RandomIndex(count);
        return index;
    }

    // The factions of the zone that are in classFactions.
    void CollectPopulatedPairs(WeightedVector<unsigned int> const* population,
                               std::vector<unsigned int> const* classFactions,
                               std::list<std::pair<unsigned int, float>>* populated)
    {
        WeightedVector<unsigned int> const populationCopy(*population);
        for (std::pair<unsigned int, float> const& faction : populationCopy.Items)
        {
            if (std::find(classFactions->begin(), classFactions->end(), faction.first) !=
                classFactions->end())
                populated->push_back(faction);
        }
    }

    // Draws the attacker from allowed, which must not be empty, and removes the ship choices it
    // has no ships for.
    void PickAttacker(CRandEncParams* params, std::list<std::pair<unsigned int, float>>* allowed)
    {
        int const count = (int)allowed->size();
        int const index = RandomIndexUnlessSingle(count);
        std::list<std::pair<unsigned int, float>>::iterator picked = allowed->begin();
        for (unsigned int step = (unsigned int)index; step != 0; --step)
            ++picked;
        params->AttackerRep = (int)picked->first;

        for (RandEncFormation& formation : params->Formations)
        {
            std::list<RandEncShipChoice>::iterator choice = formation.ShipChoices.begin();
            while (choice != formation.ShipChoices.end())
            {
                if (FactionHasNpcClass((unsigned int)params->AttackerRep,
                                       &choice->ShipClasses))
                    ++choice;
                else
                    choice = formation.ShipChoices.erase(choice);
            }
        }
    }

    // Draws the number of formations unless it is known. Without num_forms it is 1 to 3.
    void RollFormationCount(CRandEncParams* params)
    {
        if (params->FormationsToSpawn != 0)
            return;
        if (params->NumFormsMin == 0)
            params->NumFormsMin = DEFAULT_FORMATIONS_MIN;
        if (params->NumFormsMax == 0)
            params->NumFormsMax = DEFAULT_FORMATIONS_MAX;
        int const maximum = params->NumFormsMax;
        int const minimum = params->NumFormsMin;
        params->FormationsToSpawn = RandomIndex(maximum - minimum + 1) + minimum;
    }

    // The attacker is a faction of the zone around the ring that is hostile to the player and has
    // ships for a formation. Without one the ring is dropped.
    bool PickLaneAttacker(CRandEncTLParams* lane)
    {
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(lane->TargetTradelane, position, orientation);
        lane->TargetZone = lane->System->FindSmallestZoneAt(&position);
        if (lane->TargetZone == nullptr)
            return false;
        WeightedVector<unsigned int> const* const population =
            lane->TargetZone->GetPopulationFactions();
        if (population == nullptr)
            return false;

        std::vector<unsigned int> classFactions;
        for (int index = 0; index < lane->FormationsToSpawn; ++index)
        {
            std::list<RandEncFormation>::iterator const formation =
                RandEncPickWeighted(&lane->Formations, &RandEncFormation::Weight);
            if (formation == lane->Formations.end())
                continue;
            for (RandEncShipChoice& choice : formation->ShipChoices)
            {
                std::vector<unsigned int> factions;
                GetNpcClassFactions(&choice.ShipClasses, &factions);
                for (unsigned int factionID : factions)
                {
                    if (std::find(classFactions.begin(), classFactions.end(), factionID) ==
                        classFactions.end())
                        classFactions.insert(classFactions.end(), factionID);
                }
            }
        }

        std::list<std::pair<unsigned int, float>> populated;
        std::list<std::pair<unsigned int, float>> allowed;
        CollectPopulatedPairs(population, &classFactions, &populated);

        int const vibe = lane->Player->GetReputation();
        CollectHostilePairs(&populated, vibe, &allowed);

        if (allowed.size() == 0)
        {
            lane->TargetTradelane = 0;
            return false;
        }
        PickAttacker(lane, &allowed);
        return true;
    }

    // The attacker is a faction of the zone that is hostile to the target and has ships for a
    // formation.
    bool PickSpaceAttacker(CRandEncSPParams* space, CContentPlayerState* player,
                           WeightedVector<unsigned int> const* population)
    {
        std::vector<unsigned int> classFactions;
        for (RandEncFormation& formation : space->Formations)
        {
            for (RandEncShipChoice& choice : formation.ShipChoices)
            {
                std::vector<unsigned int> factions;
                GetNpcClassFactions(&choice.ShipClasses, &factions);
                for (unsigned int factionID : factions)
                {
                    if (std::find(classFactions.begin(), classFactions.end(), factionID) ==
                        classFactions.end())
                        classFactions.insert(classFactions.end(), 1, factionID);
                }
            }
        }

        std::list<std::pair<unsigned int, float>> populated;
        std::list<std::pair<unsigned int, float>> allowed;
        CollectPopulatedPairs(population, &classFactions, &populated);

        if (player->GetShipObject()->SpaceObjID == space->GotoTargetID)
        {
            int const vibe = player->GetReputation();
            CollectHostilePairs(&populated, vibe, &allowed);
        }
        else
        {
            int vibe = 0;
            pub::SpaceObj::GetRep(space->GotoTargetID, vibe);
            CollectHostilePairs(&populated, vibe, &allowed);
        }

        if (allowed.size() == 0)
            return false;
        PickAttacker(space, &allowed);
        return true;
    }

    // Somewhere on the path, in a random direction.
    void PlanLanePatrol(std::vector<PatrolPathSegment> const* segments, PatrolPath* path,
                        SpawnPlan* plan)
    {
        int const segmentCount = (int)segments->size();
        PatrolPathSegment const& segment = (*segments)[RandomIndex(segmentCount)];
        plan->Kind = SPAWN_PLAN_NONE;
        plan->RingID = 0;
        plan->NextRingID = 0;
        plan->DockTarget = 0;
        plan->Path = path;

        plan->PathDirection = ((std::rand() * 2 / 32768) != 0) ? 1 : -1;
        if (plan->PathDirection == 1)
            plan->PathTargetPoint = segment.SecondPoint;
        else
            plan->PathTargetPoint = segment.FirstPoint;
    }

    // The guide of the leader is a patrol along the path. wanderZone must stay valid as long as
    // the guide.
    void GivePatrolGuide(CContentNpcShipParams* leader, SpawnPlan const* plan,
                         unsigned int* wanderZone)
    {
        CGuideDesc* const desc = new CGuideDesc(GUIDE_TYPE_PATROL_PATH, nullptr);
        if (leader->GuideDesc.Pointer != desc)
        {
            if (leader->GuideDesc.Pointer != nullptr)
            {
                leader->GuideDesc.Pointer->Release();
                leader->GuideDesc.Pointer = nullptr;
            }
            leader->GuideDesc.Pointer = desc;
            if (desc != nullptr)
                desc->AddRef();
        }
        static_cast<CGuideDesc*>(leader->GuideDesc.Pointer)->Plan = *plan;
        static_cast<CGuideDesc*>(leader->GuideDesc.Pointer)->WanderZone = wanderZone;
    }

    // The values after the name: weight, smallest and largest number of ships, then pairs of ship
    // class and weight. Unknown and empty classes are left out. For a lane attack a pair without
    // a weight is skipped too. classNumbers: the classes are ids, as Dump writes them.
    void ParseRandEncFormationValues(INIReader* reader, CRandEncParams* params,
                                     RandEncFormation* formation, bool laneRules, bool classNumbers)
    {
        formation->ParsedWeight = reader->GetValueFloat(1);
        formation->MinCount = reader->GetValueInt(2);
        formation->MaxCount = reader->GetValueInt(3);
        for (unsigned int index = 4; !reader->IsValueEmpty(index); index += 2)
        {
            unsigned int classID = 0;
            if (classNumbers)
            {
                classID = (unsigned int)reader->GetValueInt(index);
            }
            else if (laneRules)
            {
                classID = CreateID(reader->GetValueString(index));
            }
            else
            {
                FixedString<0x40> className;
                className = reader->GetValueString(index);
                classID = CreateID(className.Data);
            }
            std::vector<unsigned int>* const members = FindShipClass(&classID);
            if (members == nullptr || members->empty())
                continue;
            if (laneRules && reader->IsValueEmpty(index + 1))
                continue;
            RandEncShipChoice choice;
            choice.Weight = reader->GetValueFloat(index + 1);
            choice.ShipClasses = *members;
            formation->ShipChoices.push_back(choice);
        }
        RandEncFormation copy(*formation);
        copy.Weight = formation->ParsedWeight;
        params->Formations.push_back(copy);
    }

    // Without a maximum the number of formations is written.
    void DumpRandEncNumForms(FILE* file, CRandEncParams* params)
    {
        if (params->NumFormsMin == 0)
            return;
        if (params->NumFormsMax == 0)
            params->NumFormsMax = (int)params->Formations.size();
        std::fprintf(file, "num_forms = %d, %d\n", params->NumFormsMin, params->NumFormsMax);
    }
} // namespace

// Retail: 0x06f5e540
RandEncParamsType CRandEncTLParams::GetType()
{
    return RAND_ENC_PARAMS_TL;
}

// The attack starts with the shields of the ring. Each formation has its own spawn point around
// the ring, and its leader waits before it attacks.
// Retail: 0x06f83af0
void CRandEncTLParams::Spawn(bool forced)
{
    pub::SpaceObj::DrainShields(TargetTradelane);
    if (forced)
    {
        CRandEncParams::Spawn(true);
        return;
    }

    Vector targetPosition = {0.0f, 0.0f, 0.0f};
    Matrix targetRotation;
    std::memset(&targetRotation, 0, sizeof(targetRotation));
    ShipNameCounter = 0;
    pub::SpaceObj::GetLocation(TargetObjectID, targetPosition, targetRotation);
    std::list<RandEncPosition> freePositions(Positions);
    Matrix targetMatrix = targetRotation;

    float const turnCos = (float)std::cos(RAND_ENC_LANE_TURN_ANGLE);
    float const turnSin = (float)std::sin(RAND_ENC_LANE_TURN_ANGLE);
    Matrix turn;
    turn.e[0][0] = turnCos;
    turn.e[0][1] = 0.0f;
    turn.e[0][2] = turnSin;
    turn.e[1][0] = 0.0f;
    turn.e[1][1] = 1.0f;
    turn.e[1][2] = 0.0f;
    turn.e[2][0] = -turnSin;
    turn.e[2][1] = 0.0f;
    turn.e[2][2] = turnCos;

    Transform placement;
    SetMatrixIdentity(&placement.rotation);
    placement.translation = {0.0f, 0.0f, 0.0f};

    MissionDirectiveList leaderDirectives;
    RefHandle<CObjListDirective> leader;
    CreateObjListDirective(OBJLIST_DELAY, &leader.Pointer);
    CObjListDelay* const delay = static_cast<CObjListDelay*>(leader.Pointer);
    delay->SetDelay(TL_ATTACK_LEADER_DELAY);
    delay->Op.Priority = pub::AI::DIR_PRI_LOW;
    leaderDirectives.Items.push_back(leader.Pointer);
    leader->AddRef();

    for (int index = 0; index < FormationsToSpawn; ++index)
    {
        std::list<RandEncPosition>::iterator const picked =
            RandEncPickWeighted(&freePositions, &RandEncPosition::Weight);
        if (picked == freePositions.end())
            continue;

        Vector const point = {picked->Position.x, picked->Position.y, picked->Position.z};
        Vector const pointOffset = RotateVector(targetMatrix, point);
        placement.translation.x = targetPosition.x + pointOffset.x;
        placement.translation.y = targetPosition.y + pointOffset.y;
        placement.translation.z = targetPosition.z + pointOffset.z;

        freePositions.erase(picked);

        placement.rotation = MultiplyMatrices(turn, targetMatrix);
        SpawnLaneFormation(&placement, -1, &leaderDirectives.Items, nullptr, nullptr);
    }

    FormationsToSpawn = 0;
    if (leader.Pointer != nullptr)
    {
        leader.Pointer->Release();
        leader.Pointer = nullptr;
    }
}

// Returns true also when no ship is created.
// Retail: 0x06f832b0
bool CRandEncTLParams::SpawnLaneFormation(Transform const* placement, int count,
                                          std::list<CObjListDirective*> const* directives,
                                          std::list<RandEncShipChoice> const* choices,
                                          std::list<FixedString<0x30>>* names)
{
    // The formation starts on the path of the zone. Without a zone, or without a path in it,
    // nothing is created.
    PatrolPath* const path = TargetZone != nullptr ? TargetZone->GetPath() : nullptr;
    std::vector<PatrolPathSegment> segments;
    if (path != nullptr)
        path->GetZoneSegments(TargetZone->ZoneID, &segments);
    if (segments.empty())
    {
        unsigned int const zoneID = TargetZone != nullptr ? TargetZone->ZoneID : 0;
        if (s_ReportedLaneZones.insert(zoneID).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: Random encounter lane attack at ring 0x%08x: zone 0x%08x "
                    "has no path segment to start the formation on (zone 0 when attacker_rep is "
                    "given); the formation is not spawned\n",
                    __FILE__, __LINE__, TargetTradelane, zoneID);
        }
        return true;
    }

    std::list<RandEncFormation>::iterator const picked =
        RandEncPickWeighted(&Formations, &RandEncFormation::Weight);
    if (picked == Formations.end())
        return true;
    RandEncFormation& formation = *picked;
    if (!HasFormationLayout(formation))
        return true;

    if (count == -1)
    {
        int const minimum = formation.MinCount;
        int const maximum = formation.MaxCount;
        count = RandomIndex(maximum - minimum + 1) + minimum;
    }
    formation.Count = count;

    std::list<CContentNpcShipParams> blocks;
    for (int index = 0; index < formation.Count; ++index)
    {
        CContentNpcShipParams params;
        NpcNameParams unusedName;

        if (names == nullptr)
        {
            char nickname[0x60];
            std::sprintf(nickname, "rand_enc_ship_%d", ShipNameCounter);
            ++ShipNameCounter;
            params.Nickname = nickname;
        }
        else
        {
            params.Nickname = names->front().Data;
            names->pop_front();
        }

        params.ControllerID = ControllerID;
        params.Orientation = placement->rotation;
        params.Position = placement->translation;
        params.Longevity = 24.0f;
        for (unsigned int labelID : Labels)
            params.LabelIDs.push_back(labelID);

        EncounterShip line;
        if (choices == nullptr)
        {
            std::list<RandEncShipChoice>::iterator const choice =
                RandEncPickWeighted(&formation.ShipChoices, &RandEncShipChoice::Weight);
            if (choice != formation.ShipChoices.end())
                line.ShipClasses = choice->ShipClasses;
        }
        else
        {
            std::list<RandEncShipChoice>::const_iterator choice = choices->begin();
            for (int step = 0; step < index; ++step)
                ++choice;
            line.ShipClasses = choice->ShipClasses;
        }

        NpcShipArch* const arch =
            PickFactionShipLineArch((unsigned int)AttackerRep, &line, -1);
        if (arch == nullptr)
            continue;

        {
            NpcNameParams name;
            PickNpcNameGender((unsigned int)AttackerRep, &name);
            NpcNameRequest request;
            if (BuildNpcName((unsigned int)AttackerRep, &request, &name, true))
            {
                ApplyNpcShipFaction((unsigned int)AttackerRep, name.Gender, &params);
                ApplyNpcShipArch(&params, arch, &PilotID, nullptr);
                params.PilotPersonality.JobParams.ScanChance = 1.0f;
                if (params.ReputationHandle != nullptr)
                {
                    params.ReputationHandle->Release();
                    params.ReputationHandle = nullptr;
                }
                CreateNpcNameReputation(&name, &params.ReputationHandle);
            }
            params.Level = arch->Level;
        }

        if (index == 0)
        {
            for (CObjListDirective* directive : *directives)
            {
                params.Directives.Items.push_back(directive);
                directive->AddRef();
            }
        }
        blocks.push_back(params);
    }

    if (blocks.empty())
        return true;

    SpawnPlan plan;
    PlanLanePatrol(&segments, path, &plan);
    CContentNpcShipParams& leader = blocks.front();
    GivePatrolGuide(&leader, &plan, &TargetZone->ZoneID);

    SetLeaderGuideTargets(System, &static_cast<CGuideDesc*>(leader.GuideDesc.Pointer)->Plan,
                          &leader);

    PlaceFormationBlocks(&blocks, formation.FormationArch, placement);
    System->CreateNpcShips(&blocks, 0, nullptr);
    return true;
}

// saved_formation has the ids of the formation and of its ship classes.
// Retail: 0x06f81d50
void CRandEncTLParams::Dump(FILE* file)
{
    std::fprintf(file, "encounter_type = %s\n", "TL_Attack");
    std::fprintf(file, "tl_attack_chance = %d\n", TlAttackChance);
    std::fprintf(file, "tl_attack_chance_read_in = %d\n", TlAttackChanceReadIn);
    if (!Formations.empty())
        DumpRandEncFormations(file, this, "saved_formation = %u, %f, %d, %d", true);
    DumpRandEncNumForms(file, this);
    if (TargetTradelane != 0)
        std::fprintf(file, "target_tradelane = %u\n", TargetTradelane);
    if (TargetShipName.Length != 0)
        std::fprintf(file, "target_ship_name = %s\n", TargetShipName.Data);
    if (AttackerRep != -1)
        std::fprintf(file, "attacker_rep = %d\n", AttackerRep);
    if (PilotID.ID != 0)
        std::fprintf(file, "pilot_id = %u\n", PilotID.ID);
}

// Retail: 0x06ee9660
RandEncParamsType CRandEncSPParams::GetType()
{
    return RAND_ENC_PARAMS_SP;
}

// "time" has the low value first.
// Retail: 0x06f80f10
void CRandEncSPParams::Dump(FILE* file)
{
    std::fprintf(file, "encounter_type = %s\n", "SP_Attack");
    if (ActivationType == RAND_ENC_ACTIVATION_TIME)
        std::fprintf(file, "activation_type = time, %f, %f\n",
                     (double)ActivationTime[1], (double)ActivationTime[0]);
    else if (ActivationType == RAND_ENC_ACTIVATION_LOCATION)
        std::fprintf(file, "activation_type = location, %f, %f, %f, %d\n",
                     (double)ActivationLocation.x,
                     (double)ActivationLocation.y,
                     (double)ActivationLocation.z, ActivationRange);
    else
        std::fprintf(file, "activation_type = time_cumulative, %f\n",
                     (double)CumulativeTime);
    if (TargetShipName.Length != 0)
        std::fprintf(file, "target_ship_name = %s\n", TargetShipName.Data);
    if (!Formations.empty())
        DumpRandEncFormations(file, this, "formation = %s, %f, %d, %d", false);
    DumpRandEncNumForms(file, this);
    for (RandEncPosition const& entry : Positions)
        std::fprintf(file, "formation_position = %f, %f, %f\n",
                     (double)entry.Position.x, (double)entry.Position.y,
                     (double)entry.Position.z);
    if (AttackerRep != -1)
        std::fprintf(file, "attacker_rep = %d\n", AttackerRep);
    if (PilotID.ID != 0)
        std::fprintf(file, "pilot_id = %u\n", PilotID.ID);
}

// Entering a trade lane arms the attack; it starts when the player comes near the ring.
// Retail: 0x06f81ed0
bool CRandEncTLPopulator::Accept(CRandEncParams* params, pub::Controller::Message messageID,
                                 void const* messageParms)
{
    CRandEncTLParams* const lane = static_cast<CRandEncTLParams*>(params);
    bool trigger = false;

    if (messageID == pub::Controller::Message::SPACE_EXIT)
    {
        Reset(params);
        return trigger;
    }

    if (messageID == pub::Controller::Message::TRADELANE_ENTER)
    {
        if (m_AttackArmed)
            return trigger;
        pub::Controller::TradelaneMessage const* const entered =
            static_cast<pub::Controller::TradelaneMessage const*>(messageParms);
        std::vector<TradeLaneRing> rings;

        CContentPlayerShip* const ship = lane->Player->GetShipObject();
        if (ship == nullptr || entered->ShipID != ship->SpaceObjID)
            return trigger;

        if (lane->TargetTradelane == 0)
        {
            int const roll = RandomIndex(TL_ATTACK_ROLL_RANGE);
            if (roll > lane->TlAttackChance)
            {
                lane->TlAttackChance += TL_ATTACK_CHANCE_STEP;
                return trigger;
            }
            lane->EntryRing = entered->EntranceRingID;
            lane->ExitRing = entered->ExitRingID;
            CSystemInfo* const system = FindSystemInfo(&entered->SystemID);
            lane->System = system;
            system->GetTradeLaneRingsByRing(&lane->EntryRing, &rings);
            TrimTravelledRings(lane, &rings);

            if (rings.empty())
                return trigger;
            int const count = (int)rings.size();
            int const index = RandomIndexUnlessSingle(count);
            lane->TargetTradelane = rings[index].ObjectID;
            lane->TargetObjectID = lane->TargetTradelane;
        }
        else
        {
            // The mission names the ring, only the direction comes from the lane.
            lane->TargetObjectID = lane->TargetTradelane;
            lane->EntryRing = entered->EntranceRingID;
            lane->ExitRing = entered->ExitRingID;
            CSystemInfo* const system = FindSystemInfo(&entered->SystemID);
            lane->System = system;
            system->GetTradeLaneRingsByRing(&lane->TargetTradelane, &rings);
            TrimTravelledRings(lane, &rings);
        }

        // Spawn points ahead of the player.
        if (lane->Positions.size() == 0)
        {
            PushLaneSpawnPoint(lane, 0.0f, 3000, 80.0f);
            PushLaneSpawnPoint(lane, 1250.0f, 4000, 2.5f);
            PushLaneSpawnPoint(lane, -1250.0f, 4000, 2.5f);
            PushLaneSpawnPoint(lane, 2000.0f, 5000, 5.0f);
            PushLaneSpawnPoint(lane, -2000.0f, 5000, 5.0f);
            PushLaneSpawnPoint(lane, 0.0f, 6750, 5.0f);
        }

        if (lane->PilotID.IsEmpty())
            lane->PilotID.ID = CreateID("pilot_0");
        RollFormationCount(lane);

        if (lane->AttackerRep == -1 && !PickLaneAttacker(lane))
            return false;

        m_AttackArmed = true;
        return false;
    }

    if (messageID == pub::Controller::Message::HEARTBEAT)
    {
        // A player without a ship in space is not attacked.
        CContentPlayerShip* const playerShip = lane->Player->GetShipObject();

        if (m_AttackArmed && playerShip != nullptr)
        {
            unsigned int shipID = playerShip->SpaceObjID;
            double const distanceSq = GetObjectDistanceSq(&lane->TargetTradelane, &shipID);
            int const truncated = (int)(
                (unsigned int)(long long)distanceSq);
            if (truncated <= TL_ATTACK_TRIGGER_DISTANCE_SQUARED)
                trigger = true;
        }
        // The target is the ship named by target_ship_name, else the player's ship.
        if (IsSetID(lane->GotoTargetID))
            return trigger;

        if (lane->TargetShipName.Length != 0)
        {
            unsigned int const targetID =
                lane->System->FindObjectIDByName(&lane->TargetShipName, lane->ControllerID);
            if (targetID != 0)
            {
                lane->GotoTargetID = targetID;
                return trigger;
            }
        }
        if (playerShip != nullptr)
            lane->GotoTargetID = playerShip->SpaceObjID;
        return trigger;
    }

    if (messageID == pub::Controller::Message::SYSTEM_ENTER)
    {
        if (lane->TlAttackChance <= TL_ATTACK_CHANCE_RESET_LIMIT)
            lane->TlAttackChance = lane->TlAttackChanceReadIn;
    }
    return trigger;
}

// Retail: 0x06f82b90
void CRandEncTLPopulator::Parse(INIReader* reader, CRandEncParams* params)
{
    CRandEncTLParams* const lane = static_cast<CRandEncTLParams*>(params);
    INIReader::State saved;
    reader->GetState(saved);
    if (reader->IsHeader("RandomEncounter") || reader->IsHeader("MsnRandEnc"))
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("target_tradelane_name"))
            {
                lane->TargetTradelane = pub::GetNicknameID(reader->GetValueString(0));
            }
            else if (reader->IsValue("target_tradelane"))
            {
                lane->TargetTradelane = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("target_ship_name"))
            {
                lane->TargetShipName = reader->GetValueString(0);
            }
            else if (reader->IsValue("attacker_rep_name"))
            {
                unsigned int group = (unsigned int)lane->AttackerRep;
                pub::Reputation::GetReputationGroup(group, reader->GetValueString(0));
                lane->AttackerRep = (int)group;
            }
            else if (reader->IsValue("attacker_rep"))
            {
                lane->AttackerRep = reader->GetValueInt(0);
            }
            else if (reader->IsValue("pilot"))
            {
                lane->PilotID.ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("pilot_id"))
            {
                lane->PilotID.ID = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("tl_attack_chance"))
            {
                lane->TlAttackChanceReadIn = reader->GetValueInt(0);
                lane->TlAttackChance = reader->GetValueInt(0);
            }
            else if (reader->IsValue("tl_attack_chance_read_in"))
            {
                lane->TlAttackChanceReadIn = reader->GetValueInt(0);
            }
            else if (reader->IsValue("formation") || reader->IsValue("saved_formation"))
            {
                // saved_formation has ids instead of names.
                bool const savedIDs = reader->IsValue("saved_formation");
                RandEncFormation formation;
                formation.Nickname.Clear();
                if (!savedIDs)
                {
                    formation.Nickname.ID = CreateID(reader->GetValueString(0));
                    unsigned int const formationID = CreateID(reader->GetValueString(0));
                    formation.FormationArch = FindFormation(&formationID);
                }
                else
                {
                    formation.Nickname.ID = (unsigned int)reader->GetValueInt(0);
                    unsigned int const formationID =
                        (unsigned int)reader->GetValueInt(0);
                    formation.FormationArch = FindFormation(&formationID);
                }
                ParseRandEncFormationValues(reader, lane, &formation, true, savedIDs);
            }
            else if (reader->IsValue("orientation"))
            {
                lane->SpawnAngle = (float)(
                    (double)reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT);
                if (!reader->IsValueEmpty(1))
                    lane->SpawnDistance = reader->GetValueFloat(1);
            }
            else if (reader->IsValue("radius"))
            {
                lane->EmptyPosRadius = (int)reader->GetValueFloat(0);
            }
            else if (reader->IsValue("label"))
            {
                lane->Labels.push_back(CreateID(reader->GetValueString(0)));
            }
            else if (reader->IsValue("num_forms"))
            {
                lane->NumFormsMin = reader->GetValueInt(0);
                lane->NumFormsMax = reader->GetValueInt(1);
                lane->FormationsToSpawn =
                    RandomIndex(lane->NumFormsMax - lane->NumFormsMin + 1) +
                    lane->NumFormsMin;
            }
        }
    }
    reader->SetState(saved);
}

// AttackerRep stays.
// Retail: 0x06f83280
void CRandEncTLPopulator::Reset(CRandEncParams* params)
{
    CRandEncTLParams* const lane = static_cast<CRandEncTLParams*>(params);
    m_AttackArmed = false;
    lane->GotoTargetID = 0;
    lane->TlAttackChance = lane->TlAttackChanceReadIn;
    lane->TargetTradelane = 0;
}

// A player in a trade lane is not attacked.
// Retail: 0x06f80680
bool CRandEncSPPopulator::Accept(CRandEncParams* params, pub::Controller::Message messageID,
                                 void const* messageParms)
{
    CRandEncSPParams* const space = static_cast<CRandEncSPParams*>(params);
    bool trigger = false;

    if (messageID != pub::Controller::Message::HEARTBEAT)
    {
        if (messageID == pub::Controller::Message::SPACE_EXIT)
            Reset(params);
        return trigger;
    }

    CContentPlayerState* const player = space->Player;
    if (player == nullptr)
        return trigger;
    CContentPlayerShip* const ship = player->GetShipObject();
    CSystemInfo* const playerSystem = player->GetSystemRecord();
    if (player->GetShipObject() == nullptr || playerSystem == nullptr || ship == nullptr)
        return trigger;
    if (ship->IsInTradeLane())
        return trigger;

    // The target is the ship named by target_ship_name, else the player's ship.
    CSystemInfo* const system = player->GetSystemRecord();
    space->System = system;
    if (!IsSetID(space->GotoTargetID))
    {
        unsigned int targetID;
        if (space->TargetShipName.Length == 0)
        {
            targetID = player->GetShipObject()->SpaceObjID;
        }
        else
        {
            targetID = system->FindObjectIDByName(&space->TargetShipName, space->ControllerID);
            if (targetID == 0)
                targetID = player->GetShipObject()->SpaceObjID;
        }
        space->GotoTargetID = targetID;
        space->TargetObjectID = targetID;
    }

    // Without an activation_type it is "time".
    if (space->ActivationType == RAND_ENC_ACTIVATION_TIME_CUMULATIVE)
        space->ActivationType = RAND_ENC_ACTIVATION_TIME;
    if (space->ActivationType == RAND_ENC_ACTIVATION_TIME)
    {
        // 0 means that no time is drawn yet.
        if (space->CumulativeTime == 0.0f)
        {
            int const high = (int)space->ActivationTime[0];
            int const low = (int)space->ActivationTime[1];
            int const picked = RandomIndex(high - low + 1) + low;
            space->CumulativeTime = (float)(
                (long long)(unsigned int)picked);
        }
        if (!(m_ElapsedTime >= space->CumulativeTime))
        {
            m_ElapsedTime = m_ElapsedTime + *static_cast<float const*>(messageParms);
        }
        else
        {
            space->CumulativeTime = 0.0f;
            m_ElapsedTime = 0.0f;
            trigger = true;
        }
    }
    else if (space->ActivationType == RAND_ENC_ACTIVATION_LOCATION)
    {
        // Both are squared.
        double const distanceSq =
            GetObjectDistanceSqTo(&space->GotoTargetID, space->ActivationLocation);
        if ((double)space->ActivationRange >= distanceSq)
            trigger = true;
    }

    WeightedVector<unsigned int> const* population = nullptr;
    if (space->AttackerRep == -1)
    {
        Vector position;
        Matrix orientation;
        if (pub::SpaceObj::GetLocation(space->GotoTargetID, position, orientation) != 0)
            return false;
        space->TargetZone = space->System->FindSmallestZoneAt(&position);
        if (space->TargetZone == nullptr)
            return false;
        population = space->TargetZone->GetPopulationFactions();
        if (population == nullptr)
            return false;
    }
    if (!trigger)
        return trigger;

    if (space->PilotID.IsEmpty())
        space->PilotID.ID = CreateID("pilot_0");

    RollFormationCount(space);

    // Spawn points behind the target.
    if (space->Positions.size() == 0)
    {
        PushDefaultSpawnPoint(space, 0.0f, -3000.0f, 80.0f);
        PushDefaultSpawnPoint(space, 2000.0f, -3500.0f, 2.5f);
        PushDefaultSpawnPoint(space, -2000.0f, -3500.0f, 2.5f);
    }

    if (space->AttackerRep != -1)
        return trigger;
    return PickSpaceAttacker(space, player, population);
}

// The reader returns to its position at the end.
// Retail: 0x06f81120
void CRandEncSPPopulator::Parse(INIReader* reader, CRandEncParams* params)
{
    CRandEncSPParams* const space = static_cast<CRandEncSPParams*>(params);
    INIReader::State saved;
    reader->GetState(saved);
    if (reader->IsHeader("RandomEncounter") || reader->IsHeader("MsnRandEnc"))
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("label"))
            {
                space->Labels.push_back(CreateID(reader->GetValueString(0)));
            }
            else if (reader->IsValue("activation_type"))
            {
                // The first activation_type counts.
                char const* const type = reader->GetValueString(0);
                if (_stricmp(type, "location") == 0)
                {
                    if (space->ActivationType == RAND_ENC_ACTIVATION_TIME_CUMULATIVE)
                    {
                        space->ActivationLocation = reader->GetVector(1);
                        double const range = reader->GetValueFloat(4);
                        space->ActivationRange =
                            (int)(reader->GetValueFloat(4) * range);
                        space->ActivationType = RAND_ENC_ACTIVATION_LOCATION;
                    }
                }
                else if (_stricmp(type, "time") == 0 && space->ActivationType == RAND_ENC_ACTIVATION_TIME_CUMULATIVE)
                {
                    // Low, then high.
                    space->ActivationTime[1] = reader->GetValueFloat(1);
                    space->ActivationTime[0] = reader->GetValueFloat(2);
                    int const high = (int)space->ActivationTime[0];
                    int const low = (int)space->ActivationTime[1];
                    int const picked = RandomIndex(high - low + 1) + low;
                    space->ActivationType = RAND_ENC_ACTIVATION_TIME;
                    space->CumulativeTime = (float)(
                        (long long)(unsigned int)picked);
                }
            }
            else if (reader->IsValue("target_ship_name"))
            {
                space->TargetShipName = reader->GetValueString(0);
            }
            else if (reader->IsValue("formation"))
            {
                RandEncFormation formation;
                formation.Nickname.Clear();
                formation.Nickname.ID = CreateID(reader->GetValueString(0));
                unsigned int const formationID = CreateID(reader->GetValueString(0));
                formation.FormationArch = FindFormation(&formationID);
                ParseRandEncFormationValues(reader, space, &formation, false, false);
            }
            else if (reader->IsValue("formation_position"))
            {
                RandEncPosition position;
                position.Position = reader->GetVector();
                position.Weight = 1.0f;
                space->Positions.push_back(position);
            }
            else if (reader->IsValue("orientation"))
            {
                space->SpawnAngle = (float)(
                    (double)reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT);
                if (!reader->IsValueEmpty(1))
                    space->SpawnDistance = reader->GetValueFloat(1);
            }
            else if (reader->IsValue("radius"))
            {
                space->EmptyPosRadius = (int)reader->GetValueFloat(0);
            }
            else if (reader->IsValue("attacker_rep_name"))
            {
                unsigned int group = (unsigned int)space->AttackerRep;
                pub::Reputation::GetReputationGroup(group, reader->GetValueString(0));
                space->AttackerRep = (int)group;
            }
            else if (reader->IsValue("attacker_rep"))
            {
                space->AttackerRep = reader->GetValueInt(0);
            }
            else if (reader->IsValue("pilot"))
            {
                space->PilotID.ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("pilot_id"))
            {
                space->PilotID.ID = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("num_forms"))
            {
                space->NumFormsMin = reader->GetValueInt(0);
                space->NumFormsMax = reader->GetValueInt(1);
                space->FormationsToSpawn =
                    RandomIndex(space->NumFormsMax - space->NumFormsMin + 1) +
                    space->NumFormsMin;
            }
            else if (reader->IsValue("arrival_obj"))
            {
                // A number or a nickname.
                if (MsvcrtAtoi(reader->GetValueString(0)) != 0)
                    space->DockTarget = (unsigned int)reader->GetValueInt(0);
                else
                    space->DockTarget = pub::GetNicknameID(reader->GetValueString(0));
            }
        }
    }
    reader->SetState(saved);
}

// The next attack draws a new time.
// Retail: 0x06f818d0
void CRandEncSPPopulator::Reset(CRandEncParams* params)
{
    CRandEncSPParams* const space = static_cast<CRandEncSPParams*>(params);
    space->GotoTargetID = 0;
    space->CumulativeTime = 0.0f;
    m_ElapsedTime = 0.0f;
}
