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
#include "Common/FLIDMaker.h"
#include "Common/DecompExtended.h"
#include "X86Math/X86Math.h"

// Constants local to this file.
namespace
{
    constexpr float DEFAULT_COMM_DISTANCE = 10000.0f;
    constexpr float JUMP_EXIT_DELAY_SECONDS = 12.0f;
    constexpr float JUMP_IN_DURATION_SECONDS = 0.5f;
} // namespace

// Retail: 0x06d09270
void CStarSystem::SendMineExplosion(MineExplosion const& rec)
{
    MineExplosion local = rec;
    for (CObserver& view : m_Players)
        view.SendMineExplosion(&local);
}

// Not to the owner.
// Retail: 0x06d0b110
void CStarSystem::SendRemoteCargoUpdate(CSrvGameObject* obj)
{
    for (CObserver& view : m_Players)
    {
        if (obj->Csimple()->GetOwnerPlayer() != view.GetPlayerID())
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
void CStarSystem::RemoveDockingSolar(CSrvGameObject* obj)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (m_DockingSolars.Traverse(node, true))
    {
        if (node->Data == obj)
        {
            m_DockingSolars.Remove(node);
            return;
        }
    }
}

// A gate or jump hole protects the ship of a player during the jump. An AI ship goes later, see
// CSrvShip::Update.
// Retail: 0x06d0c970
void CStarSystem::CompleteDock(CSrvGameObject* shipObj, CSrvGameObject* dock)
{
    ::CSrvShip* const dockingShip = static_cast< ::CSrvShip*>(shipObj);
    if (dockingShip->DockedObjID != 0)
        return;

    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->Next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->Data;
        if (obj->Csimple()->GetOwnerPlayer() != 0)
            continue;
        CObject* const raw = obj->GetCObject();
        CEqObj* const other = ObjectCast<CEqObj>(raw, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = other->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        BehaviorLeftSystemEvent departure;
        departure.ShipID = shipObj->GetID();
        departure.GateID = dock->GetID();
        unsigned int dockType;
        dock->GetType(dockType);
        departure.GateType = dockType;
        BehaviorManagerEvent leftEvent;
        leftEvent.EventType = BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM;
        leftEvent.Data = &departure;
        behavior->OnEvent(&leftEvent);
    }

    pub::Controller::DockCompleteMessage msg;
    msg.ShipID = shipObj->GetID();
    msg.DockID = dock->GetID();
    msg.SystemID = m_SystemInfo->NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::DOCK_COMPLETE, &msg);

    for (CObserver& view : m_Players)
    {
        unsigned int const dockID = dock->GetID();
        unsigned int const shipID = shipObj->GetID();
        view.OnObjectLeftSystem(&shipID, &dockID);
    }

    dockingShip->DockedObjID = dock->GetID();

    if (shipObj->Csimple()->GetOwnerPlayer() != 0)
    {
        if ((dock->GetTypeBits() & OBJ_JUMP_GATE) == 0 && (dock->GetTypeBits() & OBJ_JUMP_HOLE) == 0)
            return;

        Invincibility cmd;
        cmd.Type = INVINCIBILITY_DOCKING;
        cmd.Protect = true;
        cmd.FromPlayers = true;
        cmd.MaxHPLoss = 0.0f;
        shipObj->SetInvincible(cmd);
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

// jumpObj (can be null) is the gate that the ship comes out of.
// Retail: 0x06d0cc00
void CStarSystem::ArriveShip(CSrvGameObject* obj, CSrvGameObject* jumpObj, Vector const& pos, Matrix const& orient)
{
    unsigned int bits = 0;
    if (jumpObj != nullptr)
        bits = jumpObj->GetTypeBits();

    if (obj->Csimple()->GetOwnerPlayer() == 0)
    {
        CObject* const raw = obj->GetCObject();
        CShip* const cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

        if ((bits & OBJ_JUMP_GATE) != 0 || (bits & OBJ_JUMP_HOLE) != 0)
        {
            // the ship itself, not the gate
            cs->JumpIn(static_cast<IObjRW*>(obj), pos, orient, JUMP_IN_DURATION_SECONDS);
        }
        else if ((bits & OBJ_AIRLOCK_GATE) != 0)
        {
            cs->AirlockIn(pos, orient);
        }
    }

    PayloadServerSystemSwitchIn record;
    record.ShipID = obj->GetID();
    record.JumpObjTypeBits = bits;
    record.Position = pos;
    record.Orientation = MatrixToQuaternion(orient);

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
void CStarSystem::CollectDockableSolars(std::list<CSrvGameObject*>& out, unsigned int baseID)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (m_Solars.Traverse(node, true))
    {
        CSrvGameObject* const obj = node->Data;
        CObject* const cobj = obj->Cobj();
        CEqObj* eq = ObjectCast<CEqObj>(cobj, CObject::CLASS_SOLAR);
        unsigned int const base = eq->GetDockTarget();
        if (base != 0)
        {
            if (baseID != 0 && base != baseID)
                continue;
            out.push_back(obj);
            continue;
        }
        unsigned int const bits = eq->GetType();
        if ((bits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != bits)
            continue;
        if (baseID != 0)
            continue;
        out.push_back(obj);
    }
}

// Only for AI ships. The ship is protected until LaunchComplete.
// Retail: 0x06d0cee0
void CStarSystem::Launch(CSrvGameObject* shipObj, CSrvGameObject* dock, int dockPortIndex)
{
    if (shipObj->Csimple()->GetOwnerPlayer() != 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "StarSystem::launch() called on a player!");
        return;
    }

    CObject* const dockRaw = (dock != nullptr) ? dock->GetCObject() : nullptr;
    CEqObj* const dockEq = ObjectCast<CEqObj>(dockRaw, CObject::CLASS_EQ_OBJ);

    CObject* const shipRaw = shipObj->GetCObject();
    CShip* const cs = ObjectCast<CShip>(shipRaw, CObject::CLASS_SHIP);

    cs->Launch(static_cast<IObjRW*>(shipObj), dockEq, dockPortIndex);
    static_cast< ::CSrvShip*>(shipObj)->ApplyLaunchInvincibility();
}

// Retail: 0x06d0cfa0
void CStarSystem::NotifyObjectLeft(unsigned int objID)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (m_Ships.Traverse(node, true))
        node->Data->OnObjectLeftSystem(objID);
    node = nullptr;
    while (m_Solars.Traverse(node, true))
        node->Data->OnObjectLeftSystem(objID);
}

// outParms receives the physics state for AddShip.
// Retail: 0x06d0d000
void CStarSystem::RemoveShip(CSrvGameObject* obj, PhySys::CreateParms* outParms)
{
    unsigned int const owner = obj->Csimple()->GetOwnerPlayer();

    // not to the owner
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == owner)
            continue;
        view.OnObjectDestroyed(obj, DESTROY_VANISH);
    }

    unsigned int const objID = obj->GetID();
    Server_LookupCacheForget(objID);

    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->Next;
        if (node == nullptr)
            break;
        if (node->Data == obj)
        {
            m_Ships.Remove(node);
            break;
        }
    }

    obj->LeaveSystem(outParms);
}

