// The systems: loading of the zones and solar NPCs, and the players and space objects in them.
// The trade lanes are in SystemInfoTradeLanes.cpp.
//
// Retail: Content.dll.

#include "SystemInfo.h"
#include "SystemZoneEnumerator.h"

#include "NPCs/Cargo.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/GateLocks.h"
#include "Decomp/Vc6Sort.h"
#include "Core/StaticIDs.h"
#include "SpaceSupport/DockQueues.h"
#include "Encounters/Formations.h"
#include "NPCs/FactionProps.h"
#include "Missions/MissionObject.h"
#include "NPCs/ContentNpcShip.h"
#include "SpaceSupport/SpacePop.h"
#include "Encounters/RandomEncounters.h"
#include "Core/ContentRef.h"
#include "Core/RandomIndex.h"
#include "Common/INIReader.h"
#include "Common/Reputation.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Decomp/BitCast.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

std::map<unsigned int, CSystemInfo> g_SystemInfos;

// Retail: 0x06f721c0
CSystemInfo::CSystemInfo(unsigned int const* systemID)
    : m_SystemID(*systemID)
{
}

// Retail: 0x06f75830
void CSystemInfo::Load(bool loadEncounters)
{
    LoadFromReader(nullptr, loadEncounters);
}

// Helpers local to this file.
namespace
{
    // Reads degrees.
    void ReadObjectRotation(INIReader* reader, Matrix* outRotation)
    {
        Vector const degrees = reader->GetVector();
        float angleX = static_cast<float>((double)degrees.x * DEGREES_TO_RADIANS_FLOAT);
        float angleY = static_cast<float>((double)degrees.y * DEGREES_TO_RADIANS_FLOAT);
        float angleZ = static_cast<float>((double)degrees.z * DEGREES_TO_RADIANS_FLOAT);

        double sinX = std::sin((double)angleX);
        double cosX = std::cos((double)angleX);
        double sinY = std::sin((double)angleY);
        double cosY = std::cos((double)angleY);
        double sinZ = std::sin((double)angleZ);
        double cosZ = std::cos((double)angleZ);

        double sinYSinX = sinY * sinX;
        float sinZCosX = static_cast<float>(sinZ * cosX);
        float cosZCosX = static_cast<float>(cosZ * cosX);

        Matrix rotated;
        rotated.e[0][0] = static_cast<float>(cosZ * cosY);
        rotated.e[0][1] = static_cast<float>(sinYSinX * cosZ - sinZCosX);
        rotated.e[0][2] = static_cast<float>(cosZCosX * sinY + sinZ * sinX);
        rotated.e[1][0] = static_cast<float>(sinZ * cosY);
        rotated.e[1][1] = static_cast<float>(sinYSinX * sinZ + cosZCosX);
        rotated.e[1][2] = static_cast<float>(sinZCosX * sinY - cosZ * sinX);
        rotated.e[2][0] = static_cast<float>(-sinY);
        rotated.e[2][1] = static_cast<float>(cosY * sinX);
        rotated.e[2][2] = static_cast<float>(cosY * cosX);
        *outRotation = rotated;
    }
} // namespace

void CSystemInfo::LoadEncounterParameters(INIReader* reader)
{
    // nickname, then filename.
    reader->ReadValue();
    unsigned int encounterID = CreateID(reader->GetValueString());
    // The next read reuses the buffer of the reader.
    char const* const nicknameValue = reader->GetValueString();
    std::string const nickname(nicknameValue != nullptr ? nicknameValue : "");
    reader->ReadValue();
    char fileName[MAX_PATH];
    char const* fileNameValue = reader->GetValueString();
    if (fileNameValue == nullptr)
    {
        fileName[0] = '\0';
    }
    else
    {
        strncpy_s(fileName, sizeof(fileName), fileNameValue, _TRUNCATE);
    }

    INIReader encounterReader;
    if (!OpenContentDataINI(fileName, &encounterReader))
    {
        // The zones leave this encounter out.
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [EncounterParameters] %s names file %s, which "
                "cannot be opened; the encounter is left out\n",
                __FILE__, __LINE__, reader->GetFileName(), nickname.c_str(),
                fileName);
    }
    else
    {
        // The last [EncounterParameters] section of a nickname counts.
        EncounterParameters* parameters =
            new EncounterParameters(&encounterReader, &encounterID, &m_SystemID);
        std::pair<std::map<unsigned int, EncounterParameters*>::iterator, bool> const
            inserted = m_EncounterParameters->insert(
                std::pair<unsigned int const, EncounterParameters*>(encounterID, nullptr));
        inserted.first->second = parameters;
    }
}

void CSystemInfo::LoadLaneRingOrJump(INIReader* reader,
                                     std::map<unsigned int, TradeLaneRingInfo>* rings)
{
    unsigned int objectID = 0;
    Vector position = {0.0f, 0.0f, 0.0f};
    Transform placement;
    SetMatrixIdentity(&placement.rotation);
    placement.translation = {0.0f, 0.0f, 0.0f};
    unsigned int prevRing = 0;
    unsigned int nextRing = 0;
    unsigned int reputation = 0;
    bool tradeLaneRing = false;
    bool jumpGate = false;
    bool jumpHole = false;
    unsigned int gotoSystem = 0;
    unsigned int gotoObject = 0;

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            objectID = pub::GetNicknameID(reader->GetValueString(0));
        }
        else if (reader->IsValue("pos"))
        {
            position = reader->GetVector();
        }
        else if (reader->IsValue("rotate"))
        {
            ReadObjectRotation(reader, &placement.rotation);
        }
        else if (reader->IsValue("archetype"))
        {
            // Any other archetype ends the section.
            if (_stricmp("Trade_Lane_Ring", reader->GetValueString(0)) == 0)
                tradeLaneRing = true;
            else if (_stricmp("jumpgate", reader->GetValueString(0)) == 0)
                jumpGate = true;
            else if (_stricmp("jumphole", reader->GetValueString(0)) == 0)
                jumpHole = true;
            else
                break;
        }
        else if (reader->IsValue("prev_ring"))
        {
            prevRing = pub::GetNicknameID(reader->GetValueString(0));
        }
        else if (reader->IsValue("next_ring"))
        {
            nextRing = pub::GetNicknameID(reader->GetValueString(0));
        }
        else if (reader->IsValue("goto"))
        {
            pub::GetSystemID(gotoSystem, reader->GetValueString(0));
            gotoObject = pub::GetNicknameID(reader->GetValueString(1));
        }
        else if (reader->IsValue("reputation"))
        {
            pub::Reputation::GetReputationGroup(reputation, reader->GetValueString(0));
        }
    }

    if (tradeLaneRing)
    {
        TradeLaneRingInfo ring;
        ring.ObjectID = objectID;
        ring.Position = position;
        ring.Placement = placement;
        ring.PrevRing = prevRing;
        ring.NextRing = nextRing;
        ring.Reputation = reputation;
        rings->insert(std::pair<unsigned int const, TradeLaneRingInfo>(objectID, ring));
    }

    if (jumpGate || jumpHole)
    {
        SystemJump jump;
        jump.ObjectID = objectID;
        jump.Type = jumpGate ? SystemJump::JUMP_GATE : SystemJump::JUMP_HOLE;
        jump.Position = position;
        jump.GotoSystem = gotoSystem;
        jump.GotoObject = gotoObject;
        m_Jumps.insert(m_Jumps.end(), 1, jump);
    }
}

