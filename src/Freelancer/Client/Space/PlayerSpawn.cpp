// Creates the player's ship, and holds its ids, the waypoints and the answer to a mission offer.
//
// Retail: freelancer.exe, the player ship spawn and space-connect prelude.

#include "PlayerSpawn.h"
#include "Space/Objects/ClientObjDB.h"

#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Space/Effects/ClientFuse.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Interface/LoadingScreen.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Space/Effects/GateTunnel.h"
#include "Network/LoginMgr.h"
#include "Interface/KeyMap.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNModal.h"
#include "Network/ServerConnect.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Environment/StarSys.h"
#include "Space/PlayerBehavior.h"
#include "Common/IBehaviorManager.h"
#include "Common/PlayerStartStates.h"

#include <cstddef>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <windows.h>

// Helpers local to this file.
namespace
{
    WorldObjectID s_PlayerCharacterID = NO_OBJECT_ID;
    GameClientID s_PlayerConnectionID = NO_CLIENT_ID;
    WorldObjectID s_PlayerShipID = NO_OBJECT_ID;
    BaseWatcher s_PlayerShipWatcher;
    bool s_PlayerLaunchAcknowledged = false;

    const int MAX_PLAYER_WAYPOINTS = 99;
    std::vector<PlayerWaypointRecord> s_PlayerWaypoints;
    WorldObjectID s_PlayerWaypointTailTag = NO_OBJECT_ID;

    constexpr int BEST_PATH_REQUEST_POINTS = 2;

    bool s_MissionOfferAnswered = false;
    GameClientID s_MissionOfferAcceptorID = NO_CLIENT_ID;
    GFScriptSequence* s_MissionOfferSequence = nullptr;
} // namespace

// Retail: 0x004c4690
int GetPlayerWaypointCount()
{
    return (int)s_PlayerWaypoints.size();
}

// Retail: 0x004c46a0
PlayerWaypointRecord* GetPlayerWaypoint(int index)
{
    if (index < 0 || index >= GetPlayerWaypointCount())
        return nullptr;
    return &s_PlayerWaypoints[index];
}

// Retail: 0x004c46c0
void ResetPlayerWaypoints()
{
    if (!s_PlayerWaypoints.empty())
    {
        s_PlayerWaypoints.clear();
        CHUD_Waypoint::OnPlayerWaypointsCleared();
    }
}

// Retail: 0x004c46e0
void RemovePlayerWaypoint(int index)
{
    if (index < 0 || index >= GetPlayerWaypointCount())
        return;
    s_PlayerWaypoints.erase(s_PlayerWaypoints.begin() + index);
}

// Retail: 0x004c4750
int GetPlayerWaypointMaxID()
{
    int maxID = 0;
    for (PlayerWaypointRecord const& record : s_PlayerWaypoints)
    {
        if (record.AutoID > maxID)
            maxID = record.AutoID;
    }
    return maxID;
}

// Retail: 0x004c4ea0
WorldObjectID GetPlayerWaypointTailTag()
{
    return s_PlayerWaypointTailTag;
}

// The id of the object at the destination stays here; the last waypoint of the reply takes it.
// Retail: 0x004c4eb0
void RequestPlayerBestPath(Vector const& from, Vector const& to, WorldObjectID tag, StarSystemID toSystemID)
{
    s_PlayerWaypointTailTag = tag;
    BestPathRequest request;
    memset(&request, 0, sizeof(request));
    request.Header.ClientCookie = (unsigned)GetPlayerRepVibe();
    request.Header.Count = BEST_PATH_REQUEST_POINTS;
    request.From.Position = from;
    request.From.SystemID = GetPlayerStarSystemID();
    request.To.Position = to;
    request.To.SystemID = toSystemID;
    g_Server->RequestBestPath(GetPlayerConnectionID(), reinterpret_cast<unsigned char*>(&request),
                              (int)sizeof(request));
}

// Retail: 0x004c55b0
void ResetMissionOfferAnswer()
{
    s_MissionOfferAnswered = false;
    s_MissionOfferAcceptorID = NO_CLIENT_ID;
    s_MissionOfferSequence = nullptr;
}

void SetMissionOfferAnswer(ContentControllerID missionID, GameClientID acceptorID)
{
    s_MissionOfferAcceptorID = acceptorID;
    s_MissionOfferAnswered = missionID != NO_CONTROLLER_ID;
}

bool IsMissionOfferAnswered()
{
    return s_MissionOfferAnswered;
}

GameClientID GetMissionOfferAcceptorID()
{
    return s_MissionOfferAcceptorID;
}

GFScriptSequence* GetMissionOfferSequence()
{
    return s_MissionOfferSequence;
}

void SetMissionOfferSequence(GFScriptSequence* sequence)
{
    s_MissionOfferSequence = sequence;
}

// False when the list is full. Removed waypoints leave gaps in the ids, so the largest id can
// also reach the limit.
// Retail: 0x004c4780
bool AddPlayerWaypoint(Vector const& pos, StarSystemID systemID, WorldObjectID objectID)
{
    if (GetPlayerWaypointCount() >= MAX_PLAYER_WAYPOINTS)
        return false;
    int const maxID = GetPlayerWaypointMaxID();
    if (maxID >= MAX_PLAYER_WAYPOINTS)
        return false;
    PlayerWaypointRecord record;
    record.Pos = pos;
    record.SystemID = systemID;
    record.ObjectID = objectID;
    record.AutoID = maxID + 1;
    s_PlayerWaypoints.push_back(record);
    return true;
}