// parms comes from RemoveShip.
// Retail: 0x06d0d100
void CStarSystem::AddShip(CSrvGameObject* obj, PhySys::CreateParms* parms, Vector const& pos, Matrix const& orient)
{
    parms->SystemID = m_SystemInfo->NicknameID;

    CObject* const raw =
        (obj != nullptr && obj->GetCObject() != nullptr && IsObjectClass(obj->GetCObject(), CObject::CLASS_OBJECT))
            ? obj->GetCObject() : nullptr;
    raw->SetPosition(pos);
    raw->SetOrientation(orient);

    DALib::g_Engine->UpdateInstance(raw->GetIndex(), 0, 0.0f);

    obj->EnterSystem(this, parms);

    m_Ships.Append(obj);

    CObject* const shipRaw = obj->GetCObject();
    CShip* const cs = ObjectCast<CShip>(shipRaw, CObject::CLASS_SHIP);

    CShipCreateInfo info;
    if (cs != nullptr)
        CShipCreateInfoFill(&info, cs);

    for (CObserver& view : m_Players)
    {
        info.MarkedBy = obj->IsMarkedBy(view.GetPlayerID());
        view.CreateShipForPlayer(&info, obj);
    }
}

CSrvGameObject* SystemDockEntry::WatchedObject(BaseWatcher const& watcher)
{
    return static_cast<CSrvGameObject*>(::WatchedObject(watcher));
}

