// CStarSystem: docking and launching, changing the system, the messages to the clients, and
// cargo.
//
// Retail: Server.dll, Server\space\StarSys.cpp, class StarSystem.

#include "Server/Pub.h"
#include "Common/GoodList.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Common/Equip.h"
#include "Server/PlayerData.h"
#include "Common/CmnMisc.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "../ServerInternal.h"
#include <vector>
#include <list>
#include <set>
#include "Server/Controller.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Common/FLIDMaker.h"
#include "Common/DecompExtended.h"
#include "X86Math/X86Math.h"

using pub::Controller::Message;
using pub::Controller::SendToAll;

namespace
{
    constexpr float DEFAULT_COMM_DISTANCE = 10000.0f;
    constexpr float JUMP_EXIT_DELAY_SECONDS = 12.0f;
    constexpr float JUMP_IN_DURATION_SECONDS = 0.5f;
} // namespace

// Retail: 0x06d09270
void CStarSystem::SendMineExplosion(const MineExplosion& rec)
{
    MineExplosion local = rec;
    for (CObserver& view : m_Players)
        view.SendMineExplosion(&local);
}

// Not to the owner.
// Retail: 0x06d0b110
void CStarSystem::SendRemoteCargoUpdate(const CSrvGameObject* obj)
{
    for (CObserver& view : m_Players)
    {
        if (obj->OwnerPlayer() != view.GetPlayerID())
            view.SendRemoteCargoUpdate(obj);
    }
}