// Only the first load reads the system, so it decides whether there are encounters.
// Retail: 0x06f74ae0
void CSystemInfo::LoadFromReader(INIReader* reader, bool loadEncounters)
{
    int const previousCount = m_LoadCount;
    m_LoadCount = previousCount + 1;
    if (previousCount != 0)
        return;

    INIReader systemReader;
    if (reader == nullptr)
    {
        pub::BuildSystemReader(systemReader, m_SystemID);
        reader = &systemReader;
    }

    m_LocalFaction = 0;
    // By nickname.
    std::map<unsigned int, TradeLaneRingInfo> rings;

    if (loadEncounters)
    {
        m_EncounterParameters = new std::map<unsigned int, EncounterParameters*>();
    }

    while (reader->ReadHeader())
    {
        if (reader->IsHeader("System") || reader->IsHeader("SystemInfo"))
        {
            while (reader->ReadValue())
            {
                if (reader->IsValue("local_faction"))
                    pub::Reputation::GetReputationGroup(m_LocalFaction, reader->GetValueString());
            }
        }
        else if (loadEncounters && reader->IsHeader("EncounterParameters"))
        {
            LoadEncounterParameters(reader);
        }
        else if (reader->IsHeader("Object"))
        {
            LoadLaneRingOrJump(reader, &rings);
        }
    }

    std::vector<ZonePathLabel> pathLabels;
    CSystemZoneEnumerator enumerator;
    enumerator.System = this;
    enumerator.LoadEncounters = loadEncounters;
    enumerator.Zones = &m_Zones;
    enumerator.PathLabels = &pathLabels;
    pub::System::EnumerateZones(m_SystemID, enumerator);

    if (loadEncounters)
    {
        // The encounters are only needed while the zones are read.
        if (m_EncounterParameters != nullptr)
        {
            for (auto const& [encounterID, encounter] : *m_EncounterParameters)
            {
                delete encounter;
            }
            delete m_EncounterParameters;
        }
        m_EncounterParameters = nullptr;
    }

    m_ZoneByID.clear();
    for (SystemZone& zone : m_Zones)
        m_ZoneByID[zone.ZoneID] = &zone;

    BuildPatrolPaths(&pathLabels);
    BuildTradeLanes(&rings);

    if (loadEncounters)
    {
        for (SystemZone& zone : m_Zones)
        {
            if (zone.Population.PopulationKeysRead)
                zone.Population.Validate();
        }
    }
}

// Retail: 0x06f75840
void CSystemInfo::Unload()
{
    if (--m_LoadCount != 0)
        return;
    m_Jumps.clear();
    m_ZoneByID.clear();
    m_Zones.clear();
}

// Resets the reader at the end.
// Retail: 0x06f748a0
void CSystemInfo::LoadSolarNpcs(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("Object"))
        {
            CSolarNpcDesc desc;
            desc.System = this;
            while (reader->ReadValue())
                ParseSolarNpcKey(reader, &desc);

            bool docked;
            if (desc.Nickname.Length != 0 && desc.Base == nullptr)
            {
                unsigned int const objectID = pub::GetNicknameID(desc.Nickname.Data);
                unsigned int dockTarget;
                pub::SpaceObj::GetDockingTarget(objectID, dockTarget);
                docked = dockTarget != 0;
            }
            else
            {
                docked = desc.Base != nullptr;
            }

            // An object with only a pilot is no solar NPC.
            if (desc.Nickname.Length != 0 &&
                (desc.StateGraph != -1 || desc.Base != nullptr || docked ||
                 desc.ReputationGroup != NO_AFFILIATION || desc.GetStoredMsgIDPrefix().Length != 0))
            {
                CSolarNpc npc(&desc);
                m_SolarNpcs.insert(m_SolarNpcs.end(), 1, npc);
            }
        }
        else if (reader->IsHeader("SystemInfo"))
        {
            while (reader->ReadValue())
            {
                if (reader->IsValue("rpop_solar_detection"))
                    m_RpopSolarDetection = reader->GetValueBool(0);
            }
        }
    }
    reader->Reset();
}

// The trade lanes need the live rings.
// Retail: 0x06f75940
void CSystemInfo::LoadFull()
{
    INIReader reader;
    pub::BuildSystemReader(reader, m_SystemID);
    LoadSolarNpcs(&reader);
    if (pub::SinglePlayer())
        SpacePopSetSolarDetection(m_RpopSolarDetection);
    reader.Reset();
    LoadFromReader(&reader, true);
    RebuildTradeLanes();
    for (CSolarNpc& npc : m_SolarNpcs)
        npc.SubmitPersonalityState(true);
}

// Retail: 0x06f75bc0
void CSystemInfo::UnloadFull()
{
    DestroyObjectsIfUnoccupied();
    for (CSolarNpc& npc : m_SolarNpcs)
    {
        npc.SubmitPersonalityState(false);
        npc.DeleteReputationHandle();
    }
    m_SolarNpcs.clear();
    m_MissionObjects.clear();
    m_DeferredDestroyObjects.clear();
    if (pub::SinglePlayer())
        SpacePopSetSolarDetection(true);
    Unload();
}