// Keeps the request until the next update. Both objects can be destroyed before that.
// Retail: 0x06d0d370
void CStarSystem::QueueDock(CSrvGameObject* object, CSrvGameObject* target,
                            unsigned int const* baseID, bool const* land)
{
    SystemDockEntry element;
    element.Object.Set(object);
    element.Target.Set(target);
    element.BaseID = *baseID;
    element.Land = *land;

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

    ObjActivateResult const result = eq->Activate(on, index);

    if (result == OBJ_ACTIVATE_FAILED)
        return false;
    if (result != OBJ_ACTIVATE_CHANGED)
        return true;

    CObject const* solar = obj->Cobject();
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

// Helpers local to this file.
namespace
{
    // [Comm] broadcast_distance of decomp_extended.ini, squared
    float s_CommBroadcastRangeSq = DEFAULT_COMM_DISTANCE * DEFAULT_COMM_DISTANCE;

    const DecompExtended::Key COMM_KEYS[] = {
        DecompExtended::Float("Comm", "broadcast_distance", &s_CommBroadcastRangeSq, DEFAULT_COMM_DISTANCE,
                            DecompExtended::SIDE_SERVER, "m",
                            "Distance from the sender within which players hear a broadcast "
                            "comm.")
            .AtLeast(0.0)
            .Squared(),
    };

    DecompExtended::Registration s_CommKeysRegistration(COMM_KEYS);
} // namespace

// The receiver gets it. A broadcast also goes to every player within broadcast_distance of the
// sender. Without a sender everyone gets a broadcast, and in single player every comm.
// Retail: 0x06d0db30
void CStarSystem::SendComm(unsigned int senderID, unsigned int receiverID, unsigned int voiceID,
                           Costume const& cost, unsigned int captionIDs, unsigned int* textIDs,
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
        CSrvGameObject* const sender = FindObject(senderID);
        if (sender == nullptr)
            return;
        senderPos = sender->GetPosition();
    }

    for (CObserver& view : m_Players)
    {
        unsigned int const playerID = view.GetPlayerID();
        if (!g_Players.IsValid(playerID))
            continue;
        unsigned int const shipID = g_Players[playerID].ShipObjectID;

        if (noSender)
        {
            if (SinglePlayer() || receiverID == shipID || broadcast)
                view.SendComm(senderID, receiverID, voiceID, cost,
                                     captionIDs, textIDs, textCount, permutationIDs, duration);
            continue;
        }

        if (receiverID == shipID)
        {
            view.SendComm(senderID, receiverID, voiceID, cost,
                                 captionIDs, textIDs, textCount, permutationIDs, duration);
            if (!broadcast)
                return;
            continue;
        }

        if (!broadcast)
            continue;
        CSrvGameObject* const ship = FindObject(shipID);
        if (ship == nullptr)
            continue;
        Vector const& pos = ship->GetPosition();
        double const dx = (double)pos.x - (double)senderPos.x;
        double const dy = (double)pos.y - (double)senderPos.y;
        double const dz = (double)pos.z - (double)senderPos.z;
        double const distSq = (dz * dz + dx * dx) + dy * dy;
        if (distSq > (double)s_CommBroadcastRangeSq)
            continue;
        view.SendComm(senderID, receiverID, voiceID, cost,
                             captionIDs, textIDs, textCount, permutationIDs, duration);
    }
}

