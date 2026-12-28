// The orders to a ship in the client: thrust, formation, target, cruise, cargo, requests and trade
// lane. The orders of the player also go to the server.
//
// Retail: freelancer.exe, Client\space\ship.cpp.

#include "ClientShipGameobj.h"

#include "ClientObjDB.h"
#include "Common/CmnMisc.h"
#include "Common/Csys.h"
#include "EngBase/EngBase.h"
#include "GameObjInternal.h"
#include "Interface/EventHandler.h"
#include "Network/ServerConnect.h"
#include "NeuroNet/NNMessaging.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"

namespace
{
    VoiceLineID const SHIP_VOICE_TRADE_LANE_DISRUPTED_ID =
        (VoiceLineID)CreateNicknameID("nnvoice_trade_lane_disrupted");
    VoiceLineID const SHIP_VOICE_DOCK_GRANTED_ID = (VoiceLineID)CreateNicknameID("dock_granted");
    VoiceLineID const SHIP_VOICE_DOCK_DENIED_HOSTILE_ID =
        (VoiceLineID)CreateNicknameID("dock_denied_hostile");
    VoiceLineID const SHIP_VOICE_DOCK_DENIED_LOCKED_ID =
        (VoiceLineID)CreateNicknameID("dock_denied_locked");
    VoiceLineID const SHIP_VOICE_CANNOT_DOCK_ID = (VoiceLineID)CreateNicknameID("cannot_dock");
    VoiceLineID const SHIP_VOICE_WAITING_TO_DOCK_ID = (VoiceLineID)CreateNicknameID("waiting_to_dock");
    VoiceLineID const SHIP_VOICE_DOCK_TOO_FAR_ID = (VoiceLineID)CreateNicknameID("nnv_dock_too_far");
    VoiceLineID const SHIP_VOICE_FORMATION_LOST_ID = (VoiceLineID)CreateNicknameID("nnv_formation_lost");
} // namespace

// Retail: 0x00546640
int CClientShipGameobj::SetThrottle(float throttle)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetThrottle(throttle);
    return 0;
}

// Retail: 0x00546680
int CClientShipGameobj::SetAxisThrottle(Vector const& axisThrottle)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetAxisThrottle(axisThrottle);
    return 0;
}

// Retail: 0x005466c0
int CClientShipGameobj::SetNudgeVec(Vector const& nudgeVec)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetNudgeVec(nudgeVec);
    return 0;
}

// Switches the engine on first.
// Retail: 0x00546700
int CClientShipGameobj::SetStrafeDir(StrafeDir dir)
{
    if (ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->GetStrafeDir() == dir)
        return 0;

    CEquip const* const engine =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
    if (engine != nullptr && !engine->IsActive())
    {
        unsigned short engineID = engine->GetID();
        static_cast<IObjAffect*>(this)->ToggleItem(&engineID, true,
                                                GetPlayerConnectionID());
    }

    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetStrafeDir(dir);
    return 0;
}

// Retail: 0x00547140
FormationRtype CClientShipGameobj::SetFormationLeader(IObjRW const* leader)
{
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->SetFormationLeader(leader);
    return FORMATION_RTYPE_OK;
}

// Retail: 0x005470f0
FormationRtype CClientShipGameobj::SetFormationOffset(Vector const& offset)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->FormationOffset = offset;
    return FORMATION_RTYPE_OK;
}

// Retail: 0x00547190
FormationRtype CClientShipGameobj::AddFormationFollower(IObjRW* follower)
{
    return ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->AddFormationFollower(follower);
}

// Retail: 0x005471c0
FormationRtype CClientShipGameobj::RemoveFormationFollower(IObjRW const* follower)
{
    return ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->RemoveFormationFollower(follower);
}

