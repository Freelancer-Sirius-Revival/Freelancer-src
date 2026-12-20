// The channel-2 (server to client) packet types, filled and delivered: each type's Fill
// (declared in PayloadChannel2.h) fills the payload from the arguments of the local client
// proxy's sender, and its Deliver calls the real IClient in freelancer.exe.
//
// Retail: rpclocal.dll, the channel-2 cases of IServerImpl::HandlePacket.

#include "PayloadChannel2.h"
#include "Codec.h"
#include "PacketClasses.h"
#include "Containers.h"
#include "RPC/IClient.h"
#include "Common/Archetype.h"
// The COMMON.DLL reputation calls of ch2 0x04 / 0x42, and SinglePlayer().
#include "Common/CmnMisc.h"
#include "RPC/IClientArgs.h"
#include "Decomp/BitCast.h"

#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <new>

// Channel 2 is one-way: rpclocal's IClient (called by Server.dll) serializes, and
// IServerImpl::HandlePacket deserializes into the real IClient in freelancer.exe. Each layout
// is read from the sender (the IClient method), the receiver (the channel-2 case of
// IServerImpl::HandlePacket) and the registry size. Where the sender permutes the argument
// struct (LAUNCH, CREATEMINE, SETREMOVEITEM) the receiver's permutation is its strict inverse.
//
// Two conventions channel 1 does not use (see PayloadChannel2Records.h):
//   * the "1" that replaces the session id is passed by reference where the slot takes
//     uint const&;
//   * five types deliver out of file-static storage instead of a stack temporary.

// ---------------------------------------------------------------------------
// Shared helpers. The block writers (RPCCopyBlock) and strlen (RPCStringLength) are in
// Codec.h.
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // ===========================================================================
    // Generic delivery shapes, one instance per IClient slot in the table. The senders of
    // these packets fill them through the one-dword, two-dword and blob templates of
    // PayloadChannel2.h, or the Fill functions below.
    // ===========================================================================

    // (LOCAL_CLIENT_ID, the payload's value converted to the slot's parameter type).
    template<typename PacketType, typename ParamType,
             void (IClient::*Method)(unsigned int, ParamType)>
    bool DeliverValue(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, (ParamType)packet.Wire.Field_0x00);
        return true;
    }

    // As DeliverValue, for the slots whose client id is a const reference.
    template<typename PacketType, typename ParamType,
             void (IClient::*Method)(const unsigned int&, ParamType)>
    bool DeliverValueByRef(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, (ParamType)packet.Wire.Field_0x00);
        return true;
    }

    // (LOCAL_CLIENT_ID, Field_0x00, Field_0x04).
    template<typename PacketType,
             void (IClient::*Method)(unsigned int, unsigned int, unsigned int)>
    bool DeliverPair(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, packet.Wire.Field_0x00, packet.Wire.Field_0x04);
        return true;
    }

    // (LOCAL_CLIENT_ID, buffer, size): buffer first, then the length, in either payload order
    // (PayloadServerBlob or PayloadServerBlobReversed).
    template<typename PacketType,
             void (IClient::*Method)(unsigned int, const unsigned char*, unsigned int)>
    bool DeliverBlob(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(packet.Wire.Buffer),
                          packet.Wire.Size);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x23 FLPACKET_SERVER_SETSHIPARCH / 0x56 FLPACKET_SERVER_SENDNNMESSAGE -- one dword, as
// the one-dword template of PayloadChannel2.h writes it; these two packets have classes of
// their own.
// ===========================================================================
void Fill(CServerSetShipArchPacket& packet, unsigned int shipArchID)
{
    packet.Wire.Field_0x00 = shipArchID;
}

void Fill(CServerSendNNMessagePacket& packet, unsigned int messageID)
{
    packet.Wire.Field_0x00 = messageID;
}

// ===========================================================================
// ch2 0x02 FLPACKET_SERVER_LOGINRESPONSE
// ===========================================================================
void Fill(CServerLoginResponsePacket& packet, unsigned char status)
{
    packet.Wire.Field_0x00 = status;
}