// Only solars are added.
// Retail: 0x06d0c6d0
void CStarSystem::AddDockingSolar(CSrvGameObject* obj)
{
    if ((obj->GetTypeBits() & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
        return;
    m_DockingSolars.Append(obj);
}

// Retail: 0x06d0c730
void CStarSystem::RemoveDockingSolar(const CSrvGameObject* obj)
{
    m_DockingSolars.Remove(obj);
}

// A gate or jump hole protects the ship of a player during the jump. An AI ship goes later, see
// CSrvShip::Update.
// Retail: 0x06d0c970
void CStarSystem::CompleteDock(CSrvGameObject* shipObj, const CSrvGameObject* dock)
{
    ::CSrvShip* const dockingShip = static_cast< ::CSrvShip*>(shipObj);
    if (dockingShip->DockedObjID != NO_OBJECT_ID)
        return;

    // the AI ships
    for (const CSrvGameObject* const obj : m_Ships)
    {
        if (obj->OwnerPlayer() != NO_CLIENT_ID)
            continue;
        BehaviorLeftSystemEvent departure;
        departure.ShipID = shipObj->GetID();
        departure.GateID = dock->GetID();
        dock->GetType(departure.GateType);
        SendBehaviorEvent(obj->GetCObject(), BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM, &departure);
    }

    pub::Controller::DockCompleteMessage msg;
    msg.ShipID = shipObj->GetID();
    msg.DockID = dock->GetID();
    msg.SystemID = m_SystemInfo->NicknameID;
    SendToAll<Message::DOCK_COMPLETE>(msg);

    for (CObserver& view : m_Players)
    {
        view.OnObjectLeftSystem(shipObj->GetID(), dock->GetID());
    }

    dockingShip->DockedObjID = dock->GetID();

    if (shipObj->OwnerPlayer() != NO_CLIENT_ID)
    {
        if ((dock->GetTypeBits() & OBJ_JUMP_GATE) == 0 && (dock->GetTypeBits() & OBJ_JUMP_HOLE) == 0)
            return;

        shipObj->ProtectFully(INVINCIBILITY_DOCKING);
        return;
    }

    CObject* const raw = shipObj->GetCObject();
    CShip* const cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

    if (SinglePlayer())
    {
        cs->SetJumpedOut(false);
        return;
    }

    cs->EnableCollisionsR(false);
    if ((dock->GetTypeBits() & OBJ_JUMP_GATE) != 0 || (dock->GetTypeBits() & OBJ_JUMP_HOLE) != 0)
        dockingShip->SetDockExitTimer(JUMP_EXIT_DELAY_SECONDS);
    else
        dockingShip->SetDockExitTimer(0.0f);
}

// gateTypeBits says how the ship arrives: out of the tunnel of a jump gate or jump hole, out of an
// airlock, or without either.
// Retail: 0x06d0cc00
void CStarSystem::ArriveShip(CSrvGameObject* obj, unsigned int gateTypeBits, const Vector& pos,
                             const Matrix& orient)
{
    const bool throughTunnel = (gateTypeBits & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) != 0;
    if (obj->OwnerPlayer() == NO_CLIENT_ID)
    {
        CObject* const raw = obj->GetCObject();
        CShip* const cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

        if (throughTunnel)
        {
            // the ship itself, not the gate
            cs->JumpIn(static_cast<IObjRW*>(obj), pos, orient, JUMP_IN_DURATION_SECONDS);
        }
        else if ((gateTypeBits & OBJ_AIRLOCK_GATE) != 0)
        {
            cs->AirlockIn(pos, orient);
        }
    }
    else if (!SinglePlayer() && throughTunnel)
    {
        static_cast< ::CSrvShip*>(obj)->BeginJumpIn();
    }

    PayloadServerSystemSwitchIn record;
    record.ShipID = obj->GetID();
    record.JumpObjTypeBits = gateTypeBits;
    record.Position = pos;
    record.Orientation = MatrixToQuaternion(orient);

    // In multiplayer only the pilot gets it: the clients of the others do not have the ship yet.
    for (CObserver& view : m_Players)
    {
        if (!view.IsObjectVisible(obj))
            continue;
        g_ClientInterface->SendServerSystemSwitchIn(view.GetPlayerID(), record);
    }
}

// The solars that belong to baseID. 0 takes those of every base, and also gates and jump holes
// without a base.
// Retail: 0x06d0cd60
void CStarSystem::CollectDockableSolars(std::list<CSrvGameObject*>& out, UniverseBaseID baseID)
{
    for (CSrvGameObject* const obj : m_Solars)
    {
        const CObject* const cobj = obj->Cobj();
        const CEqObj* eq = ObjectCast<CEqObj>(cobj, CObject::CLASS_SOLAR);
        const UniverseBaseID base = eq->GetDockTarget();
        if (base != NO_BASE_ID)
        {
            if (baseID != NO_BASE_ID && base != baseID)
                continue;
            out.push_back(obj);
            continue;
        }
        const unsigned int bits = eq->GetType();
        if ((bits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != bits)
            continue;
        if (baseID != NO_BASE_ID)
            continue;
        out.push_back(obj);
    }
}

const CSrvGameObject* CStarSystem::FindBaseSolar(UniverseBaseID baseID) const
{
    for (const CSrvGameObject* const obj : m_Solars)
    {
        const CObject* const raw = obj->GetCObject();
        const CEqObj* const eq = ObjectCast<CEqObj>(raw, CObject::CLASS_SOLAR);
        if (eq->GetBase() == baseID)
            return obj;
    }
    return nullptr;
}

CSrvGameObject* CStarSystem::FindGateForArrival(StarSystemID destination) const
{
    CSrvGameObject* first = nullptr;
    for (CSrvGameObject* const obj : m_Solars)
    {
        const CSolar* const solar = ObjectCast<CSolar>(obj->GetCObject(), CObject::CLASS_SOLAR);
        if (solar == nullptr || (obj->GetTypeBits() & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) == 0)
            continue;
        if (solar->GetDestSystem() == destination)
            return obj;
        if (first == nullptr)
            first = obj;
    }
    return first;
}

// Only for AI ships. The ship is protected until LaunchComplete.
// Retail: 0x06d0cee0
void CStarSystem::Launch(CSrvGameObject* shipObj, const CSrvGameObject* dock, int dockPortIndex)
{
    if (shipObj->OwnerPlayer() != NO_CLIENT_ID)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "StarSystem::launch() called on a player!");
        return;
    }

    const CObject* const dockRaw = (dock != nullptr) ? dock->GetCObject() : nullptr;
    const CEqObj* const dockEq = ObjectCast<CEqObj>(dockRaw, CObject::CLASS_EQ_OBJ);

    CObject* const shipRaw = shipObj->GetCObject();
    CShip* const cs = ObjectCast<CShip>(shipRaw, CObject::CLASS_SHIP);

    cs->Launch(static_cast<IObjRW*>(shipObj), dockEq, dockPortIndex);
    static_cast< ::CSrvShip*>(shipObj)->ApplyLaunchInvincibility(dock != nullptr ? dock->GetID() : NO_OBJECT_ID);
}

// Retail: 0x06d0cfa0
void CStarSystem::NotifyObjectLeft(WorldObjectID objID)
{
    for (CSrvGameObject* const ship : m_Ships)
        ship->OnObjectLeftSystem(objID);
    for (CSrvGameObject* const solar : m_Solars)
        solar->OnObjectLeftSystem(objID);
}

// outParms receives the physics state for AddShip.
// Retail: 0x06d0d000
void CStarSystem::RemoveShip(CSrvGameObject* obj, PhySys::CreateParms* outParms)
{
    const GameClientID owner = obj->OwnerPlayer();

    // not to the owner
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == owner)
            continue;
        view.OnObjectDestroyed(obj, DESTROY_VANISH);
    }

    const WorldObjectID objID = obj->GetID();
    Server_LookupCacheForget(objID);

    m_Ships.Remove(obj);
    obj->LeaveSystem(outParms);
}