// A jettison of this client asks the server. The answer of the server removes the cargo and moves
// the bay doors.
// Retail: 0x005467e0
int CClientShipGameobj::JettisonCargo(unsigned short equipID, int count, GameClientID sourceClient)
{
    if (IsLocalRequest(sourceClient))
    {
        JettisonCargoInfo info;
        info.ObjectID = GetID();
        info.ItemID = equipID;
        info.Count = (unsigned int)count;
        GetLocalServerInterface()->JettisonCargo(GetPlayerConnectionID(), info);
        return 0;
    }

    // One more close of the bay doors for each jettison.
    CEquip* const equip =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindByID(equipID);
    CECargo* const cargo = CECargo::Cast(equip);
    if (cargo == nullptr)
        return 0;
    cargo->RemoveFromStack((unsigned)count);
    float const bayTime = (float)ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->OpenBay();
    ++m_BayCloseCount;
    m_BayCloseTimer = (float)(
        ((double)bayTime + CShip::JETTISON_CLEARANCE_TIME) + m_BayCloseTimer);
    return 0;
}

// A new target clears the subtarget. Only a change by this client goes to the server.
// Retail: 0x005468e0
int CClientShipGameobj::SetTarget(IObjRW* target, unsigned short subTarget, GameClientID sourceClient)
{
    bool const local = IsLocalRequest(sourceClient);

    CEqObj* eqObj = GetEqObject();
    CShip* const ship = ObjectCast<CShip>(eqObj, CObject::CLASS_SHIP);

    unsigned short effectiveSub = subTarget;
    if (local)
    {
        if (target != nullptr)
            HUDPostCommand(USER_TARGET_CHANGED, false);
        IObjRW const* current = ship->GetTarget();
        if (current != target)
            effectiveSub = SUBOBJ_ID_NONE;
    }

    if (SinglePlayer() && !local)
        return 0;

    if (ship->GetTarget() == target && ship->GetSubTarget() == effectiveSub)
        return 0;

    ship->SetTarget(target);
    ship->SetSubTarget(effectiveSub);

    if (!local)
        return 0;

    SetTargetInfo info{};
    info.ObjectID = HostObjectID(this);
    info.SubObjID = SUBOBJ_ID_NONE;
    info.TargetObjectID = TargetObjectID(target);
    info.TargetSubObjID = effectiveSub;
    InvokeServerSetTarget(info);
    return 0;
}