// The other AI ships hear of it. The owner of the ship gets no message.
// Retail: 0x06d0df40
void CStarSystem::NotifyGoTradelane(unsigned int shipID, unsigned int entranceID,
                                     unsigned int secondRingID, bool midLane, float spawnOffset)
{
    unsigned int skipPlayer = 0;
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->Next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->Data;
        if (obj->GetID() == shipID)
        {
            skipPlayer = obj->Csimple()->GetOwnerPlayer();
            pub::Controller::TradelaneMessage msg;
            msg.ShipID = shipID;
            msg.EntranceRingID = entranceID;
            msg.ExitRingID = secondRingID;
            msg.SystemID = m_SystemInfo->NicknameID;
            Server_ControllerDispatch(0, pub::Controller::Message::TRADELANE_ENTER, &msg);
            CObject* const raw = obj->GetCObject();
            if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SHIP))
                static_cast<CShip*>(raw)->UseTradelane(true);
            continue;
        }

        if (obj->Csimple()->GetOwnerPlayer() != 0)
            continue;
        CObject* const raw = obj->GetCObject();
        CEqObj* const ship = ObjectCast<CEqObj>(raw, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        BehaviorTradelaneEvent payload;
        payload.EntranceID = entranceID;
        payload.MidLane = (unsigned char)midLane;
        payload.SpawnOffset = spawnOffset;
        payload.ExitRequested = 0;
        payload.EnteringLane = 1;
        payload.Field_0x08 = 0;
        payload.ExitID = secondRingID;
        payload.ShipID = shipID;
        BehaviorManagerEvent laneEvent;
        laneEvent.EventType = BehaviorManagerEvent::EVENT_TRADELANE;
        laneEvent.Data = &payload;
        behavior->OnEvent(&laneEvent);
    }

    GoTradelaneInfo record = {};
    record.ObjectID = shipID;
    record.TradelaneRing1 = entranceID;
    record.TradelaneRing2 = secondRingID;
    record.MidLane = midLane;
    for (CObserver& view : m_Players)
    {
        if (skipPlayer == view.GetPlayerID())
            continue;
        if (!view.IsObjectIDVisible(shipID))
            continue;
        g_ClientInterface->SendCommonGoTradeLane(view.GetPlayerID(), record);
    }
}

// All AI ships hear of it, here also the ship itself. The owner of the ship gets no message.
// Retail: 0x06d0e120
void CStarSystem::NotifyStopTradelane(unsigned int shipID, unsigned int entranceID,
                                       unsigned int exitID)
{
    unsigned int skipPlayer = 0;
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->Next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->Data;
        if (obj->GetID() == shipID)
        {
            skipPlayer = obj->Csimple()->GetOwnerPlayer();
            pub::Controller::TradelaneMessage msg;
            msg.ShipID = shipID;
            msg.EntranceRingID = entranceID;
            msg.ExitRingID = exitID;
            msg.SystemID = m_SystemInfo->NicknameID;
            Server_ControllerDispatch(0, pub::Controller::Message::TRADELANE_EXIT, &msg);
            CObject* const raw = obj->GetCObject();
            if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SHIP))
                static_cast<CShip*>(raw)->UseTradelane(false);
        }

        if (obj->Csimple()->GetOwnerPlayer() != 0)
            continue;
        if (obj->IsDestroyed())
            continue;
        CObject* const raw = obj->GetCObject();
        CEqObj* const ship = ObjectCast<CEqObj>(raw, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        BehaviorTradelaneEvent payload;
        payload.EntranceID = entranceID;
        payload.MidLane = 0;
        payload.SpawnOffset = 0.0f;
        payload.ExitID = 0;
        payload.EnteringLane = 0;
        payload.ExitRequested = 0;
        payload.Field_0x08 = 0;
        payload.ShipID = shipID;
        BehaviorManagerEvent laneEvent;
        laneEvent.EventType = BehaviorManagerEvent::EVENT_TRADELANE;
        laneEvent.Data = &payload;
        behavior->OnEvent(&laneEvent);
    }

    for (CObserver& view : m_Players)
    {
        if (skipPlayer == view.GetPlayerID())
            continue;
        if (!view.IsObjectIDVisible(shipID))
            continue;
        g_ClientInterface->SendCommonStopTradeLane(view.GetPlayerID(), shipID, entranceID, exitID);
    }
}