// parms comes from RemoveShip.
// Retail: 0x06d0d100
void CStarSystem::AddShip(CSrvGameObject* obj, PhySys::CreateParms* parms, const Vector& pos, const Matrix& orient)
{
    parms->SystemID = m_SystemInfo->NicknameID;

    CObject* const object = obj->GetCObject();
    object->SetPosition(pos);
    object->SetOrientation(orient);

    DALib::g_Engine->UpdateInstance(object->GetIndex(), 0, 0.0f);

    obj->EnterSystem(this, parms);

    m_Ships.Append(obj);

    CShip* const cs = ObjectCast<CShip>(object, CObject::CLASS_SHIP);

    CShipCreateInfo info;
    if (cs != nullptr)
        CShipCreateInfoFill(&info, cs);

    for (CObserver& view : m_Players)
    {
        info.MarkedBy = obj->IsMarkedBy(view.GetPlayerID());
        view.CreateShipForPlayer(&info, obj);
    }
}

CSrvGameObject* SystemDockEntry::WatchedObject(const BaseWatcher& watcher)
{
    return static_cast<CSrvGameObject*>(::WatchedObject(watcher));
}

// Keeps the request until the next update. Both objects can be destroyed before that.
// Retail: 0x06d0d370
void CStarSystem::QueueDock(const CSrvGameObject* object, const CSrvGameObject* target,
                            UniverseBaseID baseID, bool land)
{
    SystemDockEntry element;
    element.Object.Set(object);
    element.Target.Set(target);
    element.BaseID = baseID;
    element.Land = land;

    m_DockQueue.push_back(element);
}

// true also when nothing changes. All players hear of a solar, otherwise only those who see the
// object.
// Retail: 0x06d0d8a0
bool CStarSystem::ActivateObject(CSrvGameObject* obj, bool on, unsigned int index)
{
    CSrvEqObj* const eq = dynamic_cast<CSrvEqObj*>(obj);
    if (eq == nullptr)
        return false;

    const ObjActivateResult result = eq->Activate(on, index);

    if (result == OBJ_ACTIVATE_FAILED)
        return false;
    if (result != OBJ_ACTIVATE_CHANGED)
        return true;

    const CObject* solar = obj->Cobject();
    if (solar != nullptr && !IsObjectClass(solar, CObject::CLASS_SOLAR))
        solar = nullptr;

    PayloadServerActivateObject rec;
    rec.ObjectID = obj->GetID();
    rec.Activate = (unsigned char)on;
    rec.ActivateParam = index;

    for (CObserver& view : m_Players)
    {
        if (solar == nullptr && !view.IsObjectVisible(obj))
            continue;
        g_ClientInterface->SendServerActivateObject(view.GetPlayerID(), rec);
    }

    return true;
}