// Cruise stops the thrusters. Only a change by this client goes to the server.
// Retail: 0x00546a10
int CClientShipGameobj::ToggleCruise(bool engage, bool instant, GameClientID sourceClient)
{
    bool const local = IsLocalRequest(sourceClient);
    bool changed = false;
    if (SinglePlayer() && !local)
        return OBJ_RESULT_REFUSED;

    CEEngine* const engine = CEEngine::Cast(
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
    if (engine == nullptr)
        return OBJ_RESULT_NOT_FOUND;

    if (engine->IsCruiseEngaged() != engage)
    {
        changed = true;
        if (engage && local)
            static_cast<IObjAffect*>(this)->ToggleThrusters(false,
                                                    GetPlayerConnectionID());
        engine->EngageCruise(engage, instant);
    }

    if (!changed || !local)
        return 0;

    ActivateCruiseInfo info;
    info.ObjectID = GetID();
    info.DisruptCruise = instant;
    info.Activate = engage;
    GetLocalServerInterface()->ActivateCruise(GetPlayerConnectionID(), info);
    return 0;
}

// Refused during cruise. Switches the engine on first. Only a change by this client goes to the
// server.
// Retail: 0x00546b50
int CClientShipGameobj::ToggleThrusters(bool activate, GameClientID sourceClient)
{
    bool const local = IsLocalRequest(sourceClient);
    bool changed = false;
    if (SinglePlayer() && !local)
        return OBJ_RESULT_REFUSED;

    CEquip* const engine =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
    if (engine == nullptr)
        return OBJ_RESULT_REFUSED;
    bool const cruise = static_cast<CEEngine*>(engine)->IsCruiseEngaged();
    bool const engineActive = engine->IsActive();
    if (local)
    {
        if (activate && cruise)
            return OBJ_RESULT_REFUSED;
        if (activate && !engineActive)
        {
            unsigned short engineID = engine->GetID();
            static_cast<IObjAffect*>(this)->ToggleItem(&engineID, true, sourceClient);
        }
    }

    EquipTraverser walk(EQUIP_TYPE_THRUSTER);
    for (;;)
    {
        CEquip* const thruster =
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().Traverse(walk);
        if (thruster == nullptr)
            break;
        if (thruster->IsActive() == activate)
            continue;
        changed = true;
        thruster->Activate(activate);
    }

    if (!changed || !local)
        return 0;

    ActivateThrustersInfo info;
    info.ObjectID = GetID();
    info.Activate = activate;
    GetLocalServerInterface()->ActivateThrusters(GetPlayerConnectionID(), info);
    return 0;
}

// The callback must exist until the answer. A new request replaces it.
// Retail: 0x00546df0
int CClientShipGameobj::RequestEvent(RequestEventType requestType, WorldObjectID const* targetID,
                                WorldObjectID const* secondID, bool noTimeout, CRequestCB* callback)
{
    m_PendingRequestCB = callback;
    WorldObjectID const second = *secondID;
    WorldObjectID const target = *targetID;
    WorldObjectID const selfID = GetID();
    GetLocalServerInterface()->RequestEvent(requestType, selfID, target, second,
                                noTimeout, GetPlayerConnectionID());
    return 0;
}

// Retail: 0x00546e40
int CClientShipGameobj::RequestCancel(RequestEventType requestType, WorldObjectID const* targetID, int unusedValue)
{
    m_PendingRequestCB = nullptr;
    WorldObjectID const target = *targetID;
    WorldObjectID const selfID = GetID();
    GetLocalServerInterface()->RequestCancel(requestType, selfID, target, (unsigned long)unusedValue,
                                 GetPlayerConnectionID());
    return 0;
}

// The ship moves at once; the server hears of it afterwards.
// Retail: 0x00546e90
int CClientShipGameobj::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* secondRing,
                                     bool midLane, float spawnOffset)
{
    if (secondRing == nullptr)
        return -4;

    IObjRW const* const self = static_cast<IObjRW*>(this);
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    if (ship->GoTradelane(entranceRing, secondRing, self, midLane, spawnOffset) != 0)
        return OBJ_RESULT_REFUSED;

    GoTradelaneInfo info;
    info.ObjectID = self->GetID();
    info.TradelaneRing1 = entranceRing->GetID();
    info.TradelaneRing2 = secondRing->GetID();
    info.MidLane = midLane;
    GetLocalServerInterface()->GoTradelane(GetPlayerConnectionID(), info);

    CClientGameobj const* const entranceGo = ClientObjDB_FindObject(entranceRing->GetID(), ClientGameobjKind::SOLAR);
    CClientGameobj const* const secondGo = ClientObjDB_FindObject(secondRing->GetID(), ClientGameobjKind::SOLAR);
    TradeLaneShipGoHandler(this, entranceGo, secondGo);
    return 0;
}

// Retail: 0x00546f80
int CClientShipGameobj::StopTradelane()
{
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->StopTradelane();

    IBehaviorManager* const behavior = static_cast<CEqObj*>(ship)->GetBehaviorInterface();
    BehaviorTradelaneEvent block;
    block.EnteringLane = 0;
    block.ExitRequested = 0;
    block.MidLane = 0;
    block.SpawnOffset = 0.0f;
    block.ShipID = GetID();
    block.EntranceID = ship->GetTradelaneEntranceRing();
    block.ExitID = NO_OBJECT_ID;
    BehaviorManagerEvent event;
    event.EventType = BehaviorManagerEvent::EVENT_TRADELANE;
    event.Data = &block;
    behavior->OnEvent(&event);

    WorldObjectID const exitID = ship->GetTradelaneExitRing();
    WorldObjectID const entranceID = ship->GetTradelaneEntranceRing();
    WorldObjectID const selfID = GetID();
    GetLocalServerInterface()->StopTradelane(GetPlayerConnectionID(), selfID, entranceID, exitID);

    TradeLaneShipStop(this);
    return 0;
}