// Not to sourceClient, who has fired.
// Retail: 0x06d0e2e0
void CStarSystem::NotifyFireWeapon(unsigned int const& objID, std::vector<unsigned short> const& equipIDs,
                                    Vector const& target, int sourceClient)
{
    FireWeaponInfo info;
    info.ObjectID = objID;
    info.TargetPos = target;

    info.Hardpoints = equipIDs;

    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == (unsigned int)sourceClient)
            continue;
        if (!view.IsObjectIDVisible(objID))
            continue;
        g_ClientInterface->SendCommonFireWeapon(view.GetPlayerID(), info);
    }
}

// These functions tell the players who see the object. sourceClient has asked for the change and
// gets no message.

// Retail: 0x06d0e500
void CStarSystem::NotifyActivateEquip(unsigned int const& objID, unsigned short const& equipID,
                                       bool activate, int const& sourceClient)
{
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == (unsigned int)sourceClient)
            continue;
        if (!view.IsObjectIDVisible(objID))
            continue;
        ActivateEquipInfo record = {};
        record.ObjectID = objID;
        record.EquipID = equipID;
        record.Activate = activate;
        g_ClientInterface->SendCommonActivateEquip(view.GetPlayerID(), record);
    }
}

// Retail: 0x06d0e580
void CStarSystem::NotifyCruise(unsigned int const& objID, bool engage, bool instant,
                               int const& sourceClient)
{
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == (unsigned int)sourceClient)
            continue;
        if (!view.IsObjectIDVisible(objID))
            continue;
        ActivateCruiseInfo record = {};
        record.ObjectID = objID;
        record.Activate = engage;
        record.DisruptCruise = instant;
        g_ClientInterface->SendCommonActivateCruise(view.GetPlayerID(), record);
    }
}

// Retail: 0x06d0e600
void CStarSystem::NotifyThrusters(unsigned int const& objID, bool activate, int const& sourceClient)
{
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == (unsigned int)sourceClient)
            continue;
        if (!view.IsObjectIDVisible(objID))
            continue;
        ActivateThrustersInfo record = {};
        record.ObjectID = objID;
        record.Activate = activate;
        g_ClientInterface->SendCommonActivateThrusters(view.GetPlayerID(), record);
    }
}

// All players hear of the target of a solar.
// Retail: 0x06d0e670
void CStarSystem::NotifySetTarget(unsigned int const& objID, unsigned short const& subObjID,
                                   IObjRW* target, unsigned short const& subTarget,
                                   int const& sourceClient)
{
    CSrvGameObject* const obj = Server_LookupGameObject(objID);
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == (unsigned int)sourceClient)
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
        record.TargetObjectID = (target != nullptr) ? target->GetID() : 0;
        record.TargetSubObjID = subTarget;
        g_ClientInterface->SendCommonSetTarget(view.GetPlayerID(), record);
    }
}

// Retail: 0x06d0e750
void CStarSystem::BroadcastFuse(ServerBurnFuseInfo const& info)
{
    for (CObserver& view : m_Players)
    {
        if (!view.IsObjectIDVisible(info.ObjectID))
            continue;
        g_ClientInterface->SendServerBurnFuse(view.GetPlayerID(), info);
    }
}