namespace
{
    // [Comm] broadcast_distance of decomp_extended.ini, squared
    float s_CommBroadcastRangeSq = DEFAULT_COMM_DISTANCE * DEFAULT_COMM_DISTANCE;

    const DecompExtended::Key COMM_KEYS[] = {
        DecompExtended::Float("Comm", "broadcast_distance", &s_CommBroadcastRangeSq, DEFAULT_COMM_DISTANCE,
                            DecompExtended::SIDE_SERVER, "m",
                            "Players hear a broadcast up to this distance from its sender.")
            .AtLeast(0.0)
            .Squared(),
    };

    DecompExtended::Registration s_CommKeysRegistration(COMM_KEYS);

    // ship can be null.
    bool IsInCommRange(const CSrvGameObject* ship, const Vector& senderPos)
    {
        if (ship == nullptr)
            return false;
        const Vector& pos = ship->GetPosition();
        const double dx = (double)pos.x - (double)senderPos.x;
        const double dy = (double)pos.y - (double)senderPos.y;
        const double dz = (double)pos.z - (double)senderPos.z;
        return (dz * dz + dx * dx) + dy * dy <= (double)s_CommBroadcastRangeSq;
    }
} // namespace

// The receiver gets it. A broadcast also goes to every player within broadcast_distance of the
// sender. Without a sender everyone gets a broadcast, and in single player every comm.
// Retail: 0x06d0db30
void CStarSystem::SendComm(WorldObjectID senderID, WorldObjectID receiverID, VoiceProfileID voiceID,
                           const Costume& cost, unsigned int captionIDs, const VoiceLineID* textIDs,
                           int textCount, unsigned int permutationIDs, float duration, bool broadcast)
{
    bool noSender = false;
    Vector senderPos = {};
    if (!IsSetID(senderID))
    {
        noSender = true;
    }
    else
    {
        const CSrvGameObject* const sender = FindObject(senderID);
        if (sender == nullptr)
            return;
        senderPos = sender->GetPosition();
    }

    for (CObserver& view : m_Players)
    {
        const GameClientID playerID = view.GetPlayerID();
        if (!g_Players.IsValid(playerID))
            continue;
        const WorldObjectID shipID = g_Players[playerID].ShipObjectID;

        bool hears = receiverID == shipID;
        if (!hears && noSender)
            hears = broadcast || SinglePlayer();
        else if (!hears && broadcast)
            hears = IsInCommRange(FindObject(shipID), senderPos);
        if (!hears)
            continue;

        view.SendComm(senderID, receiverID, voiceID, cost, captionIDs, textIDs, textCount,
                      permutationIDs, duration);
        // only the receiver
        if (!noSender && !broadcast)
            return;
    }
}

GameClientID CStarSystem::ReportTradelane(const pub::Controller::TradelaneMessage& message,
                                          const BehaviorTradelaneEvent& event)
{
    const bool entering = event.EnteringLane != 0;
    GameClientID player = NO_CLIENT_ID;
    for (const CSrvGameObject* const obj : m_Ships)
    {
        if (obj->GetID() == message.ShipID)
        {
            player = obj->OwnerPlayer();
            if (entering)
                SendToAll<Message::TRADELANE_ENTER>(message);
            else
                SendToAll<Message::TRADELANE_EXIT>(message);
            CObject* const raw = obj->GetCObject();
            if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SHIP))
                static_cast<CShip*>(raw)->UseTradelane(entering);
            // An AI ship hears of its own exit, but not of its own entrance.
            if (entering)
                continue;
        }

        if (obj->OwnerPlayer() != NO_CLIENT_ID)
            continue;
        if (!entering && obj->IsDestroyed())
            continue;
        SendBehaviorEvent(obj->GetCObject(), BehaviorManagerEvent::EVENT_TRADELANE, &event);
    }
    return player;
}

