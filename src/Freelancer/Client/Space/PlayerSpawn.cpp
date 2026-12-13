// The player ship spawn, the space-connect prelude state, the player's waypoint list and the
// mission offer answer state.
//
// The declarations are in PlayerSpawn.h.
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
#include <list>
#include <new>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // Globals touched by the spawn and the space-connect prelude.
    // The ship archetype lives in Player.cpp.
    static unsigned s_PlayerCharacterID = 0;
    static unsigned s_PlayerConnectionID = 0;
    static unsigned s_PlayerShipID = 0;
    // The BaseWatcher on the player's Ship gameobj. SpawnPlayerShip points it at the gameobj it
    // builds; GetPlayerObjRW turns the watched pointer back into the IObjRW.
    static BaseWatcher s_PlayerShipWatcher;
    // See PlayerSpawn.h. A byte, because the wait takes it by address.
    static unsigned char s_PlayerLaunchAcknowledged = 0;

    // The player's 99 waypoint records and the count.
    static const int MAX_PLAYER_WAYPOINTS = 99;
    static PlayerWaypointRecord s_PlayerWaypoints[MAX_PLAYER_WAYPOINTS] = {};
    static int s_PlayerWaypointCount = 0;
    // Read by GetPlayerWaypointTailTag, written only by RequestPlayerBestPath.
    static unsigned s_PlayerWaypointTailTag = 0;

    // The multiplayer group mission-offer answer (PlayerSpawn.h).
    static unsigned s_MissionOfferAnswered = 0;
    static unsigned s_MissionOfferAcceptorID = 0;
    static GFScriptSequence* s_MissionOfferSequence = nullptr;
} // namespace

// Retail: 0x004c4690
int GetPlayerWaypointCount()
{
    return s_PlayerWaypointCount;
}

// Retail: 0x004c46a0
PlayerWaypointRecord* GetPlayerWaypoint(int index)
{
    // Signed compares.
    if (index < 0 || index >= s_PlayerWaypointCount)
        return nullptr;
    return &s_PlayerWaypoints[index];
}

// Retail: 0x004c46c0
void ResetPlayerWaypoints()
{
    // Only a positive count is cleared and notified.
    if (s_PlayerWaypointCount > 0)
    {
        s_PlayerWaypointCount = 0;
        CHUD_Waypoint::OnPlayerWaypointsCleared();
    }
}

// Retail: 0x004c46e0
void RemovePlayerWaypoint(int index)
{
    if (index < 0 || index >= s_PlayerWaypointCount)
        return;
    --s_PlayerWaypointCount;
    for (int slot = index; slot < s_PlayerWaypointCount; ++slot)
        s_PlayerWaypoints[slot] = s_PlayerWaypoints[slot + 1];
}

// Retail: 0x004c4750
int GetPlayerWaypointMaxID()
{
    // Signed compares.
    int maxID = 0;
    for (int slot = 0; slot < s_PlayerWaypointCount; ++slot)
    {
        if (s_PlayerWaypoints[slot].AutoID > maxID)
            maxID = s_PlayerWaypoints[slot].AutoID;
    }
    return maxID;
}

// Retail: 0x004c4ea0
unsigned GetPlayerWaypointTailTag()
{
    return s_PlayerWaypointTailTag;
}

// Keep the destination object ID locally so the reply can tag its last waypoint.
// Retail: 0x004c4eb0
void RequestPlayerBestPath(Vector const& from, Vector const& to, unsigned tag, unsigned toSystemID)
{
    // The request through IServer::RequestBestPath. NoPath and the points' object ids are
    // zero; so is the pad after NoPath, which the original leaves as stack garbage. The server
    // forwards the cookie, both positions and both system ids as the BestPathRequestMessage;
    // the cookie comes back in the reply header.
    s_PlayerWaypointTailTag = tag;
    BestPathRequest request;
    memset(&request, 0, sizeof(request));
    request.Header.ClientCookie = (unsigned)GetPlayerRepVibe();
    request.Header.Count = 2;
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
    s_MissionOfferAnswered = 0;
    s_MissionOfferAcceptorID = 0;
    s_MissionOfferSequence = nullptr;
}

void SetMissionOfferAnswer(unsigned answered, unsigned acceptorID)
{
    // IClientImpl::SendServerMiscObjUpdateMission (inline in the original).
    s_MissionOfferAcceptorID = acceptorID;
    s_MissionOfferAnswered = answered;
}

unsigned GetMissionOfferAnswered()
{
    return s_MissionOfferAnswered;
}

unsigned GetMissionOfferAcceptorID()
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

// Removed waypoints leave gaps. The next ID must still fit the waypoint limit.
// Retail: 0x004c4780
bool AddPlayerWaypoint(Vector const& pos, unsigned systemID, unsigned objectID)
{
    // Refused at MAX_PLAYER_WAYPOINTS records or once the largest AutoID reaches that number.
    if (s_PlayerWaypointCount >= MAX_PLAYER_WAYPOINTS)
        return false;
    int const maxID = GetPlayerWaypointMaxID();
    if (maxID >= MAX_PLAYER_WAYPOINTS)
        return false;
    PlayerWaypointRecord& record = s_PlayerWaypoints[s_PlayerWaypointCount];
    record.Pos = pos;
    record.SystemID = systemID;
    record.ObjectID = objectID;
    record.AutoID = maxID + 1;
    ++s_PlayerWaypointCount;
    return true;
}