// Retail: 0x06f72a20
void CSystemInfo::AddPlayer(CContentPlayerState* player)
{
    for (CContentPlayerState* present : m_Players)
    {
        if (present == player)
            return;
    }
    m_Players.insert(m_Players.end(), 1, player);
}

// Retail: 0x06f72c30
void CSystemInfo::RemovePlayer(CContentPlayerState* player)
{
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        if (*it == player)
        {
            m_Players.erase(it);
            break;
        }
    }
    if (pub::SinglePlayer())
        DestroyObjectsIfUnoccupied();
}

// Retail: 0x06f72c90
void CSystemInfo::OnPlayerChanged()
{
    if (pub::SinglePlayer())
        DestroyObjectsIfUnoccupied();
}

// A player without a ship does not count.
// Retail: 0x06f72a80
void CSystemInfo::DestroyObjectsIfUnoccupied()
{
    for (CContentPlayerState* player : m_Players)
    {
        if (player->GetShipObject() != nullptr)
            return;
    }

    // Copies, because the lists change.
    std::list<CContentSpaceObj*> const spaceObjsCopy(m_SpaceObjs.begin(), m_SpaceObjs.end());
    for (CContentSpaceObj* object : spaceObjsCopy)
        object->DestroySpaceObj();

    std::vector<unsigned int> const missionObjectsCopy(m_MissionObjects);
    for (unsigned int objectID : missionObjectsCopy)
    {
        pub::SpaceObj::Destroy(objectID, DESTROY_VANISH);
        RemoveMissionObject(objectID);
    }
}

// Retail: 0x06f743e0
void CSystemInfo::AddMissionObject(unsigned int spaceObjID)
{
    m_MissionObjects.push_back(spaceObjID);
}

// Retail: 0x06f74620
void CSystemInfo::RemoveMissionObject(unsigned int spaceObjID)
{
    for (std::vector<unsigned int>::iterator it = m_MissionObjects.begin();
         it != m_MissionObjects.end(); ++it)
    {
        if (*it != spaceObjID)
            continue;
        m_MissionObjects.erase(it);
        int reputation;
        if (pub::SpaceObj::GetRep(spaceObjID, reputation) == 0 && reputation != NO_VIBE_ID)
            pub::Reputation::Free(reputation);
        break;
    }
    for (std::vector<unsigned int>::iterator it = m_DeferredDestroyObjects.begin(); it != m_DeferredDestroyObjects.end(); ++it)
    {
        if (*it == spaceObjID)
        {
            m_DeferredDestroyObjects.erase(it);
            break;
        }
    }
}

// Retail: 0x06f745a0
void CSystemInfo::SetObjectFlag(unsigned int spaceObjID, bool flag)
{
    std::vector<unsigned int>::iterator it = m_DeferredDestroyObjects.begin();
    while (it != m_DeferredDestroyObjects.end() && *it != spaceObjID)
        ++it;
    if (flag)
    {
        if (it == m_DeferredDestroyObjects.end())
            m_DeferredDestroyObjects.insert(m_DeferredDestroyObjects.end(), 1, spaceObjID);
    }
    else if (it != m_DeferredDestroyObjects.end())
    {
        m_DeferredDestroyObjects.erase(it);
    }
}

// Retail: 0x06f746e0
std::vector<unsigned int>* CSystemInfo::GetMissionObjects()
{
    return &m_MissionObjects;
}

// Retail: 0x06f746f0
void CSystemInfo::DestroyMissionObjects()
{
    std::vector<unsigned int> const missionObjectsCopy(m_MissionObjects);
    for (unsigned int objectID : missionObjectsCopy)
    {
        pub::SpaceObj::Destroy(objectID, DESTROY_VANISH);
        RemoveMissionObject(objectID);
    }
}

// Retail: 0x06f74380
void CSystemInfo::AddSpaceObj(CContentSpaceObj* object)
{
    m_SpaceObjs.push_back(object);
    object->SetSystem(this);
}

// Retail: 0x06f74310
void CSystemInfo::RemoveSpaceObj(unsigned int spaceObjID, bool deleteFlag)
{
    for (std::list<CContentSpaceObj*>::iterator it = m_SpaceObjs.begin(); it != m_SpaceObjs.end(); ++it)
    {
        if ((*it)->SpaceObjID != spaceObjID)
            continue;
        if (deleteFlag)
            delete *it;
        m_SpaceObjs.erase(it);
        return;
    }
}

// Retail: 0x06f73930
CContentSpaceObj* CSystemInfo::FindShip(unsigned int spaceObjID)
{
    for (CContentPlayerState* player : m_Players)
    {
        CContentPlayerShip* ship = player->GetShipObject();
        if (ship != nullptr && ship->SpaceObjID == spaceObjID)
            return ship;
    }
    for (CContentSpaceObj* object : m_SpaceObjs)
    {
        if (object->SpaceObjID == spaceObjID)
            return object;
    }
    return nullptr;
}

// Retail: 0x06f73a40
CContentSpaceObj* CSystemInfo::FindShipOrSolar(unsigned int spaceObjID)
{
    CContentSpaceObj* found = FindShip(spaceObjID);
    if (found != nullptr)
        return found;
    // The last match counts.
    for (CSolarNpc& npc : m_SolarNpcs)
    {
        if (npc.SpaceObjID == spaceObjID)
            found = &npc;
    }
    return found;
}

// Retail: 0x06f73990
CContentSpaceObj* CSystemInfo::FindSpaceObj(unsigned int spaceObjID)
{
    for (CContentSpaceObj* object : m_SpaceObjs)
    {
        if (object->SpaceObjID == spaceObjID)
            return object;
    }
    return nullptr;
}

// Retail: 0x06f739c0
CContentSpaceObj* CSystemInfo::FindSpaceObjByNickname(char const* nickname)
{
    for (CContentSpaceObj* object : m_SpaceObjs)
    {
        if (strcmp(nickname, object->Nickname.Data) == 0)
            return object;
    }
    return nullptr;
}

// Retail: 0x06f72980
void CSystemInfo::SendPendingComms(unsigned int key)
{
    for (CContentSpaceObj* object : m_SpaceObjs)
        object->SendPendingComm(key);
    for (CSolarNpc& npc : m_SolarNpcs)
        npc.SendPendingComm(key);
    for (CContentPlayerState* player : m_Players)
    {
        CContentPlayerShip* ship = player->GetShipObject();
        if (ship != nullptr)
            ship->SendPendingComm(key);
    }
}