// The other AI ships hear of it. The owner of the ship gets no message.
// Retail: 0x06d0df40
void CStarSystem::NotifyGoTradelane(WorldObjectID shipID, WorldObjectID entranceID,
                                     WorldObjectID secondRingID, bool midLane, float spawnOffset)
{
    pub::Controller::TradelaneMessage message;
    message.ShipID = shipID;
    message.EntranceRingID = entranceID;
    message.ExitRingID = secondRingID;
    message.SystemID = m_SystemInfo->NicknameID;

    BehaviorTradelaneEvent event;
    event.EntranceID = entranceID;
    event.MidLane = (unsigned char)midLane;
    event.SpawnOffset = spawnOffset;
    event.ExitRequested = 0;
    event.EnteringLane = 1;
    event.ExitID = secondRingID;
    event.ShipID = shipID;

    const GameClientID player = ReportTradelane(message, event);

    GoTradelaneInfo record = {};
    record.ObjectID = shipID;
    record.TradelaneRing1 = entranceID;
    record.TradelaneRing2 = secondRingID;
    record.MidLane = midLane;
    ForEachViewer(shipID, player, [&](GameClientID playerID)
                  { g_ClientInterface->SendCommonGoTradeLane(playerID, record); });
}

// All AI ships hear of it, here also the ship itself. The owner of the ship gets no message.
// Retail: 0x06d0e120
void CStarSystem::NotifyStopTradelane(WorldObjectID shipID, WorldObjectID entranceID,
                                       WorldObjectID exitID)
{
    pub::Controller::TradelaneMessage message;
    message.ShipID = shipID;
    message.EntranceRingID = entranceID;
    message.ExitRingID = exitID;
    message.SystemID = m_SystemInfo->NicknameID;

    BehaviorTradelaneEvent event;
    event.EntranceID = entranceID;
    event.MidLane = 0;
    event.SpawnOffset = 0.0f;
    event.ExitID = NO_OBJECT_ID;
    event.EnteringLane = 0;
    event.ExitRequested = 0;
    event.ShipID = shipID;

    const GameClientID player = ReportTradelane(message, event);

    ForEachViewer(shipID, player, [&](GameClientID playerID)
                  { g_ClientInterface->SendCommonStopTradeLane(playerID, shipID, entranceID, exitID); });
}

// Not to sourceClient, who has fired.
// Retail: 0x06d0e2e0
void CStarSystem::NotifyFireWeapon(WorldObjectID objID, const std::vector<unsigned short>& equipIDs,
                                    const Vector& target, GameClientID sourceClient)
{
    FireWeaponInfo info;
    info.ObjectID = objID;
    info.TargetPos = target;

    info.Hardpoints = equipIDs;

    ForEachViewer(objID, sourceClient, [&](GameClientID playerID)
                  { g_ClientInterface->SendCommonFireWeapon(playerID, info); });
}

// These functions tell the players who see the object. sourceClient has asked for the change and
// gets no message.

// Retail: 0x06d0e500
void CStarSystem::NotifyActivateEquip(WorldObjectID objID, unsigned short equipID,
                                       bool activate, GameClientID sourceClient)
{
    ActivateEquipInfo record = {};
    record.ObjectID = objID;
    record.EquipID = equipID;
    record.Activate = activate;
    ForEachViewer(objID, sourceClient, [&](GameClientID playerID)
                  { g_ClientInterface->SendCommonActivateEquip(playerID, record); });
}

// Retail: 0x06d0e580
void CStarSystem::NotifyCruise(WorldObjectID objID, bool engage, bool instant,
                               GameClientID sourceClient)
{
    ActivateCruiseInfo record = {};
    record.ObjectID = objID;
    record.Activate = engage;
    record.DisruptCruise = instant;
    ForEachViewer(objID, sourceClient, [&](GameClientID playerID)
                  { g_ClientInterface->SendCommonActivateCruise(playerID, record); });
}