// Each player gets only the targets that he sees. An empty list is sent, too.
// Retail: 0x06d0e7a0
void CStarSystem::SendTractorObjects(unsigned int const& skipPlayerID, TractorObjectsInfo const& info)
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

        int const count = (int)info.TargetIDs.size();
        for (int index = 0; index < count; ++index)
        {
            if (view.IsObjectIDVisible(info.TargetIDs[index]))
                msg.TargetIDs.push_back(info.TargetIDs[index]);
        }

        g_ClientInterface->SendCommonTractorObjects(view.GetPlayerID(), msg);
    }
}

// Adds to an existing stack when possible; mission cargo always gets its own. Returns the id of
// the stack, or SUBOBJ_ID_NONE.
// Retail: 0x06d0e8d0
unsigned short CStarSystem::AddCargo(CSrvGameObject* obj, unsigned int archID,
                                     unsigned int count, float health, bool mission)
{
    CECargo* stack = nullptr;

    if (ArchIsCombinable(archID) && !mission)
    {
        CEqObj* const eqObj = obj->Ceqobj();
        {
            EquipTraverser walk(EQUIP_TYPE_CARGO);
            EquipManager& mgr = eqObj->GetEquipManager();
            for (CEquip* item = mgr.Traverse(walk); item != nullptr;
                 item = mgr.Traverse(walk))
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

    unsigned int const sessionID = obj->Csimple()->GetOwnerPlayer();
    unsigned int const objID = obj->GetID();
    PlayerSlot* slot = (sessionID != 0) ? PlayerDB_GetPlayer(sessionID) : nullptr;
    if (slot != nullptr && (slot->ClientID == 0 || slot->ShipObjectID != objID))
        slot = nullptr;

    if (stack != nullptr)
    {
        if (slot != nullptr)
        {
            slot->AddEquipment(archID, EquipDesc::CARGO_BAY_HP_NAME,
                                (int)count, health, /*equipped*/false,
                                /*bMission*/false, /*bNotify*/false);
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
                                          mission, /*bNotify*/false);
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
    bool const haveDesc = (stack != nullptr) && stack->GetEquipDesc(wire);
    if (haveDesc)
    {
        for (CObserver& view : m_Players)
        {
            if (!view.IsObjectVisible(obj))
                continue;
            g_ClientInterface->SendServerObjectCargoUpdate(view.GetPlayerID(),
                                                            obj->GetID(), wire);
        }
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
void CStarSystem::RemoveCargo(CSrvGameObject* obj, unsigned short equipID, int count)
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

    unsigned int const sessionID = obj->Csimple()->GetOwnerPlayer();
    unsigned int const objID = obj->GetID();
    if (sessionID != 0 && g_Players.IsValidShipOwner(sessionID, objID))
        g_Players[sessionID].RemoveEquipment(equipID, count, /*bNotify*/false);

    for (CObserver& view : m_Players)
    {
        if (!view.IsObjectVisible(obj))
            continue;
        g_ClientInterface->SendServerObjectCargoUpdate(view.GetPlayerID(), obj->GetID(), wire);
    }
}

// The ship takes as many units as space allows; the rest stays in space.
// Retail: 0x06d0ed40
void CStarSystem::TractorLoot(::CSrvLoot* lootObj, CSrvEqObj* ship, unsigned int space, unsigned short tractorID)
{
    CLoot* const cl = (lootObj != nullptr) ? lootObj->Cloot() : nullptr;

    Archetype::CEquipmentArchetype const* const contents = cl->ContentsArch();
    unsigned int const units = cl->GetUnits();
    unsigned int const contentsArchID = contents->GetID();
    unsigned int take = space;
    if (take > units)
        take = units;

    float health = 1.0f;

    if (!ArchIsCombinable(contentsArchID))
    {
        health = cl->GetContentsHitPts() / contents->HitPts;
    }
    else if (contents->GetClassType() == Archetype::A_CLASS_COMMODITY)
    {
        // The decay counts only when the last unit goes along.
        Archetype::CCommodityArchetype const* const commodityArch =
            static_cast<Archetype::CCommodityArchetype const*>(contents);
        if (commodityArch->GetDecayPerSecond() > 0.0f && take == units)
        {
            double remaining = (double)cl->GetContentsHitPts() -
                               (double)lootObj->GetDecayAccum();
            if (!(remaining > 0.0))
                remaining = 0.0;
            health = (float)(remaining / (double)contents->HitPts);
        }
    }

    unsigned short const subObjID = AddCargo(ship, contentsArchID, take, health, cl->IsLootTemporary());

    LootAcquiredMessage acquired;
    acquired.LootID = lootObj->GetID();
    acquired.ShipID = ship->GetID();
    acquired.GoodID = Arch2Good(contentsArchID);
    acquired.SubObjID = subObjID;
    acquired.Count = take;
    Server_ControllerDispatch(0, pub::Controller::Message::LOOT_ACQUIRED, &acquired);

    PayloadServerItemTractored tractored;
    tractored.LootID = lootObj->GetID();
    tractored.ShipID = ship->GetID();
    tractored.TractorEquipID = tractorID;
    tractored.UnitsTaken = (unsigned short)take;

    for (CObserver& view : m_Players)
    {
        if (!view.IsObjectIDVisible(tractored.ShipID))
            continue;
        g_ClientInterface->SendServerItemTractored(view.GetPlayerID(), tractored);
    }

    if (take != units)
    {
        cl->SetUnits(units - take);
        return;
    }

    // In single player the ship of the player keeps its tractor target.
    if (!(ship->Csimple()->GetOwnerPlayer() != 0 && SinglePlayer()))
    {
        CObject* const raw = ship->GetCObject();
        CShip* const shipCobj = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
        CETractor* const tractor = CETractor::Cast(shipCobj->GetEquipManager().FindByID(tractorID));
        if (tractor != nullptr)
            tractor->RemoveTarget(lootObj->GetID());
    }

    unsigned int const shipID = ship->GetID();
    lootObj->Destroy(DESTROY_TRACTORED, shipID);

    cl->SetUnits(0);
}

// Retail: 0x06d0efe0
void CStarSystem::UseItem(CSrvGameObject* obj, unsigned short equipID, int count)
{
    unsigned int const ownerPlayer = obj->Csimple()->GetOwnerPlayer();
    unsigned int const objID = obj->GetID();

    if (ownerPlayer != 0 && g_Players.IsValidShipOwner(ownerPlayer, objID))
        g_Players[ownerPlayer].RemoveEquipment(equipID, count, false);

    PayloadServerUseItem rec;
    rec.ObjectID = obj->GetID();
    rec.EquipID = equipID;
    rec.Count = (unsigned short)count;

    for (CObserver& view : m_Players)
    {
        if (!view.IsObjectIDVisible(rec.ObjectID))
            continue;
        g_ClientInterface->SendServerUseItem(view.GetPlayerID(), rec);
    }
}

// Retail: 0x06d0f0c0
void CStarSystem::NotifyJettison(CSrvGameObject* obj, unsigned short equipID, int count)
{
    unsigned int const owner = obj->Csimple()->GetOwnerPlayer();
    unsigned int const objID = obj->GetID();
    if (g_Players.IsValidShipOwner(owner, objID))
        g_Players[owner].RemoveEquipment(equipID, count, false);

    JettisonCargoInfo record = {};
    record.ObjectID = objID;
    record.ItemID = equipID;
    record.Count = (unsigned int)count;

    for (CObserver& view : m_Players)
    {
        if (!view.IsObjectIDVisible(objID))
            continue;
        g_ClientInterface->SendCommonJettisonCargo(view.GetPlayerID(), record);
    }
}

// Retail: 0x06d0f190
void CStarSystem::CollectCreatedOwners(unsigned int playerID, std::set<unsigned int>* owners)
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
void CStarSystem::SendGroupChange(unsigned int objID)
{
    for (CObserver& view : m_Players)
        view.SendGroupChange(objID);
}