// Helpers local to this file.
namespace
{
    double DistanceSquaredBetween(Vector const* point, Vector const* position)
    {
        double const deltaX = (double)point->x - position->x;
        double const deltaY = (double)point->y - position->y;
        double const deltaZ = (double)point->z - position->z;
        return deltaZ * deltaZ + deltaX * deltaX + deltaY * deltaY;
    }
} // namespace

// Retail: 0x06f72dd0
bool CSystemInfo::IsPlayerShipNear(Vector const* point, float const* radius, float* outDistanceSq)
{
    float const radiusSq = (float)((double)(*radius) * *radius);
    *outDistanceSq = -1.0f;
    for (CContentPlayerState* player : m_Players)
    {
        CContentPlayerShip* ship = player->GetShipObject();
        if (ship == nullptr)
            continue;
        Vector position;
        ship->GetPosition(&position);
        double const distanceSq = DistanceSquaredBetween(point, &position);
        if (distanceSq <= radiusSq)
        {
            *outDistanceSq = -1.0f;
            return true;
        }
        if (*outDistanceSq == -1.0f || distanceSq < *outDistanceSq)
            *outDistanceSq = (float)distanceSq;
    }
    return false;
}

// Retail: 0x06f72ea0
void CSystemInfo::FindPlayersNear(Vector const* point, float const* radius,
                                  std::vector<CContentPlayerState*>* out)
{
    out->clear();
    float const radiusSq = static_cast<float>((double)(*radius) * *radius);
    for (CContentPlayerState* player : m_Players)
    {
        CContentPlayerShip* ship = player->GetShipObject();
        if (ship == nullptr)
            continue;
        Vector position;
        ship->GetPosition(&position);
        if (DistanceSquaredBetween(point, &position) <= radiusSq)
            out->push_back(player);
    }
}

// Retail: 0x06f730c0
bool CSystemInfo::IsSeenByPlayerShip(Vector const* point, float const* maxDistance,
                                     float const* coneAngle)
{
    for (CContentPlayerState* player : m_Players)
    {
        CContentPlayerShip* ship = player->GetShipObject();
        if (ship == nullptr)
            continue;
        SpaceObjPlacement placement;
        ship->GetPlacement(&placement);
        if (IsPointInViewCone(point, &placement, maxDistance, coneAngle))
            return true;
    }
    return false;
}

// Only the last ring of the player's trip counts.
// Retail: 0x06f73130
bool CSystemInfo::IsNearPlayerTradeLaneEndRing(Vector const* point, float const* radius)
{
    float const radiusSq = (float)((double)(*radius) * *radius);
    for (CContentPlayerState* player : m_Players)
    {
        CContentPlayerShip* ship = player->GetShipObject();
        if (ship == nullptr || !ship->IsInTradeLane())
            continue;
        unsigned int entryRing;
        unsigned int endRing;
        ship->GetTradeLaneRings(&entryRing, &endRing);
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(endRing, position, orientation);
        if (DistanceSquaredBetween(point, &position) <= radiusSq)
            return true;
    }
    return false;
}

// Retail: 0x06f73210
bool CSystemInfo::IsNearPlayerTradeLaneSegment(Vector const* point, float const* radius)
{
    float const radiusSq = static_cast<float>((double)(*radius) * *radius);
    for (CContentPlayerState* player : m_Players)
    {
        CContentPlayerShip* ship = player->GetShipObject();
        if (ship == nullptr || !ship->IsInTradeLane())
            continue;
        unsigned int entryRing;
        unsigned int endRing;
        ship->GetTradeLaneRings(&entryRing, &endRing);
        Vector start;
        Vector end;
        Matrix orientation;
        pub::SpaceObj::GetLocation(entryRing, start, orientation);
        pub::SpaceObj::GetLocation(endRing, end, orientation);
        Vector closest;
        if (DistanceSquaredToSegment(point, &start, &end, &closest) <= radiusSq)
            return true;
    }
    return false;
}

// At a dock the ship waits in the launch queue.
// Retail: 0x06f732e0
int CSystemInfo::CreateNpcShip(CContentNpcShipParams const* params, unsigned int dockTarget,
                               CContentNpcShip** outShip)
{
    CContentNpcShipParams copy(*params);
    copy.System = this;

    if (IsSetID(dockTarget))
    {
        // 1 while ships wait in the queue.
        return QueueDockLaunch(&copy, dockTarget, outShip) ? 1 : 0;
    }

    CContentNpcShip* ship = new CContentNpcShip(&copy);
    if (outShip != nullptr)
        *outShip = ship;
    m_SpaceObjs.push_back(ship);
    unsigned int const controller = 0;
    CContentNpcShip* msgShip = ship;
    pub::Controller::_SendMessage(controller, pub::Controller::Message::NPC_SHIP_CREATED, &msgShip);
    return 0;
}

// Retail: 0x06f73810
int CSystemInfo::CreateNpcShips(std::list<CContentNpcShipParams> const* paramsList,
                                unsigned int dockTarget, std::list<CContentNpcShip*>* outShips)
{
    CContentNpcShip* ship = nullptr;
    for (CContentNpcShipParams const& params : *paramsList)
    {
        int const result = CreateNpcShip(&params, dockTarget, &ship);
        // Only SpacePop gives up after a failed ship.
        if (result != 0 && params.ControllerID == g_SpacePopControllerID)
            return result;
        if (outShips != nullptr && ship != nullptr)
            outShips->push_back(ship);
    }
    return 0;
}

// Retail: 0x06f738c0
void CSystemInfo::AddJumpingInSpaceObj(CContentSpaceObj* object, unsigned int gateID)
{
    m_SpaceObjs.push_back(object);
    object->SetSystem(this);
    unsigned int const shipID = object->SpaceObjID;
    pub::SpaceObj::JumpIn(shipID, gateID);
}

// All objects of the list are NPC ships.
// Retail: 0x06f73bb0
void CSystemInfo::SetNpcShipsCommEnabled(bool enabled)
{
    bool const value = !enabled;
    for (CContentSpaceObj* object : m_SpaceObjs)
        static_cast<CContentNpcShip*>(object)->SetCommMuted(value);
}