// Retail: 0x06d0e600
void CStarSystem::NotifyThrusters(WorldObjectID objID, bool activate, GameClientID sourceClient)
{
    ActivateThrustersInfo record = {};
    record.ObjectID = objID;
    record.Activate = activate;
    ForEachViewer(objID, sourceClient, [&](GameClientID playerID)
                  { g_ClientInterface->SendCommonActivateThrusters(playerID, record); });
}

// All players hear of the target of a solar.
// Retail: 0x06d0e670
void CStarSystem::NotifySetTarget(WorldObjectID objID, unsigned short subObjID,
                                   const IObjRW* target, unsigned short subTarget,
                                   GameClientID sourceClient)
{
    const CSrvGameObject* const obj = Server_LookupGameObject(objID);
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == sourceClient)
            continue;
        if (obj == nullptr)
            continue;
        unsigned int type = 0;
        obj->GetType(type);
        if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0 && !view.IsObjectVisible(obj))
            continue;
        SetTargetInfo record = {};
        record.ObjectID = objID;
        record.SubObjID = subObjID;
        record.TargetObjectID = (target != nullptr) ? target->GetID() : NO_OBJECT_ID;
        record.TargetSubObjID = subTarget;
        g_ClientInterface->SendCommonSetTarget(view.GetPlayerID(), record);
    }
}

// Retail: 0x06d0e750
void CStarSystem::BroadcastFuse(const ServerBurnFuseInfo& info)
{
    ForEachViewer(info.ObjectID, NO_CLIENT_ID, [&](GameClientID playerID)
                  { g_ClientInterface->SendServerBurnFuse(playerID, info); });
}

// Each player gets only the targets that he sees. An empty list is sent, too.
// Retail: 0x06d0e7a0
void CStarSystem::SendTractorObjects(const GameClientID& skipPlayerID, const TractorObjectsInfo& info)
{
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == skipPlayerID)
            continue;

        if (!view.IsObjectIDVisible(info.ObjectID))
            continue;

        TractorObjectsInfo msg;
        msg.ObjectID = info.ObjectID;
        msg.TractorEquipID = info.TractorEquipID;

        const int count = (int)info.TargetIDs.size();
        for (int index = 0; index < count; ++index)
        {
            if (view.IsObjectIDVisible(info.TargetIDs[index]))
                msg.TargetIDs.push_back(info.TargetIDs[index]);
        }

        g_ClientInterface->SendCommonTractorObjects(view.GetPlayerID(), msg);
    }
}

namespace
{
    // Nothing happens when obj is not the present ship of a player.
    void RemoveFromPlayerEquipment(const CSrvGameObject& obj, unsigned short equipID, int count)
    {
        const GameClientID owner = obj.OwnerPlayer();
        if (g_Players.IsValidShipOwner(owner, obj.GetID()))
            g_Players[owner].RemoveEquipment(equipID, count, /*notify*/false);
    }
} // namespace