// Helpers local to this file.
namespace
{
    bool DeliverLoginResponse(const CServerLoginResponsePacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerByte& wire = packet.Wire;
        const unsigned char status = wire.Field_0x00;
        client->SendServerLoginResponse(LOCAL_CLIENT_ID, status);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x06 FLPACKET_SERVER_DESTROYOBJECT
// ===========================================================================
void Fill(CServerDestroyObjectPacket& packet, const ServerDestroyObjectInfo& info)
{
    packet.Wire.ObjectID = info.ObjectID;
    packet.Wire.DestroyType = (unsigned char)info.DestroyType;
}

// Helpers local to this file.
namespace
{
    bool DeliverDestroyObject(const CServerDestroyObjectPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerDestroyObject& wire = packet.Wire;
        ServerDestroyObjectInfo info;
        info.ObjectID = wire.ObjectID;
        // The byte zero-extended into the dword.
        info.DestroyType = wire.DestroyType;
        client->SendServerDestroyObject(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x07 FLPACKET_SERVER_LAUNCH
// ===========================================================================
// The payload is the argument record.
void Fill(CServerLaunchPacket& packet, const ServerLaunchInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    bool DeliverLaunch(const CServerLaunchPacket& packet, IClient* client,
                       IChatClient*)
    {
        client->SendServerLaunch(LOCAL_CLIENT_ID, packet.Wire);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x0a FLPACKET_SERVER_ACTIVATEOBJECT
// ===========================================================================
void Fill(CServerActivateObjectPacket& packet, const PayloadServerActivateObject& info)
{
    PayloadServerActivateObject& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.ActivateParam = info.ActivateParam;
    wire.Activate = info.Activate;
}

// Helpers local to this file.
namespace
{
    bool DeliverActivateObject(const CServerActivateObjectPacket& packet,
                               IClient* client, IChatClient*)
    {
        const PayloadServerActivateObject& wire = packet.Wire;
        PayloadServerActivateObject info = { 0, 0, { 0, 0, 0 }, 0 };
        info.ObjectID = wire.ObjectID;
        info.Activate = wire.Activate;
        info.ActivateParam = wire.ActivateParam;
        client->SendServerActivateObject(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x0b FLPACKET_SERVER_LAND
// ===========================================================================
// The payload is ServerLandInfo as it stands (the generic three-dword shape on the wire).
void Fill(CServerLandPacket& packet, const ServerLandInfo& info)
{
    ServerLandInfo& wire = packet.Wire;
    wire.ShipID = info.ShipID;
    wire.BaseID = info.BaseID;
    wire.DockID = info.DockID;
}

// Helpers local to this file.
namespace
{
    bool DeliverLand(const CServerLandPacket& packet, IClient* client, IChatClient*)
    {
        const ServerLandInfo& wire = packet.Wire;
        ServerLandInfo info;
        info.ShipID = wire.ShipID;
        info.DockID = wire.DockID;
        info.BaseID = wire.BaseID;
        client->SendServerLand(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x21 FLPACKET_SERVER_SYSTEM_SWITCH_OUT
// The payload is ServerSystemSwitchOutInfo as it stands (the generic dword-pair shape on
// the wire).
// ===========================================================================
void Fill(CServerSystemSwitchOutPacket& packet, const ServerSystemSwitchOutInfo& info)
{
    packet.Wire.ShipID = info.ShipID;
    packet.Wire.GateID = info.GateID;
}

// Helpers local to this file.
namespace
{
    bool DeliverSystemSwitchOut(const CServerSystemSwitchOutPacket& packet,
                                IClient* client, IChatClient*)
    {
        const ServerSystemSwitchOutInfo& wire = packet.Wire;
        ServerSystemSwitchOutInfo info;
        info.ShipID = wire.ShipID;
        info.GateID = wire.GateID;
        client->SendServerSystemSwitchOut(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x27 FLPACKET_SERVER_REQUESTCREATESHIPRESP
// ===========================================================================
void Fill(CServerRequestCreateShipRespPacket& packet, bool success, unsigned int shipID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.Success = (unsigned char)(success ? 1 : 0);
}

// Helpers local to this file.
namespace
{
    bool DeliverRequestCreateShipResp(const CServerRequestCreateShipRespPacket& packet,
                                      IClient* client, IChatClient*)
    {
        const PayloadServerRequestCreateShipResp& wire = packet.Wire;
        // The receiver pushes the byte zero-extended; the sender only ever stored a bool's 0/1.
        client->SendServerRequestCreateShipResp(LOCAL_CLIENT_ID, wire.Success != 0, wire.ShipID);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x2c FLPACKET_SERVER_CREATEMINE
// ===========================================================================
// The payload is the argument record (the one CREATECOUNTER sends too); its pad stays zero.
void FillProjectile(ServerCreateProjectileInfo& wire, const ServerCreateProjectileInfo& info)
{
    wire.ObjID = info.ObjID;
    wire.ArchetypeNickname = info.ArchetypeNickname;
    wire.OwnerID = info.OwnerID;
    wire.SubObjID = info.SubObjID;
    wire.Position = info.Position;
    wire.Orientation = info.Orientation;
    wire.Velocity = info.Velocity;
    wire.AngularVelocity = info.AngularVelocity;
    wire.OwnerPlayer = info.OwnerPlayer;
}

void Fill(CServerCreateMinePacket& packet, const ServerCreateProjectileInfo& info)
{
    FillProjectile(packet.Wire, info);
}

// Helpers local to this file.
namespace
{
    bool DeliverCreateMine(const CServerCreateMinePacket& packet, IClient* client,
                           IChatClient*)
    {
        client->SendServerCreateMine(LOCAL_CLIENT_ID, packet.Wire);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x2e FLPACKET_SERVER_SETADDITEM
// ===========================================================================
// Only nonempty, non-internal hardpoint names get a packet-owned copy.
void Fill(CServerSetAddItemPacket& packet, int addResult, const EquipDesc& item)
{
    PayloadServerSetAddItem& wire = packet.Wire;
    wire.ArchID = item.ArchID;
    wire.Count = item.Count;
    wire.HardpointSize = 0;
    wire.AddResult = (unsigned int)addResult;
    wire.ID = (unsigned int)item.ID;
    wire.Health = item.Health;
    wire.Equipped = item.Equipped;
    wire.Mission = (unsigned char)(item.Mission ? 1 : 0);
    wire.Hardpoint = nullptr;

    // The hardpoint travels only when EquipDesc::IsInternal() is false. Not the same as an
    // empty-string test: an internal item carries a non-empty interned cargo-bay name that
    // is still omitted.
    if (!item.IsInternal())
    {
        // Nothing is copied when the length is zero.
        const unsigned int length = RPCStringLength(item.Hardpoint.Value);
        if (length != 0)
        {
            wire.Hardpoint = static_cast<char*>(RPCCopyBlock(item.Hardpoint.Value, length + 1));
            wire.HardpointSize = length + 1;
        }
    }
}

// Helpers local to this file.
namespace
{
    // Interns the hardpoint name before the packet releases its copy.
    bool DeliverSetAddItem(const CServerSetAddItemPacket& packet, IClient* client,
                           IChatClient*)
    {
        const PayloadServerSetAddItem& wire = packet.Wire;
        // A Common.dll EquipDesc is filled through the exported setters, in this order.
        EquipDesc desc;
        desc.SetArchID(wire.ArchID);
        desc.SetID((unsigned short)(wire.ID & 0xffff));   // as a word
        desc.SetCount(wire.Count);
        desc.SetStatus(wire.Health);
        desc.SetEquipped(wire.Equipped);
        // No setter for Mission; it is stored straight into the struct.
        desc.Mission = (wire.Mission != 0);
        if (wire.HardpointSize != 0)
        {
            // StringAlloc interns the name in Common.dll's string cache so the EquipDesc keeps a
            // permanent pointer; the CacheString temporary is one pointer wide.
            CacheString interned;
            interned.Value = StringAlloc(wire.Hardpoint, false);
            desc.SetHardpoint(interned);
        }
        else
        {
            desc.MakeInternal();
        }
        client->SendServerSetAddItem(LOCAL_CLIENT_ID, (int)wire.AddResult, desc);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x2f FLPACKET_SERVER_SETREMOVEITEM
// ===========================================================================
void Fill(CServerSetRemoveItemPacket& packet, int removeResult, unsigned short itemID, int count)
{
    PayloadServerSetRemoveItem& wire = packet.Wire;
    wire.RemoveResult = (unsigned int)removeResult;
    // Zero-extended into the dword.
    wire.ItemID = itemID;
    wire.Count = (unsigned int)count;
}

// Helpers local to this file.
namespace
{
    bool DeliverSetRemoveItem(const CServerSetRemoveItemPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerSetRemoveItem& wire = packet.Wire;
        client->SendServerSetRemoveItem(LOCAL_CLIENT_ID, (int)wire.RemoveResult,
                                        (unsigned short)(wire.ItemID & 0xffff),
                                        (int)wire.Count);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x31 FLPACKET_SERVER_EXPLODEASTEROIDMINE
// ===========================================================================
// The payload is the argument record, Server.dll's MineExplosion (built by
// CSrvMedMine::Update).
void Fill(CServerExplodeAsteroidMinePacket& packet, const MineExplosion& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    bool DeliverExplodeAsteroidMine(const CServerExplodeAsteroidMinePacket& packet,
                                    IClient* client, IChatClient*)
    {
        client->SendServerExplodeAsteroidMine(LOCAL_CLIENT_ID, packet.Wire);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x33 FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE
// The "1" travels by reference here.
// ===========================================================================
// The byte index widens to a dword, the state is cut to a word.
void Fill(CServerSetMissionObjectiveStatePacket& packet, const ServerMissionObjectiveStateInfo& info)
{
    PayloadServerSetMissionObjectiveState& wire = packet.Wire;
    wire.MissionID = info.MissionID;
    wire.ObjectiveIndex = (unsigned int)info.ObjectiveIndex;
    wire.State = (unsigned short)(info.State & 0xffff);
}

// Helpers local to this file.
namespace
{
    bool DeliverSetMissionObjectiveState(const CServerSetMissionObjectiveStatePacket& packet,
                                         IClient* client, IChatClient*)
    {
        const PayloadServerSetMissionObjectiveState& wire = packet.Wire;
        ServerMissionObjectiveStateInfo info = {};
        info.MissionID = wire.MissionID;
        // The dword index cut back to its byte.
        info.ObjectiveIndex = (unsigned char)(wire.ObjectiveIndex & 0xff);
        info.State = (unsigned int)wire.State;
        client->SendServerSetMissionObjectiveState(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x38 FLPACKET_SERVER_ITEMTRACTORED
// ===========================================================================
void Fill(CServerItemTractoredPacket& packet, const PayloadServerItemTractored& info)
{
    PayloadServerItemTractored& wire = packet.Wire;
    wire.LootID = info.LootID;
    wire.ShipID = info.ShipID;
    wire.TractorEquipID = info.TractorEquipID;
    wire.UnitsTaken = info.UnitsTaken;
}

// Helpers local to this file.
namespace
{
    bool DeliverItemTractored(const CServerItemTractoredPacket& packet,
                              IClient* client, IChatClient*)
    {
        client->SendServerItemTractored(LOCAL_CLIENT_ID, packet.Wire);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x3c FLPACKET_SERVER_REPAIROBJECT
// LOCAL_CLIENT_ID is passed by value here, unlike most of its neighbouring methods.
// ===========================================================================
void Fill(CServerRepairObjectPacket& packet, const ServerRepairObjectInfo& info)
{
    PayloadServerRepairObject& wire = packet.Wire;
    wire.EquipID = (unsigned int)info.EquipID;
    wire.ObjectID = info.ObjectID;
    wire.Points = info.Points;
}

// Helpers local to this file.
namespace
{
    bool DeliverRepairObject(const CServerRepairObjectPacket& packet, IClient* client,
                             IChatClient*)
    {
        const PayloadServerRepairObject& wire = packet.Wire;
        ServerRepairObjectInfo info = {};
        info.ObjectID = wire.ObjectID;
        // The dword cut back to its word.
        info.EquipID = (unsigned short)(wire.EquipID & 0xffff);
        info.Points = wire.Points;
        client->SendServerRepairObject(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x41 FLPACKET_SERVER_BURNFUSE
// ===========================================================================
// Built by CSrvEqObj::LightFuse / UnlightFuse. The payload is the argument record; its pads
// stay zero.
void Fill(CServerBurnFusePacket& packet, const ServerBurnFuseInfo& info)
{
    ServerBurnFuseInfo& wire = packet.Wire;
    wire.SourceID = info.SourceID;
    wire.ObjectID = info.ObjectID;
    wire.FuseID = info.FuseID;
    wire.SubObjID = info.SubObjID;
    wire.AtT = info.AtT;
    wire.Lifetime = info.Lifetime;
    wire.Lit = info.Lit;
}

// Helpers local to this file.
namespace
{
    bool DeliverBurnFuse(const CServerBurnFusePacket& packet, IClient* client,
                         IChatClient*)
    {
        client->SendServerBurnFuse(LOCAL_CLIENT_ID, packet.Wire);
        return true;
    }

    // ===========================================================================
    // ch2 0x43 FLPACKET_SERVER_SET_STORY_CUE
    // Both the session id and the payload dword travel by reference.
    // ===========================================================================
    bool DeliverSetStoryCue(const CServerSetStoryCuePacket& packet, IClient* client,
                            IChatClient*)
    {
        client->SendServerSetStoryCue(LOCAL_CLIENT_ID, packet.Wire.Field_0x00);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x44 FLPACKET_SERVER_REQUEST_RETURNED
// ===========================================================================
// The three ints are cut to their low bytes.
void Fill(CServerRequestReturnedPacket& packet, unsigned int shipID, int requestType, int response,
          int extra)
{
    PayloadServerRequestReturned& wire = packet.Wire;
    wire.ShipID = shipID;
    wire.RequestType = (unsigned char)(requestType & 0xff);
    wire.Response = (signed char)(response & 0xff);
    wire.Extra = (signed char)(extra & 0xff);
}

// Helpers local to this file.
namespace
{
    // The request type is unsigned. Both reply bytes keep their sign.
    bool DeliverRequestReturned(const CServerRequestReturnedPacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadServerRequestReturned& wire = packet.Wire;
        client->SendServerRequestReturned(LOCAL_CLIENT_ID,
                       wire.ShipID,
                       (int)wire.RequestType,       // zero-extended
                       (int)wire.Response,       // sign-extended
                       (int)wire.Extra);      // sign-extended
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x46 FLPACKET_SERVER_MARKOBJ
// ===========================================================================
void Fill(CServerMarkObjPacket& packet, unsigned int objectID, int markType)
{
    packet.Wire.ObjectID = objectID;
    packet.Wire.MarkType = (unsigned char)(markType & 0xff);
}

// Helpers local to this file.
namespace
{
    bool DeliverMarkObj(const CServerMarkObjPacket& packet, IClient* client,
                        IChatClient*)
    {
        const PayloadServerMarkObj& wire = packet.Wire;
        client->SendServerMarkObj(LOCAL_CLIENT_ID, wire.ObjectID, (int)wire.MarkType);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x47 FLPACKET_SERVER_CFGINTERFACENOTIFICATION
// ===========================================================================
void Fill(CServerCfgInterfaceNotificationPacket& packet,
          const PayloadServerCfgInterfaceNotification& info)
{
    PayloadServerCfgInterfaceNotification& wire = packet.Wire;
    wire.NotifType = info.NotifType;
    wire.Param = info.Param;
    wire.Enable = info.Enable;
}

// Helpers local to this file.
namespace
{
    bool DeliverCfgInterfaceNotification(const CServerCfgInterfaceNotificationPacket& packet,
                                         IClient* client, IChatClient*)
    {
        const PayloadServerCfgInterfaceNotification& wire = packet.Wire;
        PayloadServerCfgInterfaceNotification info = {};
        info.NotifType = wire.NotifType;
        info.Param = wire.Param;
        // Delivered as 0 or 1.
        info.Enable = (unsigned char)((wire.Enable != 0) ? 1 : 0);
        client->SendServerCfgInterfaceNotification(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x49 FLPACKET_SERVER_SETHULLSTATUS
// ===========================================================================
void Fill(CServerSetHullStatusPacket& packet, float hullStatus)
{
    packet.Wire.HullStatus = hullStatus;
}

// ===========================================================================
// ch2 0x4a FLPACKET_SERVER_SETGUIDEDTARGET
// ===========================================================================
void Fill(CServerSetGuidedTargetPacket& packet, unsigned int guidedID, unsigned int targetID,
          unsigned short targetSubObjID)
{
    PayloadServerSetGuidedTarget& wire = packet.Wire;
    wire.GuidedID = guidedID;
    wire.TargetID = targetID;
    wire.TargetSubObjID = targetSubObjID;
}

// Helpers local to this file.
namespace
{
    bool DeliverSetGuidedTarget(const CServerSetGuidedTargetPacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadServerSetGuidedTarget& wire = packet.Wire;
        client->SendServerSetGuidedTarget(LOCAL_CLIENT_ID, wire.GuidedID, wire.TargetID, wire.TargetSubObjID);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x4b FLPACKET_SERVER_SET_CAMERA
// ===========================================================================
// The payload is the argument record, copied whole.
void Fill(CServerSetCameraPacket& packet, const PayloadServerSetCamera& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    bool DeliverSetCamera(const CServerSetCameraPacket& packet, IClient* client,
                          IChatClient*)
    {
        client->SendServerSetCamera(LOCAL_CLIENT_ID, packet.Wire);
        return true;
    }

    // ===========================================================================
    // ch2 0x4c FLPACKET_SERVER_REVERT_CAMERA / 0x58 FLPACKET_SERVER_CANCEL_MUSIC
    // Empty payloads. 0x4c takes the "1" by reference, 0x58 takes it by value.
    // ===========================================================================
    bool DeliverRevertCamera(const CServerRevertCameraPacket&, IClient* client,
                             IChatClient*)
    {
        client->SendServerRevertCamera(LOCAL_CLIENT_ID);
        return true;
    }

    bool DeliverCancelMusic(const CServerCancelMusicPacket&, IClient* client,
                            IChatClient*)
    {
        client->SendServerCancelMusic(LOCAL_CLIENT_ID);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x51 FLPACKET_SERVER_USE_ITEM
// ===========================================================================
void Fill(CServerUseItemPacket& packet, const PayloadServerUseItem& info)
{
    PayloadServerUseItem& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.EquipID = info.EquipID;
    wire.Count = info.Count;
}

// Helpers local to this file.
namespace
{
    bool DeliverUseItem(const CServerUseItemPacket& packet, IClient* client,
                        IChatClient*)
    {
        client->SendServerUseItem(LOCAL_CLIENT_ID, packet.Wire);
        return true;
    }
} // namespace

// Types and helpers local to this file.
namespace
{
// ch2 0x49 FLPACKET_SERVER_SETHULLSTATUS.
bool DeliverSetHullStatus(const CServerSetHullStatusPacket& packet,
                          IClient* client, IChatClient*)
{
    client->SendServerSetHullStatus(LOCAL_CLIENT_ID, packet.Wire.HullStatus);
    return true;
}

// ch2 0x5a FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY: the payload byte, zero-extended.
bool DeliverGFMissionVendorWhyEmpty(const CServerGFMissionVendorWhyEmptyPacket& packet,
                                    IClient* client, IChatClient*)
{
    const PayloadServerByte& wire = packet.Wire;
    client->SendServerGFMissionVendorWhyEmpty(LOCAL_CLIENT_ID, (unsigned int)wire.Field_0x00);
    return true;
}

// ===========================================================================
// The four container types of channel 2 (Containers.h): 0x24 SETEQUIPMENT, 0x25 SETCARGO,
// 0x3d REMOTEOBJECTCARGOUPDATE and 0x48 SETCOLLISIONGROUPS.
//
// The first three carry one wire record per EquipDesc. SETEQUIPMENT and SETCARGO ship the
// whole vector; REMOTEOBJECTCARGOUPDATE leaves out every element whose equipped byte is set,
// and adds a flag byte and the object id. The SETCOLLISIONGROUPS payload is the list itself.
// ===========================================================================

// The equipment vector the client receives. The EquipDescs hold interned StringAlloc
// hardpoints, so nothing in the vector points into the packet.
EquipDescVector ToEquipDescVector(const RPCEquipWireList& equipment)
{
    EquipDescList items;
    equipment.ApplyTo(items, HardpointRule::SKIP_INTERNAL, false);
    return EquipDescVector(items);
}

// ch2 0x24 SETEQUIPMENT.
bool DeliverSetEquipment(const CServerSetEquipmentPacket& packet, IClient* client,
                         IChatClient*)
{
    client->SendServerSetEquipment(LOCAL_CLIENT_ID, ToEquipDescVector(packet.Wire));
    return true;
}

// ch2 0x25 SETCARGO -- same fill and receiver as SETEQUIPMENT, one IClient slot apart.
bool DeliverSetCargo(const CServerSetCargoPacket& packet, IClient* client,
                     IChatClient*)
{
    client->SendServerSetCargo(LOCAL_CLIENT_ID, ToEquipDescVector(packet.Wire));
    return true;
}

// ch2 0x3d REMOTEOBJECTCARGOUPDATE.
bool DeliverRemoteObjectCargoUpdate(const CServerRemoteObjectCargoUpdatePacket& packet,
                                    IClient* client, IChatClient*)
{
    const PayloadServerRemoteObjectCargoUpdate& wire = packet.Wire;
    client->SendServerRemoteObjectCargoUpdate(LOCAL_CLIENT_ID, wire.ObjectID,
                                              ToEquipDescVector(wire.Equipment), wire.Flag);
    return true;
}

// ch2 0x48 SETCOLLISIONGROUPS.
bool DeliverSetCollisionGroups(const CServerSetCollisionGroupsPacket& packet,
                               IClient* client, IChatClient*)
{
    client->SendServerSetCollisionGroups(LOCAL_CLIENT_ID, packet.Wire);
    return true;
}

// ch2 0x01 FLPACKET_SERVER_CONNECTRESPONSE.
bool DeliverConnectResponse(const CServerConnectResponsePacket& packet,
                            IClient* client, IChatClient*)
{
    const PayloadServerConnectResponse& wire = packet.Wire;
    // The one channel-2 case with no leading 1 -- the payload dword goes alone.
    client->OnConnect(wire.ClientID);
    return true;
}

// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED.
bool DeliverCharSelectVerified(const CServerCharSelectVerifiedPacket& packet,
                               IClient* client, IChatClient*)
{
    client->SendServerCharSelectVerified(LOCAL_CLIENT_ID, packet.Wire);
    return true;
}

// ch2 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN
bool DeliverSystemSwitchIn(const CServerSystemSwitchInPacket& packet,
                           IClient* client, IChatClient*)
{
    client->SendServerSystemSwitchIn(LOCAL_CLIENT_ID, packet.Wire);
    return true;
}

// ch2 0x2a FLPACKET_SERVER_ADJUSTATTITUDE.
bool DeliverAdjustAttitude(const CServerAdjustAttitudePacket& packet,
                           IClient* client, IChatClient*)
{
    client->SendServerAdjustAttitude(LOCAL_CLIENT_ID, packet.Wire);
    return true;
}

// ch2 0x53 FLPACKET_SERVER_FORMATION_UPDATE.
bool DeliverFormationUpdate(const CServerFormationUpdatePacket& packet,
                            IClient* client, IChatClient*)
{
    client->SendServerFormationUpdate(LOCAL_CLIENT_ID, packet.Wire.LeaderID, packet.Wire.Offset);
    return true;
}

// ch2 0x57 FLPACKET_SERVER_SET_MUSIC.
bool DeliverSetMusic(const CServerSetMusicPacket& packet, IClient* client,
                     IChatClient*)
{
    const PayloadServerSetMusic& wire = packet.Wire;
    // The byte is pushed zero-extended; the sender only ever stores 0/1 there.
    client->SendServerSetMusic(LOCAL_CLIENT_ID, wire.SpaceMusic, wire.DangerMusic, wire.BattleMusic, wire.OverrideMusic,
                               wire.NoLoop != 0, wire.Fade);
    return true;
}

// The player list's name copy: null test, then _wcsdup. The packet's destructor frees with the
// matching allocator.
wchar_t* RPCDupWide(const wchar_t* text)
{
    if (text == nullptr)
    {
        return nullptr;
    }
    wchar_t* copy = _wcsdup(text);
    if (copy == nullptr)
    {
        throw std::bad_alloc();
    }
    return copy;
}

// ch2 0x52 FLPACKET_SERVER_PLAYERLIST.
bool DeliverPlayerList(const CServerPlayerListPacket& packet, IClient* client,
                       IChatClient*)
{
    const PayloadServerPlayerList& wire = packet.Wire;
    if (wire.Kind == PLAYER_LIST_KIND_CLEAR)
    {
        client->SendServerPlayerListClear(LOCAL_CLIENT_ID);
        return true;
    }
    if (wire.Kind == PLAYER_LIST_KIND_ENTRY)
    {
        client->SendServerPlayerListAdd(LOCAL_CLIENT_ID, wire.Name, wire.PlayerID, wire.AlreadyPresent != 0);
        return true;
    }
    if (wire.Kind == PLAYER_LIST_KIND_DROP)
    {
        client->SendServerPlayerListRemove(LOCAL_CLIENT_ID, wire.PlayerID);
        return true;
    }
    // Any other kind (the constructor's 3 included) is discarded with no call.
    return false;
}
}  // namespace

// ch2 0x5a FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY: the reason's low byte.
void Fill(CServerGFMissionVendorWhyEmptyPacket& packet, unsigned int reason)
{
    packet.Wire.Field_0x00 = (unsigned char)(reason & 0xff);
}

// ch2 0x24 SETEQUIPMENT.
void Fill(CServerSetEquipmentPacket& packet, const EquipDescVector& equipment)
{
    packet.Wire.AddItems(equipment, true);
}

// ch2 0x25 SETCARGO.
void Fill(CServerSetCargoPacket& packet, const EquipDescVector& cargo)
{
    packet.Wire.AddItems(cargo, true);
}

// ch2 0x3d REMOTEOBJECTCARGOUPDATE: only remote cargo updates filter out equipped items.
void Fill(CServerRemoteObjectCargoUpdatePacket& packet, unsigned int objectID,
          const EquipDescVector& cargo, unsigned char flag)
{
    packet.Wire.Flag = flag;
    packet.Wire.ObjectID = objectID;
    packet.Wire.Equipment.AddItems(cargo, false);
}

// ch2 0x48 SETCOLLISIONGROUPS. The payload is a copy of the caller's list, Server.dll's
// PlayerData::CollisionGroups.
void Fill(CServerSetCollisionGroupsPacket& packet, const std::list<CollisionGroupDesc>& groups)
{
    packet.Wire = groups;
}

// ch2 0x01 FLPACKET_SERVER_CONNECTRESPONSE. The sender lives inside the message pump, not in
// an IClient method, and the payload is a literal.
void Fill(CServerConnectResponsePacket& packet)
{
    packet.Wire.ClientID = LOCAL_CLIENT_ID;
}

// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED. The payload is the argument record; its
// Field_0x04, which the sender's caller does not write, is not copied and stays zero.
void Fill(CServerCharSelectVerifiedPacket& packet, const ServerCharSelectVerifiedInfo& info)
{
    packet.Wire.VibeHandle = info.VibeHandle;
    packet.Wire.ServerTime = info.ServerTime;
}

// ch2 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN: the argument record, copied whole.
void Fill(CServerSystemSwitchInPacket& packet, const PayloadServerSystemSwitchIn& info)
{
    packet.Wire = info;
}

// ch2 0x2a FLPACKET_SERVER_ADJUSTATTITUDE.
void Fill(CServerAdjustAttitudePacket& packet, const PayloadServerAdjustAttitude& info)
{
    packet.Wire.VibeHandle = info.VibeHandle;
    packet.Wire.Attitude = info.Attitude;
}

// ch2 0x53 FLPACKET_SERVER_FORMATION_UPDATE.
void Fill(CServerFormationUpdatePacket& packet, unsigned int leaderID, const Vector& offset)
{
    packet.Wire.LeaderID = leaderID;
    packet.Wire.Offset = offset;
}

// ch2 0x57 FLPACKET_SERVER_SET_MUSIC.
void Fill(CServerSetMusicPacket& packet, unsigned int spaceMusic, unsigned int dangerMusic,
          unsigned int battleMusic, unsigned int overrideMusic, bool flag, float fade)
{
    PayloadServerSetMusic& wire = packet.Wire;
    wire.SpaceMusic = spaceMusic;
    wire.DangerMusic = dangerMusic;
    wire.BattleMusic = battleMusic;
    wire.OverrideMusic = overrideMusic;
    wire.NoLoop = (unsigned char)(flag ? 1 : 0);
    wire.Fade = fade;
}

// ===========================================================================
// ch2 0x52 FLPACKET_SERVER_PLAYERLIST -- three senders, three methods, one dword of
// discriminator (Kind).
//
// Each sender writes its own kind. Name, PlayerID and AlreadyPresent start zero; each fill
// sets only what its kind carries.
// ===========================================================================
void Fill(CServerPlayerListPacket& packet, PlayerListAdd, const wchar_t* name,
          unsigned int playerID, bool alreadyPresent)
{
    PayloadServerPlayerList& wire = packet.Wire;
    wire.Kind = PLAYER_LIST_KIND_ENTRY;
    wire.Name = RPCDupWide(name);
    wire.PlayerID = playerID;
    wire.AlreadyPresent = (unsigned char)(alreadyPresent ? 1 : 0);
}

// PLAYER_LIST_KIND_DROP never carries a name.
void Fill(CServerPlayerListPacket& packet, PlayerListRemove, unsigned int playerID)
{
    packet.Wire.Kind = PLAYER_LIST_KIND_DROP;
    packet.Wire.PlayerID = playerID;
}

void Fill(CServerPlayerListPacket& packet, PlayerListClear)
{
    packet.Wire.Kind = PLAYER_LIST_KIND_CLEAR;
}

// ===========================================================================
// ch2 0x54 FLPACKET_SERVER_MISCOBJUPDATE -- eight senders, eight slots, a two-byte
// bitmask (Flags). See the flag/setter table in PayloadChannel2Records.h.
// ===========================================================================

// Sets the text flag even for an empty message of the day.
// Retail: 0x06d98b20
void PayloadServerMiscObjUpdate::SetText(const std::wstring& source)
{
    Flags = (unsigned short)(Flags | MISC_OBJ_UPDATE_FLAG_TEXT);
    Text.assign(source, 0, std::wstring::npos);
}

// Called once per element; an empty vector leaves the flag clear and the
// receiver never calls SendServerMiscObjUpdateFormation.
// Retail: 0x06d98cf0
void PayloadServerMiscObjUpdate::AddID(unsigned int value)
{
    Flags = (unsigned short)(Flags | MISC_OBJ_UPDATE_FLAG_IDS);
    IDs.push_back(value);
    // Every push_back stores the low byte of the new size in IDCount, the wire count.
    IDCount = (unsigned char)(IDs.size() & 0xff);
}

// Each fill ORs its flags into the bitmask, which starts clear, and stores its fields.
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateObjectGroup, unsigned int objectID,
          unsigned int groupID)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_OBJECT_ID);
    wire.ObjectID = objectID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_GROUP_ID);
    wire.GroupID = groupID;
}

// The only pair setter.
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMission, unsigned int missionID,
          unsigned int missionSetBy)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_MISSION);
    wire.MissionID = missionID;
    wire.MissionSetBy = missionSetBy;
}

// The message of the day (from Server's PlayerDB::SetMOTD).
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMotd, const std::wstring& motd)
{
    packet.Wire.SetText(motd);
}

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateAffiliation, unsigned int objectID,
          unsigned int affiliation)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_OBJECT_ID);
    wire.ObjectID = objectID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_AFFILIATION);
    wire.Affiliation = affiliation;
}

// The rank is cut to a word.
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateRank, unsigned int playerID, int rank)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
    wire.PlayerID = playerID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_RANK);
    wire.Rank = (unsigned short)(rank & 0xffff);
}

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdatePlayerGroup, unsigned int playerID,
          unsigned int groupID)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
    wire.PlayerID = playerID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_GROUP_ID);
    wire.GroupID = groupID;
}

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateSystem, unsigned int playerID,
          unsigned int systemID)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
    wire.PlayerID = playerID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_SYSTEM_ID);
    wire.SystemID = systemID;
}

// AddID per element.
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateFormation,
          const std::vector<unsigned int>& memberIDs)
{
    for (std::vector<unsigned int>::const_iterator it = memberIDs.begin(); it != memberIDs.end();
         ++it)
    {
        packet.Wire.AddID(*it);
    }
}

// Helpers local to this file.
namespace
{
    // The receiver's seven tests, in this order; more than one can fire from one packet.
    bool DeliverMiscObjUpdate(const CServerMiscObjUpdatePacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerMiscObjUpdate* wire = &packet.Wire;
        bool delivered = false;

        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0)
        {
            client->SendServerMiscObjUpdateAffiliation(LOCAL_CLIENT_ID, wire->ObjectID, wire->Affiliation);
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0)
        {
            if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0)
            {
                client->SendServerMiscObjUpdatePlayerGroup(LOCAL_CLIENT_ID, wire->PlayerID, wire->GroupID);
            }
            else
            {
                client->SendServerMiscObjUpdateObjectGroup(LOCAL_CLIENT_ID, wire->ObjectID, wire->GroupID);
            }
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0)
        {
            client->SendServerMiscObjUpdateMission(LOCAL_CLIENT_ID, wire->MissionID, wire->MissionSetBy);
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0)
        {
            // The string inside the packet is passed by address, not copied out.
            client->SendServerMiscObjUpdateMotd(LOCAL_CLIENT_ID, wire->Text);
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0)
        {
            // Zero-extended.
            client->SendServerMiscObjUpdateRank(LOCAL_CLIENT_ID, wire->PlayerID, (int)wire->Rank);
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0)
        {
            client->SendServerMiscObjUpdateSystem(LOCAL_CLIENT_ID, wire->PlayerID, wire->SystemID);
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0)
        {
            // Passed by address.
            client->SendServerMiscObjUpdateFormation(LOCAL_CLIENT_ID, wire->IDs);
            delivered = true;
        }
        return delivered;
    }
} // namespace

// ===========================================================================
// The channel-2 payloads that carry a container, a permutation or a verbatim struct. The
// per-type layout notes are next to the structs in PayloadChannel2Records.h.
// ===========================================================================

// ===========================================================================
// ch2 0x05 FLPACKET_SERVER_DAMAGEOBJECT
// The 1 travels by value on both sides.
//
// IServerImpl::HandleDamageObject is not on the HandlePacket path: the receiver case
// inlines the same logic.
// ===========================================================================
// The damage is Common's DamageList, as both Server.dll senders push it: the list plus the
// four tail fields, i.e. DamageList::operator=.
void Fill(CDAPDamageSpaceObj& packet, unsigned int objectID, const DamageList& damage)
{
    packet.Wire.ObjectID = objectID;
    packet.Wire.Damage = damage;
}

// Helpers local to this file.
namespace
{
    bool DeliverDamageObject(const CDAPDamageSpaceObj& packet, IClient* client,
                             IChatClient*)
    {
        const PayloadServerDamageObject* wire = &packet.Wire;
        // The destination DamageList lives on the stack and is torn down after the call.
        DamageList local;
        local = wire->Damage;
        client->SendServerDamageObject(LOCAL_CLIENT_ID, wire->ObjectID, local);
        return true;
    }
} // namespace

// The body of IServerImpl::HandleDamageObject, the exported member IServerImpl.cpp forwards
// to. Same as the HandlePacket case except the client method's first argument is the third
// parameter instead of LOCAL_CLIENT_ID, and a null packet returns false.
bool RPCHandleDamageObject(const CDAPacket* packet, IClient* client, unsigned int clientID)
{
    if (packet == nullptr)
    {
        return false;
    }
    const PayloadServerDamageObject* wire =
        &static_cast<const CDAPDamageSpaceObj*>(packet)->Wire;
    DamageList local;
    local = wire->Damage;
    client->SendServerDamageObject(clientID, wire->ObjectID, local);
    return true;
}

// ===========================================================================
// ch2 0x28 FLPACKET_SERVER_CREATELOOT
// LOCAL_CLIENT_ID travels by value on both sides.
// ===========================================================================
// The argument is Server.dll's ServerCreateLootRequest with its array of ServerLootDesc
// (CreateInfo.h).

// Copies each loot item into a record.
void Fill(CServerCreateLootPacket& packet, const ServerCreateLootRequest& info)
{
    PayloadServerCreateLoot* wire = &packet.Wire;
    wire->OwnerID = info.OwnerID;
    wire->Kind = (unsigned char)info.Kind;

    const unsigned int count = info.Count;                             // a byte
    for (unsigned int i = 0; i < count; ++i)
    {
        const ServerLootDesc& in = info.Items[i];
        RPCLootWireRecord out = {};
        out.LootID = in.LootID;
        out.ContentsNickname = in.ContentsNickname;
        out.ContentsHitPts = in.ContentsHitPts;
        // The units cut to a word.
        out.Units = (unsigned short)(in.Units & 0xffff);
        out.ContainerNickname = in.ContainerNickname;
        out.HitPts = in.HitPts;
        out.NameOverride = in.NameOverride;
        out.Position = in.Position;
        out.Velocity = in.Velocity;
        out.Orientation = in.Orientation;
        out.MarkedBy = in.MarkedBy;
        out.Temporary = in.Temporary;
        wire->Items.push_back(out);
    }
}

// Helpers local to this file.
namespace
{
    // The client receives a temporary array with the X and Y orientation components exchanged.
    bool DeliverCreateLoot(const CServerCreateLootPacket& packet, IClient* client,
                           IChatClient*)
    {
        const PayloadServerCreateLoot* wire = &packet.Wire;
        if (wire->Items.empty())
        {
            // An empty list drops the packet; the slot is never called.
            return true;
        }
        // The list holds at most 255 items: the CREATELOOT fill walks the request's one-byte
        // Count. Only the low byte of the list size is kept, as array length and as the count
        // handed on.
        const unsigned int count = (unsigned int)wire->Items.size() & 0xff;
        // Every element starts zeroed.
        std::vector<ServerLootDesc> items(count);
        for (unsigned int index = 0; index < count; ++index)
        {
            const RPCLootWireRecord& in = wire->Items[index];
            ServerLootDesc& out = items[index];
            out.LootID = in.LootID;
            out.ContentsNickname = in.ContentsNickname;
            out.ContentsHitPts = in.ContentsHitPts;
            out.Units = (unsigned int)in.Units;
            out.ContainerNickname = in.ContainerNickname;
            out.HitPts = in.HitPts;
            out.NameOverride = in.NameOverride;
            out.Position = in.Position;
            out.Velocity = in.Velocity;
            // X and Y of the orientation trade places (packet_format_quirks.md 3.4).
            out.Orientation.w = in.Orientation.w;
            out.Orientation.x = in.Orientation.y;
            out.Orientation.y = in.Orientation.x;
            out.Orientation.z = in.Orientation.z;
            out.MarkedBy = in.MarkedBy != 0;
            out.Temporary = in.Temporary != 0;
        }

        ServerCreateLootRequest info = {};
        info.OwnerID = wire->OwnerID;
        info.Kind = (LootCreateKind)wire->Kind;
        info.Items = items.data();
        info.Count = (unsigned char)count;
        client->SendServerCreateLoot(LOCAL_CLIENT_ID, info);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x2d FLPACKET_SERVER_CREATECOUNTER
// The payload is the argument record, as for CREATEMINE. LOCAL_CLIENT_ID is by reference.
// ===========================================================================
void Fill(CServerCreateCounterPacket& packet, const ServerCreateProjectileInfo& info)
{
    FillProjectile(packet.Wire, info);
}

// Helpers local to this file.
namespace
{
    bool DeliverCreateCounter(const CServerCreateCounterPacket& packet,
                              IClient* client, IChatClient*)
    {
        client->SendServerCreateCounter(LOCAL_CLIENT_ID, packet.Wire);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x37 FLPACKET_SERVER_CREATEGUIDED
// The payload is the argument record; its pads stay zero. LOCAL_CLIENT_ID is by reference.
// ===========================================================================
void Fill(CServerCreateGuidedPacket& packet, const ServerCreateGuidedInfo& info)
{
    ServerCreateGuidedInfo& wire = packet.Wire;
    wire.ObjID = info.ObjID;
    wire.Position = info.Position;
    wire.Orientation = info.Orientation;
    wire.TargetID = info.TargetID;
    wire.TargetSubObjID = info.TargetSubObjID;
    wire.ArchetypeNickname = info.ArchetypeNickname;
    wire.OwnerPlayer = info.OwnerPlayer;
    wire.OwnerID = info.OwnerID;
    wire.SubObjID = info.SubObjID;
}

// Helpers local to this file.
namespace
{
    bool DeliverCreateGuided(const CServerCreateGuidedPacket& packet, IClient* client,
                             IChatClient*)
    {
        client->SendServerCreateGuided(LOCAL_CLIENT_ID, packet.Wire);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT
// LOCAL_CLIENT_ID is by value here.
// ===========================================================================
void Fill(CServerRequestSpaceScriptPacket& packet, const ServerRequestSpaceScriptInfo& info)
{
    PayloadServerRequestSpaceScript& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    // The argument record holds the position as float bits.
    wire.Position.x = BitCast<float>(info.PosXBits);
    wire.Position.y = BitCast<float>(info.PosYBits);
    wire.Position.z = BitCast<float>(info.PosZBits);
    // Only REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM and REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY
    // are mapped; any other value keeps the constructor's seed of 1, so it ships 1.
    if (info.CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM)
    {
        wire.CameraModeWire = SPACE_SCRIPT_CAMERA_WIRE_KEEP_TRANSFORM;
    }
    else if (info.CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY)
    {
        wire.CameraModeWire = SPACE_SCRIPT_CAMERA_WIRE_IDENTITY;
    }
    else
    {
        wire.CameraModeWire = SPACE_SCRIPT_CAMERA_WIRE_KEEP_TRANSFORM;
    }

    // Name gets the pointer, NameSize the count. A zero-length name ships nothing (the name is an inline array, so the null half of the guard never
    // fires).
    const unsigned int length = RPCStringLength(info.Name);
    if (length == 0)
    {
        wire.NameSize = 0;
        wire.Name = nullptr;
    }
    else
    {
        wire.Name = static_cast<char*>(RPCCopyBlock(info.Name, length + 1));
        wire.NameSize = length + 1;
    }
}

// Helpers local to this file.
namespace
{
    // A zero camera byte selects identity orientation. All other values keep the transform.
    bool DeliverRequestSpaceScript(const CServerRequestSpaceScriptPacket& packet,
                                   IClient* client, IChatClient*)
    {
        const PayloadServerRequestSpaceScript& wire = packet.Wire;
        ServerRequestSpaceScriptInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.PosXBits = BitCast<unsigned int>(wire.Position.x);
        info.PosYBits = BitCast<unsigned int>(wire.Position.y);
        info.PosZBits = BitCast<unsigned int>(wire.Position.z);
        info.CameraMode = (wire.CameraModeWire == SPACE_SCRIPT_CAMERA_WIRE_IDENTITY)
            ? REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY : REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
        // Copied up to and including the NUL with no bound, skipped on null. The rest of the
        // field is zero.
        if (wire.Name != nullptr)
        {
            char* dest = info.Name;
            unsigned int i = 0;
            do
            {
                dest[i] = wire.Name[i];
            } while (wire.Name[i++] != '\0');
        }
        client->SendServerRequestSpaceScript(LOCAL_CLIENT_ID, info);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x4e FLPACKET_SERVER_SETDIRECTIVE
// The payload is the argument struct, copied whole both ways. LOCAL_CLIENT_ID is by
// reference.
// ===========================================================================
void Fill(CServerSetDirectivePacket& packet, const PayloadServerSetDirective& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    bool DeliverSetDirective(const CServerSetDirectivePacket& packet, IClient* client,
                             IChatClient*)
    {
        client->SendServerSetDirective(LOCAL_CLIENT_ID, packet.Wire);
        return true;
    }

    // ===========================================================================
    // The flattened-FmtStr family: ch2 0x29, 0x2b, 0x34, 0x35, 0x45.
    //
    // The COMMON.DLL entry points used for this (Flatten, Unflatten, ~FmtStr,
    // Val::GetFlattenedSize) are declared in FmtStr.h; see the family section in
    // PayloadChannel2Records.h. RPCFlattenFmtStr / RPCUnflattenFmtStr live in
    // Containers.cpp (ch1 POP_UP_DIALOG uses the same pair).
    // ===========================================================================

} // namespace

// ===========================================================================
// ch2 0x29 FLPACKET_SERVER_SETREPUTATION
// The receiver calls the same method on the real IClient, so the argument struct
// round-trips: VibeHandle, Attitude and Affiliation, the relation array via the packet's
// list, both FmtStrs and the wide name. LOCAL_CLIENT_ID is by value.
// The sender omits Rank even when Reputation::Vibe::Get fills it.
// ===========================================================================

// Constants local to this file.
namespace
{
    // SETREPUTATION allocates four bytes for each two-byte character.
    constexpr int REPUTATION_NAME_BYTES_PER_CHARACTER = 4;
    // SENDCOMM stores four-byte text IDs.
    constexpr int TEXT_ID_SIZE_SHIFT = 2;
} // namespace

void Fill(CServerSetReputationPacket& packet, const ServerSetReputationInfo& info)
{
    // Stores go field by field into the freshly built packet; everything else keeps its
    // start value: the five masks 1, 2, 4, 8 and 0x10, a zero mask byte and a null display
    // name.
    PayloadServerSetReputation* wire = &packet.Wire;
    wire->VibeHandle = (unsigned int)info.VibeHandle;
    wire->Affiliation = info.Affiliation;
    // Size (6 + the Val sizes), bare operator new, FmtStr::Flatten.
    wire->NameABuffer = RPCFlattenFmtStr(info.NameA, wire->NameASize);
    wire->NameBBuffer = RPCFlattenFmtStr(info.NameB, wire->NameBSize);

    // An empty name needs no block.
    const wchar_t* nameSource = info.DisplayName;
    unsigned int nameChars = 0;
    while (nameSource[nameChars] != L'\0')
    {
        ++nameChars;
    }
    if (nameChars != 0)
    {
        const unsigned int total = nameChars + 1;
        wchar_t* nameBlock =
            static_cast<wchar_t*>(::operator new(total * REPUTATION_NAME_BYTES_PER_CHARACTER));
        for (unsigned int i = 0; i < total; ++i)
        {
            nameBlock[i] = nameSource[i];
        }
        wire->DisplayName = nameBlock;
        wire->DisplayNameLength = total;
    }

    wire->Relations.assign(info.Relations, info.Relations + info.RelationCount);
    wire->Attitude = info.Attitude;
}

// Helpers local to this file.
namespace
{
    // Passes a copy of the relations with their count as a byte.
    bool DeliverSetReputation(const CServerSetReputationPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerSetReputation& wire = packet.Wire;

        // Rank is not sent: it is delivered as 0.
        ServerSetReputationInfo info = {};
        info.VibeHandle = (int)wire.VibeHandle;
        info.Attitude = wire.Attitude;
        info.Affiliation = wire.Affiliation;

        RPCUnflattenFmtStr(info.NameA, wire.NameABuffer, wire.NameASize);
        RPCUnflattenFmtStr(info.NameB, wire.NameBBuffer, wire.NameBSize);

        // A longer name than the record holds is cut.
        if (wire.DisplayName != nullptr)
        {
            const unsigned int nameLength = sizeof(info.DisplayName) / sizeof(info.DisplayName[0]);
            wcsncpy(info.DisplayName, wire.DisplayName, nameLength - 1);
            info.DisplayName[nameLength - 1] = L'\0';
        }

        // The whole list is copied; its size ships as a byte count. An empty list goes out as a
        // null array.
        std::vector< ::Reputation::Relation> items(wire.Relations);
        info.RelationCount = (unsigned char)(items.size() & 0xff);
        info.Relations = items.empty() ? nullptr : items.data();

        client->SendServerSetReputation(LOCAL_CLIENT_ID, info);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x2b FLPACKET_SERVER_SETGROUPFEELINGS
// The receiver calls the same method. No FmtStr: the name is a narrow string written with
// operator new + strncpy (the count in NameSize) and read back by strncpy. The relations travel
// as in 0x29.
// ===========================================================================
void Fill(CServerSetGroupFeelingsPacket& packet, const ServerSetGroupFeelingsInfo& info)
{
    PayloadServerSetGroupFeelings* wire = &packet.Wire;

    // Unbounded strlen+1 is both block size and count; no zero-length test, so an empty
    // name still ships one byte.
    unsigned int length = 0;
    while (info.Name[length] != '\0')
    {
        ++length;
    }
    const unsigned int total = length + 1;
    char* block = static_cast<char*>(::operator new(total));
    for (unsigned int i = 0; i < total; ++i)
    {
        block[i] = info.Name[i];
    }
    wire->Name = block;
    wire->NameSize = total;

    wire->Relations.assign(info.Relations, info.Relations + info.RelationCount);
}

// Helpers local to this file.
namespace
{
    // Passes a copy of the relations with their count as a byte.
    bool DeliverSetGroupFeelings(const CServerSetGroupFeelingsPacket& packet,
                                 IClient* client, IChatClient*)
    {
        const PayloadServerSetGroupFeelings& wire = packet.Wire;

        ServerSetGroupFeelingsInfo info = {};

        // A longer name than the record holds is cut.
        if (wire.Name != nullptr)
        {
            const unsigned int count = wire.NameSize < sizeof(info.Name) ? wire.NameSize : sizeof(info.Name);
            strncpy(info.Name, wire.Name, count);
            info.Name[sizeof(info.Name) - 1] = '\0';
        }

        // The receiver copies the relations.
        std::vector< ::Reputation::Relation> items(wire.Relations);
        info.RelationCount = (unsigned char)(items.size() & 0xff);
        info.Relations = items.empty() ? nullptr : items.data();

        client->SendServerSetGroupFeelings(LOCAL_CLIENT_ID, info);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE
// The receiver calls the same method. The index byte is zero-extended to a dword going out and read back as a byte. The
// literal 1 travels by reference.
// ===========================================================================
void Fill(CServerReplaceMissionObjectivePacket& packet,
          const ServerReplaceMissionObjectiveInfo& info)
{
    PayloadServerReplaceMissionObjective* wire =
        &packet.Wire;
    wire->MissionID = info.MissionID;
    wire->ObjectiveIndex = info.ObjectiveIndex;
    wire->TextBuffer = RPCFlattenFmtStr(info.Text, wire->TextSize);
}

// Helpers local to this file.
namespace
{
    // The packet carries the objective index and text. The client receives zero for the type.
    bool DeliverReplaceMissionObjective(const CServerReplaceMissionObjectivePacket& packet,
                                        IClient* client, IChatClient*)
    {
        const PayloadServerReplaceMissionObjective& wire = packet.Wire;

        ServerReplaceMissionObjectiveInfo info = {};
        info.MissionID = wire.MissionID;
        // The type is not sent: it is delivered as 0.
        info.ObjectiveType = 0;
        // The dword index cut back to its byte.
        info.ObjectiveIndex = (unsigned char)(wire.ObjectiveIndex & 0xff);
        RPCUnflattenFmtStr(info.Text, wire.TextBuffer, wire.TextSize);

        client->SendServerReplaceMissionObjective(LOCAL_CLIENT_ID, info);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x45 FLPACKET_SERVER_SET_MISSION_MESSAGE
// The receiver calls the same method. One FmtStr and one dword. LOCAL_CLIENT_ID is by
// reference.
// ===========================================================================
void Fill(CServerSetMissionMessagePacket& packet, const SetMissionMessageInfo& message)
{
    PayloadServerSetMissionMessage* wire = &packet.Wire;
    wire->TextBuffer = RPCFlattenFmtStr(message.Text, wire->TextSize);
    wire->Type = message.Type;
}

// Helpers local to this file.
namespace
{
    bool DeliverSetMissionMessage(const CServerSetMissionMessagePacket& packet,
                                  IClient* client, IChatClient*)
    {
        const PayloadServerSetMissionMessage& wire = packet.Wire;

        ServerSetMissionMessageInfo info;
        info.Type = wire.Type;
        RPCUnflattenFmtStr(info.Text, wire.TextBuffer, wire.TextSize);

        client->SendServerSetMissionMessage(LOCAL_CLIENT_ID, info);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES
// The receiver calls the same method. Two top-level FmtStrs and one record per objective.
// The receiver rebuilds the element array. LOCAL_CLIENT_ID is by reference.
// ===========================================================================
void Fill(CServerSetMissionObjectivesPacket& packet, const ServerSetMissionObjectivesInfo& info)
{
    PayloadServerSetMissionObjectives* wire =
        &packet.Wire;
    wire->MissionID = info.MissionID;
    wire->MissionType = info.MissionType;                   // zero-extended
    wire->TextABuffer = RPCFlattenFmtStr(info.Title, wire->TextASize);
    wire->TextBBuffer = RPCFlattenFmtStr(info.Description, wire->TextBSize);
    // The dword Count is the only bound. The room is reserved first, so every text block
    // belongs to a record in the packet as soon as it is made.
    const unsigned int count = info.Count;
    wire->Objectives.reserve(count);
    for (unsigned int i = 0; i < count; ++i)
    {
        wire->Objectives.push_back(RPCMissionObjectiveRecord());
        RPCMissionObjectiveRecord& record = wire->Objectives.back();
        record.State = (unsigned char)(info.Entries[i].State & 0xff);
        record.TextBuffer = RPCFlattenFmtStr(info.Entries[i].Text, record.TextSize);
    }
}

// Helpers local to this file.
namespace
{
    // Rebuilds a temporary array for the client.
    bool DeliverSetMissionObjectives(const CServerSetMissionObjectivesPacket& packet,
                                     IClient* client, IChatClient*)
    {
        const PayloadServerSetMissionObjectives* wire =
            &packet.Wire;

        ServerSetMissionObjectivesInfo info = {};
        info.MissionID = wire->MissionID;
        const unsigned int count = (unsigned int)wire->Objectives.size();
        info.Count = count;
        // The dword type cut back to its byte.
        info.MissionType = (unsigned char)(wire->MissionType & 0xff);

        RPCUnflattenFmtStr(info.Title, wire->TextABuffer, wire->TextASize);
        RPCUnflattenFmtStr(info.Description, wire->TextBBuffer, wire->TextBSize);

        // An empty list goes out as a null array.
        std::vector<ServerMissionObjectiveEntry> entries(count);
        for (unsigned int i = 0; i < count; ++i)
        {
            const RPCMissionObjectiveRecord& record = wire->Objectives[i];
            entries[i].State = record.State;
            RPCUnflattenFmtStr(entries[i].Text, record.TextBuffer, record.TextSize);
        }
        info.Entries = entries.empty() ? nullptr : entries.data();

        client->SendServerSetMissionObjectives(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x4d FLPACKET_SERVER_LOADHINT
// The receiver calls the same method. The object is a CCostumeHint (see PayloadChannel2Records.h).
//
// The sender calls Serialize and CleanUp through the object's own virtuals, so it takes any
// CBaseHint (the three virtuals are pure on CBaseHint), and IServer::LoadHint passes a
// CBaseHint*.
// ===========================================================================

// A module-local derived class, so that the object has rpclocal's own virtual table, as VC6
// gives a dllimport class: its deleting destructor runs COMMON's destructor and then
// rpclocal's operator delete, and Serialize / UnSerialize / CleanUp forward to COMMON's. It
// adds no members.
struct CRPCLocalCostumeHint final : public CCostumeHint
{
};

// Copies the serialized hint into packet storage before calling the hint's cleanup.
void Fill(CServerLoadHintPacket& packet, CBaseHint* hint)
{
    PayloadServerLoadHint* wire = &packet.Wire;

    // Serialize returns the byte count.
    unsigned char* serialized = nullptr;
    const unsigned int size = hint->Serialize(&serialized);
    // The copy.
    {
        void* block = ::operator new(size);
        unsigned char* dest = static_cast<unsigned char*>(block);
        for (unsigned int i = 0; i < size; ++i)
        {
            dest[i] = serialized[i];
        }
        wire->Buffer = block;
        wire->Size = size;
    }
    wire->Kind = hint->GetKind();

    hint->CleanUp(serialized);
}

// Helpers local to this file.
namespace
{

// Only a costume hint is reconstructed. Other kinds reach the client as a null pointer.
bool DeliverLoadHint(const CServerLoadHintPacket& packet, IClient* client,
                     IChatClient*)
{
    const PayloadServerLoadHint& wire = packet.Wire;

    CCostumeHint* hint = nullptr;
    if (wire.Kind == LOAD_HINT_KIND_COSTUME)
    {
        hint = new CRPCLocalCostumeHint;
        hint->UnSerialize(static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    // For a kind other than the costume the hint pointer goes out null, and the exe's handler
    // reads the hint's kind through it. LOCAL_CLIENT_ID travels by reference.
    client->SendServerLoadHint(LOCAL_CLIENT_ID, hint);

    delete hint;
    return true;
}

} // namespace

// ===========================================================================
// ch2 0x55 FLPACKET_SERVER_OBJECTCARGOUPDATE
// The receiver calls the same method and rebuilds a real EquipDesc through seven COMMON.DLL
// entry points.
// ===========================================================================
void Fill(CServerObjectCargoUpdatePacket& packet, unsigned int objectID, const EquipDesc& item)
{
    PayloadServerObjectCargoUpdate* wire = &packet.Wire;
    wire->ObjectID = objectID;
    wire->EquipID = item.ID;                              // word
    wire->ArchID = item.ArchID;
    wire->Count = (unsigned short)(item.Count & 0xffff);  // truncated to a word
    wire->Status = item.Health;
    // The Mission byte as stored, not normalised.
    wire->Mission = *reinterpret_cast<const unsigned char*>(&item.Mission);
}

// Helpers local to this file.
namespace
{

// Cargo updates omit the hardpoint and always describe an unequipped internal item.
bool DeliverObjectCargoUpdate(const CServerObjectCargoUpdatePacket& packet,
                              IClient* client, IChatClient*)
{
    const PayloadServerObjectCargoUpdate& wire = packet.Wire;

    EquipDesc desc;
    desc.SetID(wire.EquipID);
    desc.SetArchID(wire.ArchID);
    desc.SetCount((int)wire.Count);
    desc.SetStatus(wire.Status);
    desc.MakeInternal();
    desc.SetEquipped(false);
    // No setter: Mission is written directly, normalised to 0/1.
    desc.Mission = (wire.Mission != 0);

    client->SendServerObjectCargoUpdate(LOCAL_CLIENT_ID, wire.ObjectID, desc);
    return true;
}

} // namespace

// ===========================================================================
// ch2 0x4f FLPACKET_SERVER_SENDCOMM
// The sender supplies 23 argument dwords.
// ===========================================================================
void Fill(CServerSendCommPacket& packet, unsigned int senderID, unsigned int receiverID,
          unsigned int voiceID, const Costume& commCostume, unsigned int captionIDs,
          const unsigned int* textIDs, int textCount, unsigned int permutationIDs, float duration,
          bool receiverIsOwnShip)
{
    PayloadServerSendComm& wire = packet.Wire;
    wire.SenderID = senderID;
    wire.ReceiverID = receiverID;
    wire.VoiceID = voiceID;

    for (unsigned int i = 0; i < COSTUME_PART_COUNT; ++i)
    {
        wire.CommCostume.PartIDs[i] = commCostume.PartIDs[i];
    }
    // At most eight accessories. A larger count (a space_costume from another module's
    // pub::SpaceObj::SendComm) is stored as eight, as the multiplayer sender does
    // (CClientImpl::SendServerSendComm); a negative count gives none.
    int accessoryCount = (int)commCostume.AccessoryCount;
    if (accessoryCount < 0)
    {
        accessoryCount = 0;
    }
    else if (accessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
    {
        accessoryCount = (int)COSTUME_ACCESSORY_CAPACITY;
    }
    wire.CommCostume.AccessoryCount = (unsigned int)accessoryCount;
    for (int i = 0; i < accessoryCount; ++i)
    {
        wire.CommCostume.AccessoryIDs[i] = commCostume.AccessoryIDs[i];
    }

    wire.CaptionIDs = captionIDs;
    // The old TextIDs pointer is tested and freed.
    if (wire.TextIDs != nullptr)
    {
        ::operator delete(wire.TextIDs);
    }
    // A block of textCount dwords, copied out of textIDs. A negative count gets no block; the
    // receiver reads none.
    wire.TextIDs = nullptr;
    if (textCount >= 0)
    {
        wire.TextIDs =
            static_cast<unsigned int*>(::operator new((unsigned int)textCount << TEXT_ID_SIZE_SHIFT));
    }
    // Truncated to a byte here and sign-extended back by the receiver; both reproduced.
    wire.TextCount = (unsigned char)((unsigned int)textCount & 0xff);
    for (int i = 0; i < textCount; ++i)
    {
        wire.TextIDs[i] = textIDs[i];
    }

    wire.PermutationIDs = permutationIDs;
    wire.Duration = duration;
    wire.ReceiverIsOwnShip = (unsigned char)(receiverIsOwnShip ? 1 : 0);
}

// Helpers local to this file.
namespace
{

// The client receives a signed text count and a fixed false value for receiverIsOwnShip.
bool DeliverSendComm(const CServerSendCommPacket& packet, IClient* client,
                     IChatClient*)
{
    const PayloadServerSendComm& wire = packet.Wire;
    // Signed, so 0x80..0xff arrive negative.
    const int bufferCount = (int)(signed char)wire.TextCount;
    client->SendServerSendComm(LOCAL_CLIENT_ID,
                               wire.SenderID, wire.ReceiverID, wire.VoiceID,
                               wire.CommCostume,
                               wire.CaptionIDs,
                               wire.TextIDs,
                               bufferCount,
                               wire.PermutationIDs,
                               wire.Duration,
                               // A literal 0, not ReceiverIsOwnShip, which is written and
                               // never read.
                               false);
    return true;
}

// ===========================================================================
// ch2 0x42 FLPACKET_SERVER_CREATESOLAR and 0x04 FLPACKET_SERVER_CREATESHIP
//
// Both start with the create-object header (Containers.h) and both gate their reputation
// tail on SinglePlayer().
// ===========================================================================
// Both records are the types Server.dll builds (CSolarCreateInfo / CShipCreateInfo,
// CreateInfo.h). Each receiver's destination is a function-local static, cleared (not
// rebuilt) after every client call.

} // namespace

// Always sends Destructible and MarkedBy. Only multiplayer adds names and reputation.
void Fill(CServerCreateSolarPacket& packet, const CSolarCreateInfo& info)
{
    PayloadServerCreateSolar* wire =
        &packet.Wire;
    RPCCreateObjectHeaderWrite(wire->Header, info);
    wire->Destructible = info.Destructible;
    wire->MarkedBy = info.MarkedBy;
    // The name block, Affiliation and Attitude stay zero in single player (the receiver
    // reads them only when !SinglePlayer()).
    if (SinglePlayer())
    {
        return;
    }
    Reputation::Vibe::GetAffiliation(wire->Header.VibeGroupID,
                                     wire->Affiliation, false);
    Reputation::Vibe::AttitudeTowards(wire->Header.VibeGroupID,
                                      info.VibeOtherGroupID,
                                      wire->Attitude);
    FmtStr nameA;
    FmtStr nameB;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(wire->Header.VibeGroupID, nameA, nameB, displayName);
    // CREATESOLAR drops the wide name; only CREATESHIP ships it.
    wire->NameABuffer = RPCFlattenFmtStr(nameA, wire->NameASize);
    wire->NameBBuffer = RPCFlattenFmtStr(nameB, wire->NameBSize);
}

// Helpers local to this file.
namespace
{

bool DeliverCreateSolar(const CServerCreateSolarPacket& packet, IClient* client,
                        IChatClient*)
{
    const PayloadServerCreateSolar* wire =
        &packet.Wire;
    CSolarCreateInfo info;
    RPCCreateObjectHeaderRead(info, wire->Header);
    info.Destructible = wire->Destructible != 0;
    info.MarkedBy = wire->MarkedBy != 0;
    if (!SinglePlayer())
    {
        FmtStr nameA;
        FmtStr nameB;
        RPCUnflattenFmtStr(nameA, wire->NameABuffer, wire->NameASize);
        RPCUnflattenFmtStr(nameB, wire->NameBBuffer, wire->NameBSize);
        Reputation::Vibe::EnsureExists(wire->Header.VibeGroupID);
        Reputation::Vibe::SetName(wire->Header.VibeGroupID, nameA, nameB, nullptr);
        Reputation::Vibe::SetAffiliation(wire->Header.VibeGroupID,
                                         wire->Affiliation, false);
        Reputation::Vibe::SetAttitudeTowardsPlayer(wire->Header.VibeGroupID,
                                                   wire->Attitude);
    }
    client->SendServerCreateSolar(LOCAL_CLIENT_ID, info);
    return true;
}

} // namespace

// In multiplayer a nonempty display name takes the place of both formatted names.
void Fill(CServerCreateShipPacket& packet, const CShipCreateInfo& info)
{
    PayloadServerCreateShip* wire =
        &packet.Wire;
    RPCCreateObjectHeaderWrite(wire->Header, info);
    wire->UsingTradelane = info.UsingTradelane;
    wire->Velocity = info.Velocity;
    wire->AngularVelocity = info.AngularVelocity;
    wire->Throttle = info.Throttle;
    wire->OwnerPlayer = info.OwnerPlayer;
    wire->GroupNameID = (unsigned short)(info.GroupNameID & 0xffff);
    wire->ReputationRank = (unsigned char)(info.ReputationRank & 0xff);
    wire->GroupID = (unsigned short)(info.GroupID & 0xffff);
    wire->MarkedBy = info.MarkedBy;
    // The name block, display name, Affiliation and Attitude stay zero.
    if (SinglePlayer())
    {
        return;
    }
    FmtStr nameA;
    FmtStr nameB;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(wire->Header.VibeGroupID, nameA, nameB, displayName);
    // A non-empty display name is shipped instead of the two flattened FmtStrs, which then
    // stay null/zero.
    unsigned int displayLength = 0;
    if (displayName != nullptr)
    {
        while (displayName[displayLength] != L'\0')
        {
            ++displayLength;
        }
    }
    if (displayLength == 0)
    {
        wire->NameABuffer = RPCFlattenFmtStr(nameA, wire->NameASize);
        wire->NameBBuffer = RPCFlattenFmtStr(nameB, wire->NameBSize);
    }
    else
    {
        wchar_t* copy = static_cast<wchar_t*>(::operator new((displayLength + 1) * sizeof(wchar_t)));
        for (unsigned int i = 0; i <= displayLength; ++i)
        {
            copy[i] = displayName[i];
        }
        wire->DisplayNameLength = displayLength;
        wire->DisplayName = copy;
    }
    Reputation::Vibe::GetAffiliation(wire->Header.VibeGroupID,
                                     wire->Affiliation, false);
    Reputation::Vibe::AttitudeTowards(wire->Header.VibeGroupID,
                                      info.VibeOtherGroupID,
                                      wire->Attitude);
}

// Helpers local to this file.
namespace
{

// Applies multiplayer reputation before the client sees the ship.
bool DeliverCreateShip(const CServerCreateShipPacket& packet, IClient* client,
                       IChatClient*)
{
    const PayloadServerCreateShip* wire =
        &packet.Wire;
    CShipCreateInfo info;
    RPCCreateObjectHeaderRead(info, wire->Header);
    info.UsingTradelane = wire->UsingTradelane != 0;
    info.OwnerPlayer = wire->OwnerPlayer;
    info.GroupID = (unsigned int)wire->GroupID;      // zero-extended
    info.GroupNameID = (unsigned int)wire->GroupNameID;      // zero-extended
    info.ReputationRank = (unsigned int)wire->ReputationRank;  // zero-extended
    info.Throttle = wire->Throttle;
    info.AngularVelocity = wire->AngularVelocity;
    info.Velocity = wire->Velocity;
    info.MarkedBy = wire->MarkedBy != 0;
    if (!SinglePlayer())
    {
        FmtStr nameA;
        FmtStr nameB;
        RPCUnflattenFmtStr(nameA, wire->NameABuffer, wire->NameASize);
        RPCUnflattenFmtStr(nameB, wire->NameBBuffer, wire->NameBSize);
        Reputation::Vibe::EnsureExists(wire->Header.VibeGroupID);
        // Unlike CREATESOLAR, the wide name is passed on.
        Reputation::Vibe::SetName(wire->Header.VibeGroupID, nameA, nameB,
                                  wire->DisplayName);
        Reputation::Vibe::SetAffiliation(wire->Header.VibeGroupID,
                                         wire->Affiliation, false);
        Reputation::Vibe::SetAttitudeTowardsPlayer(wire->Header.VibeGroupID,
                                                   wire->Attitude);
    }
    client->SendServerCreateShip(LOCAL_CLIENT_ID, info);
    return true;
}

} // namespace

// ===========================================================================
// ch2 0x03 FLPACKET_SERVER_CHARACTERINFO
// The receiver is IServerImpl::HandleCharacterInfo, reached from the HandlePacket case.
// ===========================================================================
void Fill(CDAPCharacterInfo& packet, const CharacterSet& characters)
{
    // The caller's CharacterSet is Server.dll's IServerImpl::CharacterInfoReq local.
    PayloadServerCharacterInfo* wire =
        &packet.Wire;
    // A null source value converts the previous source again, so a null entry duplicates the
    // record before it on the wire. A null entry before any record is skipped.
    const CharacterSet::CharacterInfo* previous = nullptr;
    for (const MetaNode<CharacterSet::CharacterInfo>* node = characters.Characters.GetHead();
         node != nullptr; node = node->Next)
    {
        const CharacterSet::CharacterInfo* record = node->Data;
        if (record == nullptr)
        {
            record = previous;
            if (record == nullptr)
            {
                continue;
            }
        }
        wire->Records.emplace_back();
        RPCCharacterInfoRecordToWire(wire->Records.back(), *record);
        previous = record;
    }
    wire->SaveFailureCount = characters.SaveFailureCount;
}

// The body of IServerImpl::HandleCharacterInfo; IServerImpl.cpp's exported member forwards
// here. clientID is SendServerCharacterInfo's first argument (the HandlePacket case passes
// 1). The packet must not be null, unlike in HandleDamageObject.
bool RPCHandleCharacterInfo(const CDAPacket* packet, IClient* client, unsigned int clientID)
{
    const PayloadServerCharacterInfo* wire =
        &static_cast<const CDAPCharacterInfo*>(packet)->Wire;
    // The local CharacterSet: a MetaList (m_UseHeap = false) that behaves as a
    // COwnerList<CharacterSet::CharacterInfo>; its destructor frees every record and node
    // after the client has consumed it.
    CharacterSet set;
    for (const RPCCharacterInfoWireRecord& source : wire->Records)
    {
        CharacterSet::CharacterInfo* record = new CharacterSet::CharacterInfo();
        RPCCharacterInfoRecordFromWire(*record, source);
        // MetaList::Append.
        set.Characters.Append(record);
    }
    set.SaveFailureCount = wire->SaveFailureCount;
    client->SendServerCharacterInfo(clientID, set);
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverCharacterInfo(const CDAPCharacterInfo& packet,
                              IClient* client, IChatClient*)
    {
        return RPCHandleCharacterInfo(&packet, client, LOCAL_CLIENT_ID);
    }
} // namespace

// ===========================================================================
// The table. Order follows the opcode.
//
// No payload here stores a caller-owned pointer, so all these types queue and are drained by
// IServerImpl::Update.
// ===========================================================================
const RPCClientBoundCodec SERVER_PACKET_CODECS[] = {
    { FLPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE), RPCDeliverAs<DeliverConnectResponse> },
    { FLPacketOpcode(FLPACKET_SERVER_LOGINRESPONSE), RPCDeliverAs<DeliverLoginResponse> },
    { FLPacketOpcode(FLPACKET_SERVER_CHARACTERINFO), RPCDeliverAs<DeliverCharacterInfo> },
    { FLPacketOpcode(FLPACKET_SERVER_CREATESHIP), RPCDeliverAs<DeliverCreateShip> },
    { FLPacketOpcode(FLPACKET_SERVER_DAMAGEOBJECT), RPCDeliverAs<DeliverDamageObject> },
    { FLPacketOpcode(FLPACKET_SERVER_DESTROYOBJECT), RPCDeliverAs<DeliverDestroyObject> },
    { FLPacketOpcode(FLPACKET_SERVER_LAUNCH), RPCDeliverAs<DeliverLaunch> },
    { FLPacketOpcode(FLPACKET_SERVER_CHARSELECTVERIFIED), RPCDeliverAs<DeliverCharSelectVerified> },
    { FLPacketOpcode(FLPACKET_SERVER_ACTIVATEOBJECT), RPCDeliverAs<DeliverActivateObject> },
    { FLPacketOpcode(FLPACKET_SERVER_LAND), RPCDeliverAs<DeliverLand> },
    { FLPacketOpcode(FLPACKET_SERVER_SETSTARTROOM),
      RPCDeliverAs<DeliverPair<CServerSetStartRoomPacket, &IClient::SendServerSetStartRoom>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST),
      RPCDeliverAs<DeliverValue<CServerGFCompleteNewsBroadcastListPacket, unsigned int, &IClient::SendServerGFCompleteNewsBroadcastList>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETECHARLIST),
      RPCDeliverAs<DeliverValue<CServerGFCompleteCharListPacket, unsigned int, &IClient::SendServerGFCompleteCharList>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST),
      RPCDeliverAs<DeliverValue<CServerGFCompleteMissionComputerListPacket, unsigned int, &IClient::SendServerGFCompleteMissionComputerList>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST),
      RPCDeliverAs<DeliverValue<CServerGFCompleteScriptBehaviorListPacket, unsigned int, &IClient::SendServerGFCompleteScriptBehaviorList>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST),
      RPCDeliverAs<DeliverValue<CServerGFCompleteAmbientScriptListPacket, unsigned int, &IClient::SendServerGFCompleteAmbientScriptList>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST),
      RPCDeliverAs<DeliverPair<CServerGFDestroyNewsBroadcastPacket, &IClient::SendServerGFDestroyNewsBroadcast>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFDESTROYCHARACTER),
      RPCDeliverAs<DeliverPair<CServerGFDestroyCharacterPacket, &IClient::SendServerGFDestroyCharacter>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER),
      RPCDeliverAs<DeliverPair<CServerGFDestroyMissionComputerPacket, &IClient::SendServerGFDestroyMissionComputer>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR),
      RPCDeliverAs<DeliverPair<CServerGFDestroyScriptBehaviorPacket, &IClient::SendServerGFDestroyScriptBehavior>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT),
      RPCDeliverAs<DeliverPair<CServerGFDestroyAmbientScriptPacket, &IClient::SendServerGFDestroyAmbientScript>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFSCRIPTBEHAVIOR),
      RPCDeliverAs<DeliverBlob<CServerGFScriptBehaviorPacket, &IClient::SendServerGFScriptBehavior>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER),
      RPCDeliverAs<DeliverBlob<CServerGFUpdateMissionComputerPacket, &IClient::SendServerGFUpdateMissionComputer>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFUPDATENEWSBROADCAST),
      RPCDeliverAs<DeliverBlob<CServerGFUpdateNewsBroadcastPacket, &IClient::SendServerGFUpdateNewsBroadcast>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT),
      RPCDeliverAs<DeliverBlob<CServerGFUpdateAmbientScriptPacket, &IClient::SendServerGFUpdateAmbientScript>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE),
      RPCDeliverAs<DeliverBlob<CServerGFMissionVendorAcceptancePacket, &IClient::SendServerGFMissionVendorAcceptance>> },
    { FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_OUT), RPCDeliverAs<DeliverSystemSwitchOut> },
    { FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_IN), RPCDeliverAs<DeliverSystemSwitchIn> },
    { FLPacketOpcode(FLPACKET_SERVER_SETSHIPARCH),
      RPCDeliverAs<DeliverValue<CServerSetShipArchPacket, unsigned int, &IClient::SendServerSetShipArch>> },
    { FLPacketOpcode(FLPACKET_SERVER_SETEQUIPMENT), RPCDeliverAs<DeliverSetEquipment> },
    { FLPacketOpcode(FLPACKET_SERVER_SETCARGO), RPCDeliverAs<DeliverSetCargo> },
    { FLPacketOpcode(FLPACKET_SERVER_GFUPDATECHAR),
      RPCDeliverAs<DeliverBlob<CServerGFUpdateCharPacket, &IClient::SendServerGFUpdateChar>> },
    { FLPacketOpcode(FLPACKET_SERVER_REQUESTCREATESHIPRESP),
      RPCDeliverAs<DeliverRequestCreateShipResp> },
    { FLPacketOpcode(FLPACKET_SERVER_CREATELOOT), RPCDeliverAs<DeliverCreateLoot> },
    { FLPacketOpcode(FLPACKET_SERVER_SETREPUTATION), RPCDeliverAs<DeliverSetReputation> },
    { FLPacketOpcode(FLPACKET_SERVER_ADJUSTATTITUDE), RPCDeliverAs<DeliverAdjustAttitude> },
    { FLPacketOpcode(FLPACKET_SERVER_SETGROUPFEELINGS), RPCDeliverAs<DeliverSetGroupFeelings> },
    { FLPacketOpcode(FLPACKET_SERVER_CREATEMINE), RPCDeliverAs<DeliverCreateMine> },
    { FLPacketOpcode(FLPACKET_SERVER_CREATECOUNTER), RPCDeliverAs<DeliverCreateCounter> },
    { FLPacketOpcode(FLPACKET_SERVER_SETADDITEM), RPCDeliverAs<DeliverSetAddItem> },
    { FLPacketOpcode(FLPACKET_SERVER_SETREMOVEITEM), RPCDeliverAs<DeliverSetRemoveItem> },
    { FLPacketOpcode(FLPACKET_SERVER_SETCASH),
      RPCDeliverAs<DeliverValueByRef<CServerSetCashPacket, int, &IClient::SendServerSetCash>> },
    { FLPacketOpcode(FLPACKET_SERVER_EXPLODEASTEROIDMINE),
      RPCDeliverAs<DeliverExplodeAsteroidMine> },
    { FLPacketOpcode(FLPACKET_SERVER_REQUESTSPACESCRIPT), RPCDeliverAs<DeliverRequestSpaceScript> },
    { FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE),
      RPCDeliverAs<DeliverSetMissionObjectiveState> },
    { FLPacketOpcode(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE),
      RPCDeliverAs<DeliverReplaceMissionObjective> },
    { FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVES),
      RPCDeliverAs<DeliverSetMissionObjectives> },
    { FLPacketOpcode(FLPACKET_SERVER_CREATEGUIDED), RPCDeliverAs<DeliverCreateGuided> },
    { FLPacketOpcode(FLPACKET_SERVER_ITEMTRACTORED), RPCDeliverAs<DeliverItemTractored> },
    { FLPacketOpcode(FLPACKET_SERVER_SCANNOTIFY),
      RPCDeliverAs<DeliverPair<CServerScanNotifyPacket, &IClient::SendServerScanNotify>> },
    { FLPacketOpcode(FLPACKET_SERVER_REPAIROBJECT), RPCDeliverAs<DeliverRepairObject> },
    { FLPacketOpcode(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE),
      RPCDeliverAs<DeliverRemoteObjectCargoUpdate> },
    { FLPacketOpcode(FLPACKET_SERVER_SETNUMKILLS),
      RPCDeliverAs<DeliverValueByRef<CServerSetNumKillsPacket, int, &IClient::SendServerSetNumKills>> },
    { FLPacketOpcode(FLPACKET_SERVER_SETMISSIONSUCCESSES),
      RPCDeliverAs<DeliverValueByRef<CServerSetMissionSuccessesPacket, int, &IClient::SendServerSetMissionSuccesses>> },
    { FLPacketOpcode(FLPACKET_SERVER_SETMISSIONFAILURES),
      RPCDeliverAs<DeliverValueByRef<CServerSetMissionFailuresPacket, int, &IClient::SendServerSetMissionFailures>> },
    { FLPacketOpcode(FLPACKET_SERVER_BURNFUSE), RPCDeliverAs<DeliverBurnFuse> },
    { FLPacketOpcode(FLPACKET_SERVER_CREATESOLAR), RPCDeliverAs<DeliverCreateSolar> },
    { FLPacketOpcode(FLPACKET_SERVER_SET_STORY_CUE), RPCDeliverAs<DeliverSetStoryCue> },
    { FLPacketOpcode(FLPACKET_SERVER_REQUEST_RETURNED), RPCDeliverAs<DeliverRequestReturned> },
    { FLPacketOpcode(FLPACKET_SERVER_SET_MISSION_MESSAGE), RPCDeliverAs<DeliverSetMissionMessage> },
    { FLPacketOpcode(FLPACKET_SERVER_MARKOBJ), RPCDeliverAs<DeliverMarkObj> },
    { FLPacketOpcode(FLPACKET_SERVER_CFGINTERFACENOTIFICATION),
      RPCDeliverAs<DeliverCfgInterfaceNotification> },
    { FLPacketOpcode(FLPACKET_SERVER_SETCOLLISIONGROUPS), RPCDeliverAs<DeliverSetCollisionGroups> },
    { FLPacketOpcode(FLPACKET_SERVER_SETHULLSTATUS), RPCDeliverAs<DeliverSetHullStatus> },
    { FLPacketOpcode(FLPACKET_SERVER_SETGUIDEDTARGET), RPCDeliverAs<DeliverSetGuidedTarget> },
    { FLPacketOpcode(FLPACKET_SERVER_SET_CAMERA), RPCDeliverAs<DeliverSetCamera> },
    { FLPacketOpcode(FLPACKET_SERVER_REVERT_CAMERA), RPCDeliverAs<DeliverRevertCamera> },
    { FLPacketOpcode(FLPACKET_SERVER_LOADHINT), RPCDeliverAs<DeliverLoadHint> },
    { FLPacketOpcode(FLPACKET_SERVER_SETDIRECTIVE), RPCDeliverAs<DeliverSetDirective> },
    { FLPacketOpcode(FLPACKET_SERVER_SENDCOMM), RPCDeliverAs<DeliverSendComm> },
    { FLPacketOpcode(FLPACKET_SERVER_USE_ITEM), RPCDeliverAs<DeliverUseItem> },
    { FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), RPCDeliverAs<DeliverPlayerList> },
    { FLPacketOpcode(FLPACKET_SERVER_FORMATION_UPDATE), RPCDeliverAs<DeliverFormationUpdate> },
    { FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), RPCDeliverAs<DeliverMiscObjUpdate> },
    { FLPacketOpcode(FLPACKET_SERVER_OBJECTCARGOUPDATE), RPCDeliverAs<DeliverObjectCargoUpdate> },
    { FLPacketOpcode(FLPACKET_SERVER_SENDNNMESSAGE),
      RPCDeliverAs<DeliverValue<CServerSendNNMessagePacket, unsigned int, &IClient::SendServerSendNNMessage>> },
    { FLPacketOpcode(FLPACKET_SERVER_SET_MUSIC), RPCDeliverAs<DeliverSetMusic> },
    { FLPacketOpcode(FLPACKET_SERVER_CANCEL_MUSIC), RPCDeliverAs<DeliverCancelMusic> },
    { FLPacketOpcode(FLPACKET_SERVER_PLAY_SOUND_EFFECT),
      RPCDeliverAs<DeliverValue<CServerPlaySoundEffectPacket, unsigned int, &IClient::SendServerPlaySoundEffect>> },
    { FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY),
      RPCDeliverAs<DeliverGFMissionVendorWhyEmpty> },
    { FLPacketOpcode(FLPACKET_SERVER_MISSIONSAVEA),
      RPCDeliverAs<DeliverValue<CServerMissionSaveAPacket, unsigned long, &IClient::SendServerMissionSaveA>> },
};

const unsigned int SERVER_PACKET_CODEC_COUNT =
    (unsigned int)(sizeof(SERVER_PACKET_CODECS) / sizeof(SERVER_PACKET_CODECS[0]));