// Only for the player's ship.
// Retail: 0x00547250
int CClientShipGameobj::PlayShipVoice(ShipVoiceNotice notice)
{
    if (GetPlayerObjRW() != this)
        return 0;
    VoiceLineID lineID = NO_LINE_ID;
    switch (notice)
    {
    case SHIP_VOICE_DOCK_TOO_FAR:
        lineID = SHIP_VOICE_DOCK_TOO_FAR_ID;
        break;
    case SHIP_VOICE_TRADE_LANE_DISRUPTED:
        lineID = SHIP_VOICE_TRADE_LANE_DISRUPTED_ID;
        break;
    case SHIP_VOICE_FORMATION_LOST:
        lineID = SHIP_VOICE_FORMATION_LOST_ID;
        break;
    default:
        return 0;
    }
    if (lineID != NO_LINE_ID)
        NNVoiceEnqueue(lineID, false);
    return 0;
}

// The callback stays while its OnResult returns true.
// Retail: 0x00546d00
void CClientShipGameobj::RequestReturned(RequestEventType requestType, int response, int extra)
{
    if (m_PendingRequestCB == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "stale request detected");
        return;
    }
    if (!m_PendingRequestCB->OnResult(requestType, response, extra))
        m_PendingRequestCB = nullptr;

    if (GetPlayerObjRW() != this)
        return;

    VoiceLineID lineID = NO_LINE_ID;
    if (requestType == REQUEST_EVENT_DOCK)
    {
        switch (response)
        {
        case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
            lineID = SHIP_VOICE_DOCK_DENIED_HOSTILE_ID;
            break;
        case DOCK_HOST_RESPONSE_ACCESS_DENIED:
            lineID = SHIP_VOICE_DOCK_DENIED_LOCKED_ID;
            break;
        case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        case DOCK_HOST_RESPONSE_NO_TERMINAL:
            lineID = SHIP_VOICE_CANNOT_DOCK_ID;
            break;
        case DOCK_HOST_RESPONSE_BUSY:
            lineID = SHIP_VOICE_WAITING_TO_DOCK_ID;
            break;
        case DOCK_HOST_RESPONSE_PROCEED:
            lineID = SHIP_VOICE_DOCK_GRANTED_ID;
            break;
        default:
            return;
        }
    }
    else if (requestType == REQUEST_EVENT_TRADELANE)
    {
        switch (response)
        {
        case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
        case DOCK_HOST_RESPONSE_ACCESS_DENIED:
        case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        case DOCK_HOST_RESPONSE_NO_TERMINAL:
            lineID = SHIP_VOICE_CANNOT_DOCK_ID;
            break;
        case DOCK_HOST_RESPONSE_PROCEED:
            lineID = SHIP_VOICE_DOCK_GRANTED_ID;
            break;
        default:
            return;
        }
    }
    else
    {
        return;
    }
    if (lineID != NO_LINE_ID)
        NNVoiceEnqueue(lineID, false);
}

// Retail: 0x005471f0
int CClientShipGameobj::LaunchComplete(WorldObjectID baseObjID)
{
    WorldObjectID const selfID = GetID();
    GetLocalServerInterface()->LaunchComplete(baseObjID, selfID);
    return 0;
}

// Retail: 0x00547220
int CClientShipGameobj::JumpInComplete(StarSystemID systemID)
{
    WorldObjectID const selfID = GetID();
    GetLocalServerInterface()->JumpInComplete(systemID, selfID);
    return 0;
}