// Adds to an existing stack when possible; mission cargo always gets its own. Returns the id of
// the stack, or SUBOBJ_ID_NONE.
// Retail: 0x06d0e8d0
unsigned short CStarSystem::AddCargo(CSrvGameObject* obj, GameArchetypeID archID,
                                     unsigned int count, float health, bool mission)
{
    const CECargo* stack = nullptr;

    if (ArchIsCombinable(archID) && !mission)
    {
        CEqObj* const eqObj = obj->Ceqobj();
        {
            EquipTraverser walk(EQUIP_TYPE_CARGO);
            EquipManager& mgr = eqObj->GetEquipManager();
            while (CEquip* item = mgr.Traverse(walk))
            {
                if (item->EquipArch()->GetID() != archID)
                    continue;

                CECargo* const cargo = CECargo::Cast(item);
                if (cargo != nullptr && cargo->GetCount() != 0)
                {
                    cargo->AddToStack(count, health);
                    stack = cargo;
                }
                else
                {
                    mgr.CleanUp();
                }
                break;
            }
        }
    }

    const GameClientID sessionID = obj->OwnerPlayer();
    const WorldObjectID objID = obj->GetID();
    PlayerSlot* slot = (sessionID != NO_CLIENT_ID) ? PlayerDB_GetPlayer(sessionID) : nullptr;
    if (slot != nullptr && (slot->ClientID == NO_CLIENT_ID || slot->ShipObjectID != objID))
        slot = nullptr;

    if (stack != nullptr)
    {
        if (slot != nullptr)
        {
            slot->AddEquipment(archID, EquipDesc::CARGO_BAY_HP_NAME,
                                (int)count, health, /*equipped*/false,
                                /*mission*/false, /*notify*/false);
        }
    }
    else
    {
        unsigned short equipID;
        if (slot != nullptr)
        {
            equipID = slot->AddEquipment(archID,
                                          EquipDesc::CARGO_BAY_HP_NAME,
                                          (int)count, health, /*equipped*/false,
                                          mission, /*notify*/false);
        }
        else
        {
            // without a player it is an AI ship
            equipID = static_cast<CSrvShip*>(obj)->AllocateEquipID();
        }

        EquipDesc desc;
        desc.SetID(equipID);
        desc.SetArchID(archID);
        desc.SetCount((int)count);
        desc.SetStatus(health);
        desc.Mission = mission;

        CEqObj* const eqObj = obj->Ceqobj();
        if (eqObj->AddItem(desc))
        {
            stack = CECargo::Cast(eqObj->GetEquipManager().FindByID(equipID));
        }
    }

    EquipDesc wire;
    const bool haveDesc = (stack != nullptr) && stack->GetEquipDesc(wire);
    if (haveDesc)
    {
        ForEachViewer(objID, NO_CLIENT_ID, [&](GameClientID playerID)
            { g_ClientInterface->SendServerObjectCargoUpdate(playerID, objID, wire); });
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "StarSys::add_cargo().  Failed to get client cargo description.");
    }

    return (stack != nullptr) ? stack->GetID() : SUBOBJ_ID_NONE;
}

// Retail: 0x06d0ebf0
void CStarSystem::RemoveCargo(const CSrvGameObject* obj, unsigned short equipID, int count)
{
    CEqObj* const eqObj = obj->Ceqobj();
    CEquip* const item = eqObj->GetEquipManager().FindByID(equipID);
    if (item == nullptr)
        return;

    CECargo* const cargo = CECargo::Cast(item);
    if (cargo == nullptr)
        return;
    if (cargo->GetCount() == 0)
        return;

    EquipDesc wire;
    cargo->GetEquipDesc(wire);

    cargo->RemoveFromStack((unsigned)count);

    wire.SetCount((int)cargo->GetCount());
    wire.SetStatus((float)cargo->GetRelativeHealth());

    RemoveFromPlayerEquipment(*obj, equipID, count);

    const WorldObjectID objID = obj->GetID();
    ForEachViewer(objID, NO_CLIENT_ID, [&](GameClientID playerID)
        { g_ClientInterface->SendServerObjectCargoUpdate(playerID, objID, wire); });
}