// The player ship archetype's HoldSize; used with GetCargoSpaceOccupied to compute remaining
// cargo space.
// Retail: 0x004c4610
float GetPlayerShipHoldSize()
{
    // 0 without a ship archetype id; GetShip is not null-tested.
    if (GetPlayerShipArchetypeID() == 0)
        return 0.0f;
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(GetPlayerShipArchetypeID());
    return shipArch->HoldSize;
}

unsigned GetPlayerCharacterID()
{
    return s_PlayerCharacterID;
}

// Variables local to this file.
namespace
{
    // The server's answer to IServer::RequestCreateShip and "an answer arrived". Written by
    // IClientImpl::SendServerRequestCreateShipResp; the space init clears both after the
    // request and waits on the second.
    unsigned char s_PlayerCreateShipResult = 0;
    unsigned char s_PlayerCreateShipAnswered = 0;
} // namespace

void SetPlayerCreateShipResponse(unsigned char result, unsigned characterID)
{
    // The only writer of s_PlayerCharacterID.
    s_PlayerCreateShipAnswered = 1;
    s_PlayerCreateShipResult = result;
    s_PlayerCharacterID = characterID;
}

void ClearPlayerCreateShipResponse()
{
    s_PlayerCreateShipAnswered = 0;
    s_PlayerCreateShipResult = 0;
}

unsigned char* GetPlayerCreateShipAnsweredByte()
{
    return &s_PlayerCreateShipAnswered;
}

unsigned char* GetPlayerLaunchAcknowledgedByte()
{
    return &s_PlayerLaunchAcknowledged;
}

// Retail: 0x00548eb0
bool IsPlayerShipID(unsigned id)
{
    if ((id & FLIDMaker::ID_VALUE_MASK) == 0)
    {
        return false;
    }
    return s_PlayerShipID == id;
}

unsigned GetPlayerShipID()
{
    return s_PlayerShipID;
}

unsigned GetPlayerConnectionID()
{
    return s_PlayerConnectionID;
}

void SetPlayerConnectionID(unsigned id)
{
    s_PlayerConnectionID = id;
}

CWatchable* GetPlayerShipWatcher()
{
    return const_cast<CWatchable*>(s_PlayerShipWatcher.Target());
}

void ClearPlayerShipWatcher()
{
    // Inline in the SpaceApp ctor.
    if (s_PlayerShipWatcher.Target() != nullptr)
        s_PlayerShipWatcher.Set(nullptr);
}

void SetPlayerLaunchAcknowledged(bool acknowledged)
{
    s_PlayerLaunchAcknowledged = acknowledged ? 1 : 0;
}

// Register the ship and bind the player watcher before asking the server to launch it.
// Retail: 0x0054b520
CClientShipGameobj* SpawnPlayerShip()
{
    // The one caller drops the result.
    CClientShipGameobj* const go = new CClientShipGameobj();

    // As in the original, neither the archetype nor the gameobj is tested.
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(GetPlayerShipArchetypeID());
    shipArch->Load();
    go->Create(shipArch);
    shipArch->Release();

    CObject* const obj = go->GetObject();
    CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);

    // The CSimple head holds its defaults; value-initialisation covers the rest of the
    // original's stores.
    CShip::CreateParms parms{};
    parms.DockingBaseID = 0;

    parms.ID = s_PlayerCharacterID;
    parms.ObjDB = GetClientObjDB();
    parms.OwnerPlayer = s_PlayerConnectionID;

    // The player's reputation vibe.
    parms.VibeID = (unsigned)GetPlayerRepVibe();

    // The player's com costume.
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
    // GetPlayerHealthScale is a health fraction.
    parms.HitPts = GetPlayerHealthScale() * shipArch->HitPts;

    parms.Equipment = EquipDescVector(GetPlayerEquipDescList());
    parms.ArchGroupDescs = GetPlayerCollisionGroupList();

    // GetRank's return value is ignored (it writes the out value on every path).
    int const vibeID = GetPlayerRepVibe();
    unsigned rank = 0;
    Reputation::Vibe::GetRank(vibeID, rank);
    parms.Rank = rank;
    // Not reproduced: the original copies the character's name into the part of the record
    // where CreateParms has the CSolar fields. Only CSolar::Init reads that part, so nothing on
    // this path does.

    ship->Init(parms);

    ship->GetArchetype()->Companion->Load(1);

    Archetype::LoadMountedEquipmentCompanions(&parms.Equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(go->GetIndex());

    go->PostCreateInit();

    // ObjDB bucket + remote-physics block.
    ClientObjDB_RegisterGameobj(go, true);

    if (!SinglePlayer())
        ship->EnableCollisionsR(true);

    s_PlayerShipID = s_PlayerCharacterID;

    s_PlayerShipWatcher.Set(static_cast<CWatchable const*>(static_cast<IObjRW*>(go)));

    // IServer::PlayerLaunch; no null test on the server.
    s_PlayerLaunchAcknowledged = false;
    GetLocalServerInterface()
        ->PlayerLaunch(s_PlayerCharacterID, s_PlayerConnectionID);

    // The new ship starts with the [Player] defaults of auto-level and the level camera, while
    // the HUD's toggles of the two keep their states from the last flight; the ship takes the
    // toggles' states, so that a toggle never shows the opposite of what the ship does.
    SetPlayerAutoLevel(PlayerStart::g_AutoLevel);
    IBehaviorManager* const manager = GetBehaviorManager(GetPlayerObjRW());
    if (manager != nullptr)
        manager->UpdateLevelCamera(PlayerStart::g_LevelCamera);

    return go;
}