// Helpers local to this file.
namespace
{
    constexpr double NPC_REFILL_LIFETIME = -1.0;
    constexpr double NPC_MAX_DECAY_RATE = 15.0;
    constexpr float NPC_LANE_SEGMENT_RADIUS = 2500.0f;
    constexpr double NPC_DECAY_RATE_PER_METRE = 0.01;

    float s_NpcPersistDistanceSp = 2500.0f;
    float s_NpcPersistDistanceMp = 6500.0f;
    float s_NpcLaneEndPersistDistanceSp = 4000.0f;
    float s_NpcLaneEndPersistDistanceMp = 4000.0f;

    const DecompExtended::Key NPC_LIFE_KEYS[] = {
        DecompExtended::Float("NpcLife", "persist_distance_sp", &s_NpcPersistDistanceSp, 2500.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "In single player, NPC lifetimes stop counting "
                            "down within this radius of the player. Outside "
                            "it, the countdown accelerates with distance.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcLife", "persist_distance_mp", &s_NpcPersistDistanceMp, 6500.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "In multiplayer, NPC lifetimes stop counting "
                            "down within this radius of any player. Outside "
                            "it, the countdown accelerates with distance.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcLife", "lane_end_persist_distance_sp",
                            &s_NpcLaneEndPersistDistanceSp, 4000.0f, DecompExtended::SIDE_SERVER,
                            "m",
                            "Keep NPCs alive within this radius of the exit ring while "
                            "the player travels through the trade lane in single player.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcLife", "lane_end_persist_distance_mp",
                            &s_NpcLaneEndPersistDistanceMp, 4000.0f, DecompExtended::SIDE_SERVER,
                            "m",
                            "Keep NPCs alive within this radius of the exit ring while "
                            "any player travels through the trade lane in multiplayer.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_NpcLifeKeysRegistration(NPC_LIFE_KEYS);
} // namespace

// Seconds of lifetime used per second; negative to give the ship its whole lifetime back. In
// single player a distant ship also stays while the player can see it.
// Retail: 0x06f73bf0
double CSystemInfo::GetNpcShipLifeRate(CContentNpcShip* ship)
{
    if (ship->IsInTradeLane())
        return NPC_REFILL_LIFETIME;

    bool const singlePlayer = pub::SinglePlayer();
    float const persistDistance = singlePlayer ? s_NpcPersistDistanceSp : s_NpcPersistDistanceMp;
    Vector position;
    ship->GetPosition(&position);
    float distanceSq;
    if (IsPlayerShipNear(&position, &persistDistance, &distanceSq))
        return NPC_REFILL_LIFETIME;

    if (singlePlayer)
    {
        float const coneAngle = 70.0f;
        float const maxDistance = 4000.0f;
        ship->GetPosition(&position);
        if (IsSeenByPlayerShip(&position, &maxDistance, &coneAngle))
            return NPC_REFILL_LIFETIME;
    }

    float const laneEndRadius = singlePlayer ? s_NpcLaneEndPersistDistanceSp : s_NpcLaneEndPersistDistanceMp;
    ship->GetPosition(&position);
    if (IsNearPlayerTradeLaneEndRing(&position, &laneEndRadius))
        return NPC_REFILL_LIFETIME;

    ship->GetPosition(&position);
    if (IsNearPlayerTradeLaneSegment(&position, &NPC_LANE_SEGMENT_RADIUS))
        return NPC_REFILL_LIFETIME;

    // -1 when no player has a ship in this system.
    if (!(distanceSq > persistDistance * persistDistance))
        return NPC_MAX_DECAY_RATE;

    // One second more for each 100 m.
    double const rate =
        (std::sqrt((double)distanceSq) - persistDistance) * NPC_DECAY_RATE_PER_METRE + 1.0;
    return rate > NPC_MAX_DECAY_RATE ? NPC_MAX_DECAY_RATE : rate;
}

// Destruction changes the list, so the ids are collected first.
// Retail: 0x06f73dd0
void CSystemInfo::DestroyFlaggedObjectsAwayFromPlayers()
{
    if (m_DeferredDestroyObjects.empty())
        return;

    std::vector<unsigned int> awayIDs;
    float const radius = 10000.0f;
    for (unsigned int objectID : m_DeferredDestroyObjects)
    {
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(objectID, position, orientation);
        float distanceSq;
        if (!IsPlayerShipNear(&position, &radius, &distanceSq))
            awayIDs.insert(awayIDs.end(), 1, objectID);
    }

    for (unsigned int objectID : awayIDs)
    {
        pub::SpaceObj::Destroy(objectID, DESTROY_VANISH);
        RemoveMissionObject(objectID);
    }
}

// Helpers local to this file.
namespace
{
    // The first lifetime can be longer than Longevity, so it is not cut.
    void RefillNpcLife(CContentNpcShip* ship)
    {
        if (ship->LifeTime < ship->Longevity)
            ship->LifeTime = ship->Longevity;
    }

    bool IsTargetedByPlayerShip(std::vector<CContentPlayerState*> const& players,
                                unsigned int shipID)
    {
        for (CContentPlayerState* player : players)
        {
            CContentPlayerShip* playerShip = player->GetShipObject();
            if (playerShip == nullptr)
                continue;
            unsigned int const playerShipID = playerShip->SpaceObjID;
            unsigned int targetID = 0;
            pub::SpaceObj::GetTarget(playerShipID, targetID);
            if (targetID == shipID)
                return true;
        }
        return false;
    }
} // namespace

// A formation ends with its leader. Destruction changes the list, so the ships are collected
// first.
// Retail: 0x06f73fa0
void CSystemInfo::UpdateNpcShipLives(float deltaTime)
{
    if (m_SpaceObjs.empty())
        return;

    std::list<CContentSpaceObj*> expired;
    for (CContentSpaceObj* object : m_SpaceObjs)
    {
        CContentNpcShip* ship = static_cast<CContentNpcShip*>(object);

        if (ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID)
        {
            RefillNpcLife(ship);
            continue;
        }
        if (ship->Longevity == NO_LONGEVITY)
            continue;

        double const elapsedLife = GetNpcShipLifeRate(ship) * deltaTime;
        if (elapsedLife < 0.0)
        {
            RefillNpcLife(ship);
            continue;
        }
        if (!(ship->LifeTime >= 0.0f))
            continue;
        ship->LifeTime = (float)((double)ship->LifeTime - (float)elapsedLife);
        if (!(ship->LifeTime < 0.0f))
            continue;
        ship->LifeTime = 0.0f;

        if (pub::SinglePlayer() && IsTargetedByPlayerShip(m_Players, ship->SpaceObjID))
            continue;

        if (ship->GetFormationID() == NO_FORMATION_ID)
        {
            expired.push_back(ship);
            continue;
        }

        // A player in the formation keeps it, and in single player also a player who has a ship
        // of the formation as his target.
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, ship->GetFormationID());
        bool keep = false;
        for (CContentShipBase* member : members)
        {
            unsigned int const memberID = member->SpaceObjID;
            if (FindContentPlayerStateByShip(&memberID) != nullptr)
            {
                keep = true;
                break;
            }
            if (pub::SinglePlayer() && IsTargetedByPlayerShip(m_Players, memberID))
            {
                keep = true;
                break;
            }
        }
        if (!keep)
        {
            for (CContentShipBase* member : members)
                expired.push_back(member);
        }
    }

    for (CContentSpaceObj* ship : expired)
        ship->DestroySpaceObj();
}

// Retail: 0x06f72cb0
SystemZone* CSystemInfo::FindZone(unsigned int zoneID)
{
    std::map<unsigned int, SystemZone*>::iterator it = m_ZoneByID.find(zoneID);
    if (it == m_ZoneByID.end())
        return nullptr;
    return it->second;
}

// Retail: 0x06f72d10
SystemZone* CSystemInfo::FindSmallestZoneAt(Vector const* position)
{
    unsigned int const ZONE_LIMIT = 8;
    unsigned int zoneIDs[ZONE_LIMIT];
    unsigned int count;
    SystemZone* best = nullptr;
    float bestRadius = FLT_MAX;
    pub::System::InZones(m_SystemID, *position, 0.0f, zoneIDs, ZONE_LIMIT, count);
    for (unsigned int index = 0; index < count; ++index)
    {
        std::map<unsigned int, SystemZone*>::iterator it = m_ZoneByID.find(zoneIDs[index]);
        if (it == m_ZoneByID.end())
            continue;
        SystemZone* zone = it->second;
        if (zone == nullptr)
            continue;
        float radius = pub::Zone::GetRadius(zone->ZoneID);
        if (radius < bestRadius)
        {
            bestRadius = radius;
            best = zone;
        }
    }
    return best;
}

// Retail: 0x06f78ef0
bool CSystemInfo::GetEncounterParameters(unsigned int id, EncounterParameters* out)
{
    if (m_EncounterParameters == nullptr)
        return false;
    std::map<unsigned int, EncounterParameters*>::const_iterator const entry =
        m_EncounterParameters->find(id);
    if (entry == m_EncounterParameters->end() || entry->second == nullptr)
        return false;
    EncounterParameters const found = *entry->second;
    out->m_Nickname = found.m_Nickname;
    out->m_SystemID = found.m_SystemID;
    out->m_ZoneID = found.m_ZoneID;
    out->m_RerollInterval = found.m_RerollInterval;
    out->m_LastRerollTime = found.m_LastRerollTime;
    out->m_Difficulty = found.m_Difficulty;
    out->m_Permutations.clear();
    out->m_Permutations.reserve(found.m_Permutations.size());
    for (EncounterPermutation const& permutation : found.m_Permutations)
    {
        EncounterPermutation const copy(permutation);
        out->m_Permutations.insert(out->m_Permutations.end(), copy);
    }
    out->m_CurrentPermutation = found.m_CurrentPermutation;
    out->m_Formations = found.m_Formations;
    out->Factions.Items.clear();
    out->Factions.Items.reserve(found.Factions.Items.size());
    for (std::pair<unsigned int, float> const& faction : found.Factions.Items)
        out->Factions.Items.insert(out->Factions.Items.end(), faction);
    return true;
}

// Helpers local to this file.
namespace
{
    bool PathLabelLess(ZonePathLabel const& a, ZonePathLabel const& b)
    {
        return a.Label.ID < b.Label.ID;
    }
} // namespace

// Retail: 0x06f76380
int CSystemInfo::BuildPatrolPaths(std::vector<ZonePathLabel>* labels)
{
    // Vc6Sort gives zones with the same label the same order as Freelancer 1.1; the order
    // decides how the path runs.
    Vc6Sort::Sort(labels->data(), labels->data() + labels->size(), PathLabelLess);

    m_Paths.clear();

    while (!labels->empty())
    {
        ZonePathLabel* const begin = labels->data();
        ZonePathLabel* const end = begin + labels->size();
        ZonePathLabel* first = begin;
        ZonePathLabel* last = begin;
        while (last != end && last->Label.ID == first->Label.ID)
            ++last;

        {
            PatrolPath path(&first, &last, this);
            m_Paths.insert(m_Paths.end(), path);
        }
        labels->erase(labels->begin() + (first - begin), labels->begin() + (last - begin));
    }

    for (PatrolPath& path : m_Paths)
    {
        std::vector<unsigned int> pathZoneIDs;
        path.GetZoneIDs(&pathZoneIDs);
        for (unsigned int zoneID : pathZoneIDs)
        {
            std::map<unsigned int, SystemZone*>::iterator found = m_ZoneByID.find(zoneID);
            SystemZone* zone = (found != m_ZoneByID.end()) ? found->second : nullptr;
            zone->SetPath(&path);
        }
    }

    unsigned int const OBJECT_LIMIT = 32;
    unsigned int objectIDs[OBJECT_LIMIT];
    Vector origin = {0.0f, 0.0f, 0.0f};
    unsigned int objectCount;
    pub::System::ScanObjects(m_SystemID, objectIDs, OBJECT_LIMIT, origin, -1.0f,
                             OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_STATION | OBJ_AIRLOCK_GATE |
                             OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING, objectCount);

    float const radius = (float)std::sqrt((double)g_PatrolPathObjectDistanceSq);

    for (unsigned int objectIndex = 0; objectIndex < objectCount; ++objectIndex)
    {
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(objectIDs[objectIndex], position, orientation);
        unsigned int const ZONE_LIMIT = 75;
        unsigned int zoneIDs[ZONE_LIMIT];
        unsigned int zoneCount;
        pub::System::InZones(m_SystemID, position, radius, zoneIDs, ZONE_LIMIT, zoneCount);

        std::vector<PatrolPath*> nearPaths;
        for (unsigned int zoneIndex = 0; zoneIndex < zoneCount; ++zoneIndex)
        {
            std::map<unsigned int, SystemZone*>::iterator found = m_ZoneByID.find(zoneIDs[zoneIndex]);
            if (found == m_ZoneByID.end())
                continue;
            SystemZone* zone = found->second;
            if (zone == nullptr || zone->Path == nullptr)
                continue;
            PatrolPath* path = zone->GetPath();
            bool known = false;
            for (PatrolPath* nearPath : nearPaths)
            {
                if (nearPath == path)
                {
                    known = true;
                    break;
                }
            }
            if (!known)
                nearPaths.insert(nearPaths.end(), path);
        }

        for (PatrolPath* nearPath : nearPaths)
            nearPath->RegisterObject(objectIDs[objectIndex], &position);
    }

    return (int)m_Paths.size();
}

// Retail: 0x06f611a0
double __cdecl DistanceSquaredToSegment(Vector const* point, Vector const* start,
                                        Vector const* end, Vector* outClosest)
{
    float const toPointX = point->x - start->x;
    float const toPointY = point->y - start->y;
    float const toPointZ = point->z - start->z;
    float const alongX = end->x - start->x;
    float const alongY = end->y - start->y;
    float const alongZ = end->z - start->z;

    double const dot = (double)alongZ * toPointZ
                     + (double)alongY * toPointY
                     + (double)alongX * toPointX;
    double const lengthSquared = (double)alongZ * alongZ
                               + (double)alongY * alongY
                               + (double)alongX * alongX;
    double const fraction = dot / lengthSquared;
    float const storedFraction = (float)fraction;

    bool interpolated = false;
    if (fraction > 1.0)
    {
        *outClosest = *end;
    }
    else if (storedFraction < 0.0f)
    {
        *outClosest = *start;
    }
    else
    {
        float const scaledZ = (float)((double)alongZ * storedFraction);
        outClosest->x = (float)((double)alongX * storedFraction + start->x);
        outClosest->y = (float)((double)alongY * storedFraction + start->y);
        outClosest->z = scaledZ + start->z;
        interpolated = true;
    }

    if (!interpolated)
    {
        float const offsetX = point->x - outClosest->x;
        float const offsetY = point->y - outClosest->y;
        float const offsetZ = point->z - outClosest->z;
        return (double)offsetZ * offsetZ + (double)offsetY * offsetY
             + (double)offsetX * offsetX;
    }

    double const offsetX = (double)point->x - outClosest->x;
    double const offsetY = (double)point->y - outClosest->y;
    double const offsetZ = (double)point->z - outClosest->z;
    return offsetZ * offsetZ + offsetY * offsetY + offsetX * offsetX;
}

// Helpers local to this file.
namespace
{
    float ReciprocalSqrtGuess(float value)
    {
        int const guessBits = 0x5f3759df - (BitCast<int>(value) >> 1);
        return BitCast<float>(guessBits);
    }
} // namespace

// Retail: 0x06f672d0
bool __cdecl IsPointInViewCone(Vector const* point, SpaceObjPlacement const* viewer,
                               float const* maxDistance, float const* coneAngle)
{
    double const deltaX = (double)point->x - viewer->Position.x;
    float const deltaY = (float)((double)point->y - viewer->Position.y);
    double const deltaZWide = (double)point->z - viewer->Position.z;
    float const deltaZ = (float)deltaZWide;
    double const lengthSq = deltaZWide * deltaZ + (double)deltaY * deltaY
                          + deltaX * deltaX;
    float const storedLengthSq = (float)lengthSq;

    float const lengthGuess = ReciprocalSqrtGuess(storedLengthSq);
    double const length = (1.5 - (double)lengthGuess * lengthGuess * lengthSq * 0.5)
                        * lengthGuess * lengthSq;
    if (!(length <= *maxDistance))
        return false;

    // The view direction is the negative z axis.
    double const forwardX = -viewer->Orientation.e[0][2];
    double const forwardY = -viewer->Orientation.e[1][2];
    double const forwardZ = -viewer->Orientation.e[2][2];
    double const forwardSq = forwardZ * forwardZ + forwardY * forwardY + forwardX * forwardX;
    float const forwardGuess = ReciprocalSqrtGuess((float)forwardSq);
    double const lengthSqRounded = storedLengthSq;
    float const lengthGuess2 = ReciprocalSqrtGuess(storedLengthSq);

    double const dot = forwardZ * deltaZ + forwardY * deltaY + forwardX * deltaX;
    double const forwardStep = 1.5 - (double)forwardGuess * forwardGuess * forwardSq * 0.5;
    double const lengthStep = 1.5 - (double)lengthGuess2 * lengthGuess2
                                    * lengthSqRounded * 0.5;
    double const norms = forwardStep * lengthStep * lengthGuess2 * lengthSqRounded
                       * forwardGuess * forwardSq;
    double const cosToPoint = dot / norms;

    double const cosHalfAngle = std::cos((double)(*coneAngle) * 0.5
                                         * (double)DEGREES_TO_RADIANS_FLOAT);
    return cosHalfAngle <= cosToPoint;
}

// Retail: 0x06f72930
int CSystemInfo::SendComm(unsigned int senderID, unsigned int targetID, unsigned int textID,
                          unsigned int voiceID, unsigned int captionIDs,
                          Costume const* commCostume, float duration)
{
    int textCount = 1;
    return SendSpaceComm(senderID, targetID, &textID, &textCount, voiceID, captionIDs,
                         commCostume, 0, duration, true);
}

// Retail: 0x06f60dd0
int __cdecl SendSpaceComm(unsigned int senderID, unsigned int targetID,
                          unsigned int* textIDs, int const* textCount, unsigned int voiceID,
                          unsigned int captionIDs, Costume const* commCostume, unsigned int permutationIDs,
                          float duration, bool interrupt)
{
    return pub::SpaceObj::SendComm(senderID, targetID, voiceID, commCostume, captionIDs,
                                   textIDs, *textCount, permutationIDs, duration, interrupt);
}

// Retail: 0x06f75f20
std::map<unsigned int, CSystemInfo>* __cdecl GetSystemInfos()
{
    return &g_SystemInfos;
}

// Retail: 0x06f75f30
CSystemInfo* __cdecl FindSystemInfo(unsigned int const* systemID)
{
    std::map<unsigned int, CSystemInfo>::iterator it = g_SystemInfos.find(*systemID);
    if (it == g_SystemInfos.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06f75f80
void __cdecl BuildSystemInfos()
{
    unsigned int systemID = 0;
    if (!pub::NextSystemID(systemID))
        return;
    do
    {
        CSystemInfo info(&systemID);
        std::pair<unsigned int const, CSystemInfo> entry(systemID, info);
        g_SystemInfos.insert(entry);
    } while (pub::NextSystemID(systemID));
}

// Retail: 0x06f76140
void __cdecl ClearSystemInfos()
{
    g_SystemInfos.clear();
}

// Reads nothing from the [DynSysInfo] sections of the saved game.
// Retail: 0x06f76200
void __cdecl LoadDynSysInfo(INIReader* reader)
{
    g_SystemInfos.clear();
    BuildSystemInfos();
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("DynSysInfo"))
            continue;
        while (reader->ReadValue())
        {
            if (!reader->IsValue("nickname"))
                continue;

            unsigned int systemID;
            pub::GetSystemID(systemID, reader->GetValueString());
            break;
        }
    }
}

// Does nothing.
// Retail: 0x06f76350
void __cdecl VisitSystemInfos()
{
}

// Retail: 0x06f73ac0
unsigned int CSystemInfo::FindObjectIDByName(FixedString<0x30> const* name, unsigned int controllerID)
{
    if (name->Length == 0)
        return 0;

    if (strcmp(name->Data, "Player") == 0)
    {
        CContentPlayerState* state = FindContentPlayerStateByLiveMission(&controllerID);
        if (state == nullptr)
        {
            if (!pub::SinglePlayer())
                return 0;
            state = GetFirstContentPlayerState();
            if (state == nullptr)
                return 0;
        }
        CContentPlayerShip* ship = state->GetShipObject();
        if (ship == nullptr)
            return 0;
        return ship->SpaceObjID;
    }

    for (CContentSpaceObj* object : m_SpaceObjs)
    {
        if (*name == object->Nickname.Data && object != nullptr)
            return object->SpaceObjID;
    }

    unsigned int id = pub::GetNicknameID(name->Data);
    if (!IsSpaceObjTypeSet(id))
        id = 0;
    return id;
}

// Constants local to this file.
namespace
{
    // For a ship that does not exist yet.
    unsigned int const NO_DOCKING_SHIP_ID = 0;
} // namespace

// Retail: 0x06f72380
int CSystemInfo::CollectDockTargets(std::vector<unsigned int> const* classIDs, int const* shipRep,
                                    unsigned int const* group, unsigned int const* excludeID,
                                    Vector const* position, float range,
                                    unsigned int const* typeMask, std::vector<unsigned int>* out)
{
    unsigned int const OBJECT_LIMIT = 32;
    unsigned int ids[OBJECT_LIMIT];
    unsigned int count;
    pub::System::ScanObjects(m_SystemID, ids, OBJECT_LIMIT, *position, range, *typeMask, count);
    for (unsigned int index = 0; index < count; ++index)
    {
        unsigned int const* id = &ids[index];
        if (*id == *excludeID)
            continue;
        if (IsContentNpcGateLocked(id))
            continue;
        unsigned int type;
        pub::SpaceObj::GetType(*id, type);
        if (!CanUseDockTarget(classIDs, shipRep, group, &NO_DOCKING_SHIP_ID, id))
            continue;
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
        {
            unsigned int const ownerGroup = *shipRep != -1 ? (unsigned int)(*shipRep)
                                                           : *group;
            if (!IsGroupAtDockBase(&ownerGroup, id))
                continue;
            unsigned int dockingTarget;
            pub::SpaceObj::GetDockingTarget(*id, dockingTarget);
            if (dockingTarget == 0)
                continue;
        }
        out->push_back(*id);
    }
    return (int)out->size();
}

// Retail: 0x06f724f0
unsigned int CSystemInfo::PickDockTarget(std::vector<unsigned int> const* classIDs,
                                         int const* shipRep, unsigned int const* group,
                                         unsigned int const* excludeID, Vector const* position,
                                         float range, unsigned int const* typeMask)
{
    std::vector<unsigned int> targets;
    CollectDockTargets(classIDs, shipRep, group, excludeID, position, range, typeMask, &targets);
    if (targets.empty())
        return 0;
    return targets[RandomIndex((int)targets.size())];
}

// Retail: 0x06f725c0
unsigned int CSystemInfo::PickPathDockTarget(std::vector<unsigned int> const* classIDs,
                                             int const* shipRep, unsigned int const* group,
                                             unsigned int const* excludeID, PatrolPath* path,
                                             int first, int last, float minDistanceSq,
                                             unsigned int const* typeMask)
{
    std::vector<PatrolPathObject> objects;
    path->FindObjectsInRange(&objects, first, last, *typeMask);
    std::vector<unsigned int> candidates;
    candidates.reserve(objects.size());
    for (PatrolPathObject const& object : objects)
    {
        unsigned int const id = object.ObjectID;
        if (id == *excludeID)
            continue;
        double distanceSq = 0.0;
        if (*excludeID != 0)
        {
            Vector excludePosition;
            Vector objectPosition;
            Matrix orientation;
            pub::SpaceObj::GetLocation(*excludeID, excludePosition, orientation);
            pub::SpaceObj::GetLocation(id, objectPosition, orientation);
            Vector const delta = SubtractVectors(objectPosition, excludePosition);
            distanceSq = ((double)delta.z * delta.z +
                          (double)delta.y * delta.y) +
                         (double)delta.x * delta.x;
        }
        if (!(distanceSq >= (double)minDistanceSq))
            continue;
        if (IsContentNpcGateLocked(&id))
            continue;
        unsigned int type;
        pub::SpaceObj::GetType(id, type);
        if (!CanUseDockTarget(classIDs, shipRep, group, &NO_DOCKING_SHIP_ID, &id))
            continue;
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
        {
            unsigned int const ownerGroup = *shipRep != -1 ? (unsigned int)(*shipRep)
                                                           : *group;
            if (!IsGroupAtDockBase(&ownerGroup, &id))
                continue;
        }
        candidates.push_back(id);
    }
    if (candidates.empty())
        return 0;
    return candidates[RandomIndex((int)candidates.size())];
}