// The ship takes as many units as space allows; the rest stays in space.
// Retail: 0x06d0ed40
void CStarSystem::TractorLoot(::CSrvLoot* lootObj, CSrvEqObj* ship, unsigned int space, unsigned short tractorID)
{
    CLoot* const cl = lootObj->Cloot();

    const Archetype::CEquipmentArchetype* const contents = cl->ContentsArch();
    const unsigned int units = cl->GetUnits();
    const GameArchetypeID contentsArchID = contents->GetID();
    unsigned int take = space;
    if (take > units)
        take = units;

    // Contents with 0 hit points in the archetype count as undamaged.
    const bool hasHitPts = contents->HitPts != 0.0f;
    float health = 1.0f;

    if (!ArchIsCombinable(contentsArchID))
    {
        if (hasHitPts)
            health = cl->GetContentsHitPts() / contents->HitPts;
    }
    else if (contents->GetClassType() == Archetype::A_CLASS_COMMODITY)
    {
        // The decay counts only when the last unit goes along.
        const Archetype::CCommodityArchetype* const commodityArch =
            static_cast<const Archetype::CCommodityArchetype*>(contents);
        if (commodityArch->GetDecayPerSecond() > 0.0f && take == units && hasHitPts)
        {
            double remaining = (double)cl->GetContentsHitPts() -
                               (double)lootObj->GetDecayAccum();
            // Also true for NaN.
            if (!(remaining > 0.0))
                remaining = 0.0;
            health = (float)(remaining / (double)contents->HitPts);
        }
    }

    const unsigned short subObjID = AddCargo(ship, contentsArchID, take, health, cl->IsLootTemporary());

    LootAcquiredMessage acquired;
    acquired.LootID = lootObj->GetID();
    acquired.ShipID = ship->GetID();
    acquired.GoodID = Arch2Good(contentsArchID);
    acquired.SubObjID = subObjID;
    acquired.Count = take;
    SendToAll<Message::LOOT_ACQUIRED>(acquired);

    PayloadServerItemTractored tractored;
    tractored.LootID = lootObj->GetID();
    tractored.ShipID = ship->GetID();
    tractored.TractorEquipID = tractorID;
    tractored.UnitsTaken = (unsigned short)take;

    ForEachViewer(tractored.ShipID, NO_CLIENT_ID, [&](GameClientID playerID)
        { g_ClientInterface->SendServerItemTractored(playerID, tractored); });

    if (take != units)
    {
        cl->SetUnits(units - take);
        return;
    }

    // In single player the ship of the player keeps its tractor target.
    if (!(ship->OwnerPlayer() != NO_CLIENT_ID && SinglePlayer()))
    {
        CObject* const raw = ship->GetCObject();
        CShip* const shipCobj = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
        CETractor* const tractor = CETractor::Cast(shipCobj->GetEquipManager().FindByID(tractorID));
        if (tractor != nullptr)
            tractor->RemoveTarget(lootObj->GetID());
    }

    const WorldObjectID shipID = ship->GetID();
    lootObj->Destroy(DESTROY_TRACTORED, shipID);

    cl->SetUnits(0);
}

// Retail: 0x06d0efe0
void CStarSystem::UseItem(const CSrvGameObject* obj, unsigned short equipID, int count)
{
    RemoveFromPlayerEquipment(*obj, equipID, count);

    PayloadServerUseItem rec;
    rec.ObjectID = obj->GetID();
    rec.EquipID = equipID;
    rec.Count = (unsigned short)count;

    ForEachViewer(rec.ObjectID, NO_CLIENT_ID, [&](GameClientID playerID)
        { g_ClientInterface->SendServerUseItem(playerID, rec); });
}

// Retail: 0x06d0f0c0
void CStarSystem::NotifyJettison(const CSrvGameObject* obj, unsigned short equipID, int count)
{
    RemoveFromPlayerEquipment(*obj, equipID, count);

    JettisonCargoInfo record = {};
    record.ObjectID = obj->GetID();
    record.ItemID = equipID;
    record.Count = (unsigned int)count;

    ForEachViewer(record.ObjectID, NO_CLIENT_ID, [&](GameClientID playerID)
        { g_ClientInterface->SendCommonJettisonCargo(playerID, record); });
}

// Retail: 0x06d0f190
void CStarSystem::CollectCreatedOwners(GameClientID playerID, std::set<GameClientID>* owners)
{
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == playerID)
        {
            view.CollectCreatedOwners(owners);
            return;
        }
    }
}

// Retail: 0x06d0f1c0
void CStarSystem::SendGroupChange(WorldObjectID objID)
{
    for (CObserver& view : m_Players)
        view.SendGroupChange(objID);
}