// The cargo space of the ship, 0 without a ship.
// Retail: 0x004c4610
float GetPlayerShipHoldSize()
{
    if (GetPlayerShipArchetypeID() == NO_ARCHETYPE_ID)
        return 0.0f;
    Archetype::CShipArchetype const* const shipArch = Archetype::GetShip(GetPlayerShipArchetypeID());
    return shipArch->HoldSize;
}

WorldObjectID GetPlayerCharacterID()
{
    return s_PlayerCharacterID;
}

// Variables local to this file.
namespace
{
    // The answer of the server to RequestCreateShip.
    bool s_PlayerCreateShipResult = false;
    bool s_PlayerCreateShipAnswered = false;
} // namespace

void SetPlayerCreateShipResponse(bool result, WorldObjectID characterID)
{
    s_PlayerCreateShipAnswered = true;
    s_PlayerCreateShipResult = result;
    s_PlayerCharacterID = characterID;
}

void ClearPlayerCreateShipResponse()
{
    s_PlayerCreateShipAnswered = false;
    s_PlayerCreateShipResult = false;
}

bool* GetPlayerCreateShipAnsweredByte()
{
    return &s_PlayerCreateShipAnswered;
}

bool* GetPlayerLaunchAcknowledgedByte()
{
    return &s_PlayerLaunchAcknowledged;
}

// Retail: 0x00548eb0
bool IsPlayerShipID(WorldObjectID id)
{
    if (!IsSetID(id))
    {
        return false;
    }
    return s_PlayerShipID == id;
}

WorldObjectID GetPlayerShipID()
{
    return s_PlayerShipID;
}

GameClientID GetPlayerConnectionID()
{
    return s_PlayerConnectionID;
}

void SetPlayerConnectionID(GameClientID id)
{
    s_PlayerConnectionID = id;
}

CWatchable* GetPlayerShipWatcher()
{
    return const_cast<CWatchable*>(s_PlayerShipWatcher.Target());
}

void ClearPlayerShipWatcher()
{
    if (s_PlayerShipWatcher.Target() != nullptr)
        s_PlayerShipWatcher.Set(nullptr);
}

void SetPlayerLaunchAcknowledged(bool acknowledged)
{
    s_PlayerLaunchAcknowledged = acknowledged;
}

// The ship is registered before the server gets the request to launch it.
// Retail: 0x0054b520
CClientShipGameobj* SpawnPlayerShip()
{
    CClientShipGameobj* const go = new CClientShipGameobj();

    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(GetPlayerShipArchetypeID());
    shipArch->Load();
    go->Create(shipArch);
    shipArch->Release();

    CObject* const obj = go->GetObject();
    CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);

    CShip::CreateParms parms{};

    parms.ID = s_PlayerCharacterID;
    parms.ObjDB = GetClientObjDB();
    parms.OwnerPlayer = s_PlayerConnectionID;

    parms.VibeID = (unsigned)GetPlayerRepVibe();

    unsigned const* const comParts = GetPlayerComCostumeParts();
    parms.SpaceCostume.PartIDs[COSTUME_HEAD] = comParts[COSTUME_HEAD];
    parms.SpaceCostume.PartIDs[COSTUME_BODY] = comParts[COSTUME_BODY];
    parms.SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = comParts[COSTUME_LEFT_HAND];
    parms.SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = comParts[COSTUME_RIGHT_HAND];
    parms.SpaceCostume.AccessoryCount = GetPlayerComCostumeAccessoryCount();
    unsigned const* const comAccessories = GetPlayerComCostumeAccessories();
    for (int index = 0; index < (int)parms.SpaceCostume.AccessoryCount; ++index)
        parms.SpaceCostume.AccessoryIDs[index] = comAccessories[index];

    parms.VoiceID = GetPlayerVoiceID();
    parms.HitPts = GetPlayerHealthScale() * shipArch->HitPts;

    parms.Equipment = EquipDescVector(GetPlayerEquipDescList());
    parms.ArchGroupDescs = GetPlayerCollisionGroupList();

    int const vibeID = GetPlayerRepVibe();
    unsigned rank = 0;
    Reputation::Vibe::GetRank(vibeID, rank);
    parms.Rank = rank;
    ship->Init(parms);

    ship->GetArchetype()->Companion->Load(1);

    Archetype::LoadMountedEquipmentCompanions(&parms.Equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(go->GetIndex());

    go->PostCreateInit();

    ClientObjDB_RegisterGameobj(go, true);

    if (!SinglePlayer())
        ship->EnableCollisionsR(true);

    s_PlayerShipID = s_PlayerCharacterID;

    s_PlayerShipWatcher.Set(static_cast<CWatchable const*>(static_cast<IObjRW*>(go)));

    s_PlayerLaunchAcknowledged = false;
    GetLocalServerInterface()
        ->PlayerLaunch(s_PlayerCharacterID, s_PlayerConnectionID);

    // The new ship starts with the [Player] defaults of auto-level and level camera, but the
    // toggles of the HUD keep their states from the last flight. The ship takes the states of the
    // toggles.
    SetPlayerAutoLevel(PlayerStart::g_AutoLevel);
    IBehaviorManager* const manager = GetBehaviorManager(GetPlayerObjRW());
    if (manager != nullptr)
        manager->UpdateLevelCamera(PlayerStart::g_LevelCamera);

    return go;
}
