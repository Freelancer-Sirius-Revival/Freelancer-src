// The channel-2 (server to client) packet types, filled and delivered: each type's Fill
// (declared in PayloadChannel2.h) fills the payload from the arguments of the local client
// proxy's sender, and its Deliver calls the real IClient in freelancer.exe.
//
// Retail: rpclocal.dll, the channel-2 cases of IServerImpl::HandlePacket.

#include "PayloadChannel2.h"
#include "Payloads.h"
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
// Two conventions channel 1 does not use (see the channel-2 section of Payloads.h):
//   * the "1" that replaces the session id is passed by reference where the slot takes
//     uint const&;
//   * five types deliver out of file-static storage instead of a stack temporary.

// ---------------------------------------------------------------------------
// Shared helpers. The block writers (RPCCopyBlock) and strlen (RPCStringLength) are in
// Payloads.h.
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // Float fields are moved as bit patterns, as integers, not through the x87 stack. Reading
    // a float field: BitCast<unsigned int>. Writing one goes
    // through this memcpy: the assignment `out = BitCast<float>(bits)` goes through the x87
    // stack in some deliver functions, which would quiet a signalling NaN.
    void RPCSetFloatBits(float& out, unsigned int bits)
    {
        std::memcpy(&out, &bits, sizeof(bits));
    }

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
bool Fill(CServerSetShipArchPacket& packet, unsigned int shipArchID)
{
    packet.Wire.Field_0x00 = shipArchID;
    return true;
}

bool Fill(CServerSendNNMessagePacket& packet, unsigned int messageID)
{
    packet.Wire.Field_0x00 = messageID;
    return true;
}

// ===========================================================================
// ch2 0x02 FLPACKET_SERVER_LOGINRESPONSE
// ===========================================================================
// The three bytes after the status are not written.
bool Fill(CServerLoginResponsePacket& packet, unsigned char status)
{
    packet.Wire.Field_0x00 = status;
    return true;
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
bool Fill(CServerDestroyObjectPacket& packet, const ServerDestroyObjectInfo& info)
{
    packet.Wire.ObjectID = info.ObjectID;
    packet.Wire.DestroyType = (unsigned char)info.DestroyType;
    return true;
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
bool Fill(CServerLaunchPacket& packet, const ServerLaunchInfo& info)
{
    PayloadServerLaunch& wire = packet.Wire;
    wire.ShipID = info.ShipID;
    wire.LaunchObjID = info.LaunchObjID;
    wire.LaunchPosIndex = info.LaunchPosIndex;
    wire.Position = info.Position;
    wire.Orientation = info.Orientation;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverLaunch(const CServerLaunchPacket& packet, IClient* client,
                       IChatClient*)
    {
        const PayloadServerLaunch& wire = packet.Wire;
        ServerLaunchInfo info;
        info.ShipID = wire.ShipID;
        info.LaunchObjID = wire.LaunchObjID;
        info.LaunchPosIndex = wire.LaunchPosIndex;
        info.Orientation = wire.Orientation;
        info.Position = wire.Position;
        client->SendServerLaunch(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x0a FLPACKET_SERVER_ACTIVATEOBJECT
// ===========================================================================
bool Fill(CServerActivateObjectPacket& packet, const PayloadServerActivateObject& info)
{
    PayloadServerActivateObject& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.ActivateParam = info.ActivateParam;
    wire.Activate = info.Activate;
    return true;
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
bool Fill(CServerLandPacket& packet, const ServerLandInfo& info)
{
    ServerLandInfo& wire = packet.Wire;
    wire.ShipID = info.ShipID;
    wire.BaseID = info.BaseID;
    wire.DockID = info.DockID;
    return true;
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
bool Fill(CServerSystemSwitchOutPacket& packet, const ServerSystemSwitchOutInfo& info)
{
    packet.Wire.ShipID = info.ShipID;
    packet.Wire.GateID = info.GateID;
    return true;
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
bool Fill(CServerRequestCreateShipRespPacket& packet, bool success, unsigned int shipID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.Success = (unsigned char)(success ? 1 : 0);
    return true;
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
// The two field groups swap places on the wire and swap back on arrival.
// ===========================================================================
// The argument is Server.dll's ServerCreateProjectileInfo (the same record CREATECOUNTER
// sends); all eighteen fields are copied as plain integers.
bool Fill(CServerCreateMinePacket& packet, const ServerCreateProjectileInfo& info)
{
    PayloadServerCreateMine& wire = packet.Wire;
    wire.ObjID = info.ObjID;
    wire.ArchetypeNickname = info.ArchetypeNickname;
    wire.OwnerID = info.OwnerID;
    wire.SubObjID = info.SubObjID;                                 // a word
    wire.OrientWBits = BitCast<unsigned int>(info.Orientation.w);
    wire.OrientXBits = BitCast<unsigned int>(info.Orientation.x);
    wire.OrientYBits = BitCast<unsigned int>(info.Orientation.y);
    wire.OrientZBits = BitCast<unsigned int>(info.Orientation.z);
    wire.PosXBits = BitCast<unsigned int>(info.Position.x);
    wire.PosYBits = BitCast<unsigned int>(info.Position.y);
    wire.PosZBits = BitCast<unsigned int>(info.Position.z);
    wire.VelXBits = BitCast<unsigned int>(info.Velocity.x);
    wire.VelYBits = BitCast<unsigned int>(info.Velocity.y);
    wire.VelZBits = BitCast<unsigned int>(info.Velocity.z);
    wire.AngVelXBits = BitCast<unsigned int>(info.AngularVelocity.x);
    wire.AngVelYBits = BitCast<unsigned int>(info.AngularVelocity.y);
    wire.AngVelZBits = BitCast<unsigned int>(info.AngularVelocity.z);
    wire.OwnerPlayer = info.OwnerPlayer;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverCreateMine(const CServerCreateMinePacket& packet, IClient* client,
                           IChatClient*)
    {
        const PayloadServerCreateMine& wire = packet.Wire;
        ServerCreateProjectileInfo info;
        info.ObjID = wire.ObjID;
        info.ArchetypeNickname = wire.ArchetypeNickname;
        info.OwnerID = wire.OwnerID;
        info.SubObjID = wire.SubObjID;
        info.Pad0e = 0;
        RPCSetFloatBits(info.Position.x, wire.PosXBits);
        RPCSetFloatBits(info.Position.y, wire.PosYBits);
        RPCSetFloatBits(info.Position.z, wire.PosZBits);
        RPCSetFloatBits(info.Orientation.w, wire.OrientWBits);
        RPCSetFloatBits(info.Orientation.x, wire.OrientXBits);
        RPCSetFloatBits(info.Orientation.y, wire.OrientYBits);
        RPCSetFloatBits(info.Orientation.z, wire.OrientZBits);
        RPCSetFloatBits(info.Velocity.x, wire.VelXBits);
        RPCSetFloatBits(info.Velocity.y, wire.VelYBits);
        RPCSetFloatBits(info.Velocity.z, wire.VelZBits);
        RPCSetFloatBits(info.AngularVelocity.x, wire.AngVelXBits);
        RPCSetFloatBits(info.AngularVelocity.y, wire.AngVelYBits);
        RPCSetFloatBits(info.AngularVelocity.z, wire.AngVelZBits);
        info.OwnerPlayer = wire.OwnerPlayer;
        client->SendServerCreateMine(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x2e FLPACKET_SERVER_SETADDITEM
// ===========================================================================
// Only nonempty, non-internal hardpoint names get a packet-owned copy.
bool Fill(CServerSetAddItemPacket& packet, int addResult, const EquipDesc& item)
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
            if (wire.Hardpoint == nullptr)
            {
                return false;
            }
            wire.HardpointSize = length + 1;
        }
    }
    return true;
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
bool Fill(CServerSetRemoveItemPacket& packet, int removeResult, unsigned short itemID, int count)
{
    PayloadServerSetRemoveItem& wire = packet.Wire;
    wire.RemoveResult = (unsigned int)removeResult;
    // Zero-extended into the dword.
    wire.ItemID = itemID;
    wire.Count = (unsigned int)count;
    return true;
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
// The argument is Server.dll's MineExplosion (built by CSrvMedMine::Update); floats as
// bits.
bool Fill(CServerExplodeAsteroidMinePacket& packet, const MineExplosion& info)
{
    PayloadServerExplodeAsteroidMine& wire = packet.Wire;
    wire.MineID = info.MineID;
    wire.OffsetXBits = BitCast<unsigned int>(info.Offset.x);
    wire.OffsetYBits = BitCast<unsigned int>(info.Offset.y);
    wire.OffsetZBits = BitCast<unsigned int>(info.Offset.z);
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverExplodeAsteroidMine(const CServerExplodeAsteroidMinePacket& packet,
                                    IClient* client, IChatClient*)
    {
        const PayloadServerExplodeAsteroidMine& wire = packet.Wire;
        MineExplosion info;
        info.MineID = wire.MineID;
        RPCSetFloatBits(info.Offset.x, wire.OffsetXBits);
        RPCSetFloatBits(info.Offset.y, wire.OffsetYBits);
        RPCSetFloatBits(info.Offset.z, wire.OffsetZBits);
        client->SendServerExplodeAsteroidMine(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x33 FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE
// The "1" travels by reference here.
// ===========================================================================
// The byte index widens to a dword, the state is cut to a word.
bool Fill(CServerSetMissionObjectiveStatePacket& packet, const ServerMissionObjectiveStateInfo& info)
{
    PayloadServerSetMissionObjectiveState& wire = packet.Wire;
    wire.MissionID = info.MissionID;
    wire.ObjectiveIndex = (unsigned int)info.ObjectiveIndex;
    wire.State = (unsigned short)(info.State & 0xffff);
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverSetMissionObjectiveState(const CServerSetMissionObjectiveStatePacket& packet,
                                         IClient* client, IChatClient*)
    {
        const PayloadServerSetMissionObjectiveState& wire = packet.Wire;
        ServerMissionObjectiveStateInfo info;
        info.MissionID = wire.MissionID;
        info.ObjectiveIndex = (unsigned char)(wire.ObjectiveIndex & 0xff);
        info.Pad_0x05[0] = 0;
        info.Pad_0x05[1] = 0;
        info.Pad_0x05[2] = 0;
        info.State = (unsigned int)wire.State;
        client->SendServerSetMissionObjectiveState(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x38 FLPACKET_SERVER_ITEMTRACTORED
// ===========================================================================
bool Fill(CServerItemTractoredPacket& packet, const PayloadServerItemTractored& info)
{
    PayloadServerItemTractored& wire = packet.Wire;
    wire.LootID = info.LootID;
    wire.ShipID = info.ShipID;
    wire.TractorEquipID = info.TractorEquipID;
    wire.UnitsTaken = info.UnitsTaken;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverItemTractored(const CServerItemTractoredPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerItemTractored& wire = packet.Wire;
        PayloadServerItemTractored info = wire;
        client->SendServerItemTractored(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x3c FLPACKET_SERVER_REPAIROBJECT
// LOCAL_CLIENT_ID is passed by value here, unlike most of its neighbouring methods.
// ===========================================================================
bool Fill(CServerRepairObjectPacket& packet, const ServerRepairObjectInfo& info)
{
    PayloadServerRepairObject& wire = packet.Wire;
    wire.EquipID = (unsigned int)info.EquipID;
    wire.ObjectID = info.ObjectID;
    wire.Points = info.Points;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverRepairObject(const CServerRepairObjectPacket& packet, IClient* client,
                             IChatClient*)
    {
        const PayloadServerRepairObject& wire = packet.Wire;
        ServerRepairObjectInfo info;
        info.ObjectID = wire.ObjectID;
        info.EquipID = (unsigned short)(wire.EquipID & 0xffff);
        info.Pad_0x06 = 0;
        info.Points = wire.Points;
        client->SendServerRepairObject(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x41 FLPACKET_SERVER_BURNFUSE
// ===========================================================================
// Built by CSrvEqObj::LightFuse / UnlightFuse. Floats travel as bits; pad bytes are not
// touched.
bool Fill(CServerBurnFusePacket& packet, const ServerBurnFuseInfo& info)
{
    PayloadServerBurnFuse& wire = packet.Wire;
    wire.SourceID = info.SourceID;
    wire.ObjectID = info.ObjectID;
    wire.FuseID = info.FuseID;
    wire.SubObjID = info.SubObjID;
    wire.AtTBits = BitCast<unsigned int>(info.AtT);
    wire.LifetimeBits = BitCast<unsigned int>(info.Lifetime);
    wire.Lit = info.Lit;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverBurnFuse(const CServerBurnFusePacket& packet, IClient* client,
                         IChatClient*)
    {
        const PayloadServerBurnFuse& wire = packet.Wire;
        // Pads are copied as the wire carried them.
        ServerBurnFuseInfo info;
        info.SourceID = wire.SourceID;
        info.ObjectID = wire.ObjectID;
        info.FuseID = wire.FuseID;
        info.SubObjID = wire.SubObjID;
        info.Pad_0x0e = wire.Pad_0x0e;
        RPCSetFloatBits(info.AtT, wire.AtTBits);
        RPCSetFloatBits(info.Lifetime, wire.LifetimeBits);
        info.Lit = wire.Lit;
        info.Pad_0x19[0] = wire.Pad_0x19[0];
        info.Pad_0x19[1] = wire.Pad_0x19[1];
        info.Pad_0x19[2] = wire.Pad_0x19[2];
        client->SendServerBurnFuse(LOCAL_CLIENT_ID, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x43 FLPACKET_SERVER_SET_STORY_CUE
    // Both the session id and the payload dword travel by reference.
    // ===========================================================================
    bool DeliverSetStoryCue(const CServerSetStoryCuePacket& packet, IClient* client,
                            IChatClient*)
    {
        const PayloadServerDword& wire = packet.Wire;
        PayloadServerDword info = wire;
        client->SendServerSetStoryCue(LOCAL_CLIENT_ID, info.Field_0x00);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x44 FLPACKET_SERVER_REQUEST_RETURNED
// ===========================================================================
// The three ints are cut to their low bytes.
bool Fill(CServerRequestReturnedPacket& packet, unsigned int shipID, int requestType, int response,
          int extra)
{
    PayloadServerRequestReturned& wire = packet.Wire;
    wire.ShipID = shipID;
    wire.RequestType = (unsigned char)(requestType & 0xff);
    wire.Response = (signed char)(response & 0xff);
    wire.Extra = (signed char)(extra & 0xff);
    return true;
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
bool Fill(CServerMarkObjPacket& packet, unsigned int objectID, int markType)
{
    packet.Wire.ObjectID = objectID;
    packet.Wire.MarkType = (unsigned char)(markType & 0xff);
    return true;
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
bool Fill(CServerCfgInterfaceNotificationPacket& packet,
          const PayloadServerCfgInterfaceNotification& info)
{
    PayloadServerCfgInterfaceNotification& wire = packet.Wire;
    wire.NotifType = info.NotifType;
    wire.Param = info.Param;
    wire.Enable = info.Enable;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverCfgInterfaceNotification(const CServerCfgInterfaceNotificationPacket& packet,
                                         IClient* client, IChatClient*)
    {
        const PayloadServerCfgInterfaceNotification& wire = packet.Wire;
        PayloadServerCfgInterfaceNotification info;
        info.NotifType = wire.NotifType;
        info.Param = wire.Param;
        info.Enable = (unsigned char)((wire.Enable != 0) ? 1 : 0);
        info.Pad_0x09[0] = 0;
        info.Pad_0x09[1] = 0;
        info.Pad_0x09[2] = 0;
        client->SendServerCfgInterfaceNotification(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x49 FLPACKET_SERVER_SETHULLSTATUS
// The float's bits are copied both ways, so a signalling NaN is not quieted.
// ===========================================================================
bool Fill(CServerSetHullStatusPacket& packet, float hullStatus)
{
    std::memcpy(&packet.Wire.HullStatus, &hullStatus, sizeof(float));
    return true;
}

// ===========================================================================
// ch2 0x4a FLPACKET_SERVER_SETGUIDEDTARGET
// ===========================================================================
bool Fill(CServerSetGuidedTargetPacket& packet, unsigned int guidedID, unsigned int targetID,
          unsigned short targetSubObjID)
{
    PayloadServerSetGuidedTarget& wire = packet.Wire;
    wire.GuidedID = guidedID;
    wire.TargetID = targetID;
    wire.TargetSubObjID = targetSubObjID;
    return true;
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
bool Fill(CServerSetCameraPacket& packet, const PayloadServerSetCamera& info)
{
    packet.Wire = info;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverSetCamera(const CServerSetCameraPacket& packet, IClient* client,
                          IChatClient*)
    {
        const PayloadServerSetCamera& wire = packet.Wire;
        PayloadServerSetCamera info = wire;
        client->SendServerSetCamera(LOCAL_CLIENT_ID, info);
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
bool Fill(CServerUseItemPacket& packet, const PayloadServerUseItem& info)
{
    PayloadServerUseItem& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.EquipID = info.EquipID;
    wire.Count = info.Count;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverUseItem(const CServerUseItemPacket& packet, IClient* client,
                        IChatClient*)
    {
        const PayloadServerUseItem& wire = packet.Wire;
        PayloadServerUseItem info = wire;
        client->SendServerUseItem(LOCAL_CLIENT_ID, info);
        return true;
    }
} // namespace

// Types and helpers local to this file.
namespace
{
// ch2 0x49 FLPACKET_SERVER_SETHULLSTATUS; the bits are moved, not the value.
bool DeliverSetHullStatus(const CServerSetHullStatusPacket& packet,
                          IClient* client, IChatClient*)
{
    float hullStatus = 0.0f;
    std::memcpy(&hullStatus, &packet.Wire.HullStatus, sizeof(unsigned int));
    client->SendServerSetHullStatus(LOCAL_CLIENT_ID, hullStatus);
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
// The four container types of channel 2, closed by the serializer in
// Containers.{h,cpp}: 0x24 SETEQUIPMENT, 0x25 SETCARGO, 0x3d REMOTEOBJECTCARGOUPDATE and
// 0x48 SETCOLLISIONGROUPS.
//
// The first three share one fill helper (one wire record per EquipDesc, pushed onto a handle
// that hangs off the payload) and one demarshaller. The SETEQUIPMENT and SETCARGO payload
// is the handle pointer; REMOTEOBJECTCARGOUPDATE adds a flag byte and the object id; the
// SETCOLLISIONGROUPS payload is the list header itself.
//
// The helper's includeEquipped argument is the only difference: SETEQUIPMENT and SETCARGO
// pass true and ship the whole vector; REMOTEOBJECTCARGOUPDATE passes false, which drops every
// element whose equipped byte is set. So "cargo" is a matter of which vector the caller
// hands over, except for 0x3d.
// ===========================================================================

// --- the shared equipment fill ---
// The stack handle has a destructor, run on the way out and on a throw.
bool FillEquipVector(CRPCEquipListPacket& packet, const EquipDescVector& source,
                     bool includeEquipped)
{
    RPCEquipWireHandle handle;
    RPCEquipHandleFromVector(&handle, &source, includeEquipped);
    packet.AssignEquipHandle(&handle);
    return true;
}

// --- the shared equipment demarshaller ---
//
// The wire handle and the rebuilt vector live across the IClient call and are torn down
// after it, the handle first, on the normal path and on a throw alike; hence vector declared
// first, handle second. The rebuilt EquipDescs hold interned StringAlloc hardpoints, so
// nothing in the vector points into the handle.

struct EquipVectorScope
{
    EquipDescVector Vector;         // the constructor zeroes the four dwords
    RPCEquipWireHandle Handle;
    // False when the handle's copy is incomplete or the vector's block could not be allocated
    // (memory exhausted); the receivers then drop the packet rather than hand on a shortened
    // list.
    bool Complete;

    explicit EquipVectorScope(const CRPCEquipListPacket& packet)
    {
        const bool copied = packet.ExtractEquipHandle(&Handle);
        RPCEquipVectorFromHandle(&Vector, &Handle);
        const RPCEquipWireListHeader* const list = Handle.GetList();
        Complete = copied && (list == nullptr || list->Size == 0 || Vector.begin() != nullptr);
    }

private:
    EquipVectorScope(const EquipVectorScope&);
    EquipVectorScope& operator=(const EquipVectorScope&);
};

// ch2 0x24 SETEQUIPMENT.
bool DeliverSetEquipment(const CServerSetEquipmentPacket& packet, IClient* client,
                         IChatClient*)
{
    EquipVectorScope scope(packet);
    if (!scope.Complete)
    {
        return true;
    }
    client->SendServerSetEquipment(LOCAL_CLIENT_ID, scope.Vector);
    return true;
}

// ch2 0x25 SETCARGO -- same fill and receiver as SETEQUIPMENT, one IClient slot apart.
bool DeliverSetCargo(const CServerSetCargoPacket& packet, IClient* client,
                     IChatClient*)
{
    EquipVectorScope scope(packet);
    if (!scope.Complete)
    {
        return true;
    }
    client->SendServerSetCargo(LOCAL_CLIENT_ID, scope.Vector);
    return true;
}

// ch2 0x3d REMOTEOBJECTCARGOUPDATE.
bool DeliverRemoteObjectCargoUpdate(const CServerRemoteObjectCargoUpdatePacket& packet,
                                    IClient* client, IChatClient*)
{
    EquipVectorScope scope(packet);
    if (!scope.Complete)
    {
        return true;
    }
    client->SendServerRemoteObjectCargoUpdate(LOCAL_CLIENT_ID, packet.ObjectID, scope.Vector, packet.Flag);
    return true;
}

// ch2 0x48 SETCOLLISIONGROUPS.
bool DeliverSetCollisionGroups(const CServerSetCollisionGroupsPacket& packet,
                               IClient* client, IChatClient*)
{
    // Rebuilt into a real std::list first, as DeliverReqCollisionGroups does.
    std::list<CollisionGroupDesc> groups;
    RPCCollisionGroupListFromWire(groups, &packet.Wire);
    client->SendServerSetCollisionGroups(LOCAL_CLIENT_ID, groups);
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

// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED. Reassembles the two halves of the server
// clock without converting the double.
bool DeliverCharSelectVerified(const CServerCharSelectVerifiedPacket& packet,
                               IClient* client, IChatClient*)
{
    const PayloadServerCharSelectVerified& wire = packet.Wire;
    // The unused dword is zeroed (see PayloadServerCharSelectVerified).
    ServerCharSelectVerifiedInfo info;
    info.VibeHandle = (int)wire.VibeHandle;
    info.Field_0x04 = 0;
    const unsigned long long timeBits =
        ((unsigned long long)wire.ServerTimeHi << 32) | wire.ServerTimeLo;
    BitCopy(info.ServerTime, timeBits);
    client->SendServerCharSelectVerified(LOCAL_CLIENT_ID, info);
    return true;
}

// ch2 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN
bool DeliverSystemSwitchIn(const CServerSystemSwitchInPacket& packet,
                           IClient* client, IChatClient*)
{
    PayloadServerSystemSwitchIn info;
    RPCPayloadWrite(info, packet.Wire);
    client->SendServerSystemSwitchIn(LOCAL_CLIENT_ID, info);
    return true;
}

// ch2 0x2a FLPACKET_SERVER_ADJUSTATTITUDE.
bool DeliverAdjustAttitude(const CServerAdjustAttitudePacket& packet,
                           IClient* client, IChatClient*)
{
    // A byte copy: the float is not moved through the FPU.
    PayloadServerAdjustAttitude local;
    RPCPayloadWrite(local, packet.Wire);
    client->SendServerAdjustAttitude(LOCAL_CLIENT_ID, local);
    return true;
}

// ch2 0x53 FLPACKET_SERVER_FORMATION_UPDATE.
bool DeliverFormationUpdate(const CServerFormationUpdatePacket& packet,
                            IClient* client, IChatClient*)
{
    const PayloadServerFormationUpdate& wire = packet.Wire;
    Vector local = wire.Offset;
    client->SendServerFormationUpdate(LOCAL_CLIENT_ID, wire.LeaderID, local);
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

// The player list's name copy: null test, then _wcsdup, null when the copy cannot be
// allocated (memory exhausted; the PLAYERLIST fill tests it). The packet's destructor frees
// with the matching allocator.
wchar_t* RPCDupWide(const wchar_t* text)
{
    if (text == nullptr)
    {
        return nullptr;
    }
    return _wcsdup(text);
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

// ch2 0x5a FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY: the reason's low byte; the three bytes
// after it are not written.
bool Fill(CServerGFMissionVendorWhyEmptyPacket& packet, unsigned int reason)
{
    packet.Wire.Field_0x00 = (unsigned char)(reason & 0xff);
    return true;
}

// ch2 0x24 SETEQUIPMENT.
bool Fill(CServerSetEquipmentPacket& packet, const EquipDescVector& equipment)
{
    return FillEquipVector(packet, equipment, true);
}

// ch2 0x25 SETCARGO.
bool Fill(CServerSetCargoPacket& packet, const EquipDescVector& cargo)
{
    return FillEquipVector(packet, cargo, true);
}

// ch2 0x3d REMOTEOBJECTCARGOUPDATE: only remote cargo updates filter out equipped items.
bool Fill(CServerRemoteObjectCargoUpdatePacket& packet, unsigned int objectID,
          const EquipDescVector& cargo, unsigned char flag)
{
    packet.Flag = flag;
    packet.ObjectID = objectID;
    return FillEquipVector(packet, cargo, false);
}

// ch2 0x48 SETCOLLISIONGROUPS. The payload is the list itself.
//
// The caller's list is Server.dll's std::list<CollisionGroupDesc>
// (PlayerData::CollisionGroups). As with ch3 0x36 REQCOLLISIONGROUPS
// (PayloadChannel3.cpp), the caller's nodes fill the packet list and the packet list is
// rebuilt into a real std::list for the IClient call.
bool Fill(CServerSetCollisionGroupsPacket& packet, const std::list<CollisionGroupDesc>& groups)
{
    // A node that cannot be allocated (memory exhausted) fails the packet.
    return packet.AssignGroups(groups);
}

// ch2 0x01 FLPACKET_SERVER_CONNECTRESPONSE. The sender lives inside the message pump, not in
// an IClient method, and the payload is a literal.
bool Fill(CServerConnectResponsePacket& packet)
{
    packet.Wire.ClientID = LOCAL_CLIENT_ID;
    return true;
}

// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED. The unused dword after VibeHandle is left
// alone.
bool Fill(CServerCharSelectVerifiedPacket& packet, const ServerCharSelectVerifiedInfo& info)
{
    PayloadServerCharSelectVerified& wire = packet.Wire;
    wire.VibeHandle = (unsigned int)info.VibeHandle;
    const unsigned long long timeBits = BitCast<unsigned long long>(info.ServerTime);
    wire.ServerTimeLo = (unsigned int)timeBits;
    wire.ServerTimeHi = (unsigned int)(timeBits >> 32);
    return true;
}

// ch2 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN: the argument record, copied whole.
bool Fill(CServerSystemSwitchInPacket& packet, const PayloadServerSystemSwitchIn& info)
{
    packet.Wire = info;
    return true;
}

// ch2 0x2a FLPACKET_SERVER_ADJUSTATTITUDE.
bool Fill(CServerAdjustAttitudePacket& packet, const PayloadServerAdjustAttitude& info)
{
    packet.Wire.VibeHandle = info.VibeHandle;
    packet.Wire.Attitude = info.Attitude;
    return true;
}

// ch2 0x53 FLPACKET_SERVER_FORMATION_UPDATE. The vector is copied as bits.
bool Fill(CServerFormationUpdatePacket& packet, unsigned int leaderID, const Vector& offset)
{
    packet.Wire.LeaderID = leaderID;
    ::memcpy(&packet.Wire.Offset, &offset, sizeof(Vector));
    return true;
}

// ch2 0x57 FLPACKET_SERVER_SET_MUSIC. Fade's bits are copied, so a signalling NaN is not
// quieted.
bool Fill(CServerSetMusicPacket& packet, unsigned int spaceMusic, unsigned int dangerMusic,
          unsigned int battleMusic, unsigned int overrideMusic, bool flag, float fade)
{
    PayloadServerSetMusic& wire = packet.Wire;
    wire.SpaceMusic = spaceMusic;
    wire.DangerMusic = dangerMusic;
    wire.BattleMusic = battleMusic;
    wire.OverrideMusic = overrideMusic;
    wire.NoLoop = (unsigned char)(flag ? 1 : 0);
    ::memcpy(&wire.Fade, &fade, sizeof(float));
    return true;
}

// ===========================================================================
// ch2 0x52 FLPACKET_SERVER_PLAYERLIST -- three senders, three methods, one dword of
// discriminator (Kind).
//
// Each sender writes its own kind. The packet constructor zeroes Name, PlayerID and
// AlreadyPresent; each fill sets only what its kind carries.
// ===========================================================================
bool Fill(CServerPlayerListPacket& packet, PlayerListAdd, const wchar_t* name,
          unsigned int playerID, bool alreadyPresent)
{
    PayloadServerPlayerList& wire = packet.Wire;
    wire.Kind = PLAYER_LIST_KIND_ENTRY;
    wire.Name = RPCDupWide(name);
    // A name that cannot be copied (memory exhausted) fails the packet: the receiver hands
    // the name to the game, which reads it.
    if (wire.Name == nullptr && name != nullptr)
    {
        return false;
    }
    wire.PlayerID = playerID;
    wire.AlreadyPresent = (unsigned char)(alreadyPresent ? 1 : 0);
    return true;
}

// PLAYER_LIST_KIND_DROP never carries a name.
bool Fill(CServerPlayerListPacket& packet, PlayerListRemove, unsigned int playerID)
{
    packet.Wire.Kind = PLAYER_LIST_KIND_DROP;
    packet.Wire.PlayerID = playerID;
    return true;
}

bool Fill(CServerPlayerListPacket& packet, PlayerListClear)
{
    packet.Wire.Kind = PLAYER_LIST_KIND_CLEAR;
    return true;
}

// ===========================================================================
// ch2 0x54 FLPACKET_SERVER_MISCOBJUPDATE -- eight senders, eight slots, a two-byte
// bitmask (Flags). See the flag/setter table in Payloads.h.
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

// Each fill ORs its flags into the bitmask the constructor cleared and stores its fields.
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateObjectGroup, unsigned int objectID,
          unsigned int groupID)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_OBJECT_ID);
    wire.ObjectID = objectID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_GROUP_ID);
    wire.GroupID = groupID;
    return true;
}

// The only pair setter.
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMission, unsigned int missionID,
          unsigned int missionSetBy)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_MISSION);
    wire.MissionID = missionID;
    wire.MissionSetBy = missionSetBy;
    return true;
}

// The message of the day (from Server's PlayerDB::SetMOTD).
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMotd, const std::wstring& motd)
{
    packet.Wire.SetText(motd);
    return true;
}

bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateAffiliation, unsigned int objectID,
          unsigned int affiliation)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_OBJECT_ID);
    wire.ObjectID = objectID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_AFFILIATION);
    wire.Affiliation = affiliation;
    return true;
}

// The rank is cut to a word.
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateRank, unsigned int playerID, int rank)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
    wire.PlayerID = playerID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_RANK);
    wire.Rank = (unsigned short)(rank & 0xffff);
    return true;
}

bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdatePlayerGroup, unsigned int playerID,
          unsigned int groupID)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
    wire.PlayerID = playerID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_GROUP_ID);
    wire.GroupID = groupID;
    return true;
}

bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateSystem, unsigned int playerID,
          unsigned int systemID)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
    wire.PlayerID = playerID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_SYSTEM_ID);
    wire.SystemID = systemID;
    return true;
}

// AddID per element.
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateFormation,
          const std::vector<unsigned int>& memberIDs)
{
    for (std::vector<unsigned int>::const_iterator it = memberIDs.begin(); it != memberIDs.end();
         ++it)
    {
        packet.Wire.AddID(*it);
    }
    return true;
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
// per-type layout notes are next to the structs in Payloads.h.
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
bool Fill(CDAPDamageSpaceObj& packet, unsigned int objectID, const DamageList& damage)
{
    packet.Wire.ObjectID = objectID;
    packet.Wire.Damage = damage;
    return true;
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
__declspec(dllexport) bool RPCHandleDamageObject(const CDAPacket* packet, IClient* client, unsigned int clientID)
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
// (CreateInfo.h). Floats move as bits in both directions.

// Copies each loot item into a list node.
bool Fill(CServerCreateLootPacket& packet, const ServerCreateLootRequest& info)
{
    PayloadServerCreateLoot* wire = &packet.Wire;
    packet.InitLootList();                                                // the packet constructor's dummy
    wire->OwnerID = info.OwnerID;
    wire->Kind = (unsigned char)info.Kind;

    const unsigned int count = info.Count;                             // a byte
    if (count == 0)
    {
        return true;
    }
    for (unsigned int i = 0; i < count; ++i)
    {
        const ServerLootDesc& in = info.Items[i];
        // Every field is overwritten on each iteration.
        RPCLootWireRecord out;
        out.LootID = in.LootID;
        out.ContentsNickname = in.ContentsNickname;
        out.ContentsHitPtsBits = BitCast<unsigned int>(in.ContentsHitPts);
        out.Units = (unsigned short)(in.Units & 0xffff);             // a word
        out.ContainerNickname = in.ContainerNickname;
        out.HitPtsBits = BitCast<unsigned int>(in.HitPts);
        out.NameOverride = in.NameOverride;
        out.PosXBits = BitCast<unsigned int>(in.Position.x);
        out.PosYBits = BitCast<unsigned int>(in.Position.y);
        out.PosZBits = BitCast<unsigned int>(in.Position.z);
        out.VelXBits = BitCast<unsigned int>(in.Velocity.x);
        out.VelYBits = BitCast<unsigned int>(in.Velocity.y);
        out.VelZBits = BitCast<unsigned int>(in.Velocity.z);
        out.OrientWBits = BitCast<unsigned int>(in.Orientation.w);
        // The transposed pair, see the header.
        out.OrientYBits = BitCast<unsigned int>(in.Orientation.y);
        out.OrientXBits = BitCast<unsigned int>(in.Orientation.x);
        out.OrientZBits = BitCast<unsigned int>(in.Orientation.z);
        out.MarkedBy = in.MarkedBy;
        out.Temporary = in.Temporary;
        // An item that cannot be linked (memory exhausted) fails the packet.
        if (!packet.PushBackLoot(out))
        {
            return false;
        }
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // The client receives a temporary array with the X and Y orientation components exchanged.
    bool DeliverCreateLoot(const CServerCreateLootPacket& packet, IClient* client,
                           IChatClient*)
    {
        const PayloadServerCreateLoot* wire = &packet.Wire;
        // The list header's address.
        const RPCLootWireList* list = &packet.Wire.Items;
        if (list->Size == 0)
        {
            // An empty list drops the packet; the slot is never called.
            return true;
        }
        // The list holds at most 255 items: the CREATELOOT fill walks the request's one-byte
        // Count. Only the low byte of the list size is kept, as array length and as the count
        // handed on.
        const unsigned int count = list->Size & 0xff;
        ServerLootDesc* items = static_cast<ServerLootDesc*>(
            ::operator new(sizeof(ServerLootDesc) * count, std::nothrow));
        // The array is null when memory is exhausted; the packet is then dropped, as an empty
        // list is.
        if (items == nullptr)
        {
            return true;
        }
        // Per element: zero, then Temporary = MarkedBy = false.
        for (unsigned int i = 0; i < count; ++i)
        {
            unsigned char* raw = reinterpret_cast<unsigned char*>(&items[i]);
            for (unsigned int b = 0; b < (unsigned int)sizeof(ServerLootDesc); ++b)
            {
                raw[b] = 0;
            }
            items[i].Temporary = false;
            items[i].MarkedBy = false;
        }
        unsigned char index = 0;
        for (const RPCLootWireNode* node = list->Head->Next; node != list->Head;
             node = node->Next, ++index)
        {
            const RPCLootWireRecord& in = node->Value;
            ServerLootDesc& out = items[index];
            out.LootID = in.LootID;
            out.ContentsNickname = in.ContentsNickname;
            RPCSetFloatBits(out.ContentsHitPts, in.ContentsHitPtsBits);
            out.Units = (unsigned int)in.Units;
            out.ContainerNickname = in.ContainerNickname;
            RPCSetFloatBits(out.HitPts, in.HitPtsBits);
            out.NameOverride = in.NameOverride;
            RPCSetFloatBits(out.Position.x, in.PosXBits);
            RPCSetFloatBits(out.Position.y, in.PosYBits);
            RPCSetFloatBits(out.Position.z, in.PosZBits);
            RPCSetFloatBits(out.Velocity.x, in.VelXBits);
            RPCSetFloatBits(out.Velocity.y, in.VelYBits);
            RPCSetFloatBits(out.Velocity.z, in.VelZBits);
            RPCSetFloatBits(out.Orientation.w, in.OrientWBits);
            RPCSetFloatBits(out.Orientation.x, in.OrientYBits);   // the transposed pair
            RPCSetFloatBits(out.Orientation.y, in.OrientXBits);
            RPCSetFloatBits(out.Orientation.z, in.OrientZBits);
            out.MarkedBy = in.MarkedBy != 0;
            out.Temporary = in.Temporary != 0;
        }

        ServerCreateLootRequest info;
        info.OwnerID = wire->OwnerID;
        info.Kind = (LootCreateKind)wire->Kind;
        info.Items = items;
        info.Count = (unsigned char)count;
        info.Pad11[0] = 0;
        info.Pad11[1] = 0;
        info.Pad11[2] = 0;
        client->SendServerCreateLoot(LOCAL_CLIENT_ID, info);
        ::operator delete(items);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x2d FLPACKET_SERVER_CREATECOUNTER
// Eighteen fields, permuted; the receiver is the strict inverse. LOCAL_CLIENT_ID is by
// reference.
// ===========================================================================
bool Fill(CServerCreateCounterPacket& packet, const ServerCreateProjectileInfo& info)
{
    // Server.dll's ServerCreateProjectileInfo, the record CREATEMINE sends too.
    PayloadServerCreateCounter& wire = packet.Wire;
    wire.ArchetypeNickname = info.ArchetypeNickname;
    wire.ObjID = info.ObjID;
    wire.OwnerPlayer = info.OwnerPlayer;
    wire.OwnerID = info.OwnerID;
    wire.SubObjID = info.SubObjID;                               // a word
    wire.OrientWBits = BitCast<unsigned int>(info.Orientation.w);
    wire.OrientXBits = BitCast<unsigned int>(info.Orientation.x);
    wire.OrientYBits = BitCast<unsigned int>(info.Orientation.y);
    wire.OrientZBits = BitCast<unsigned int>(info.Orientation.z);
    wire.PosXBits = BitCast<unsigned int>(info.Position.x);
    wire.PosYBits = BitCast<unsigned int>(info.Position.y);
    wire.PosZBits = BitCast<unsigned int>(info.Position.z);
    wire.VelXBits = BitCast<unsigned int>(info.Velocity.x);
    wire.VelYBits = BitCast<unsigned int>(info.Velocity.y);
    wire.VelZBits = BitCast<unsigned int>(info.Velocity.z);
    wire.AngVelXBits = BitCast<unsigned int>(info.AngularVelocity.x);
    wire.AngVelYBits = BitCast<unsigned int>(info.AngularVelocity.y);
    wire.AngVelZBits = BitCast<unsigned int>(info.AngularVelocity.z);
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverCreateCounter(const CServerCreateCounterPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerCreateCounter& wire = packet.Wire;
        ServerCreateProjectileInfo info;
        info.ObjID = wire.ObjID;
        info.ArchetypeNickname = wire.ArchetypeNickname;
        info.OwnerID = wire.OwnerID;
        info.SubObjID = wire.SubObjID;
        info.Pad0e = 0;
        RPCSetFloatBits(info.Position.x, wire.PosXBits);
        RPCSetFloatBits(info.Position.y, wire.PosYBits);
        RPCSetFloatBits(info.Position.z, wire.PosZBits);
        RPCSetFloatBits(info.Orientation.w, wire.OrientWBits);
        RPCSetFloatBits(info.Orientation.x, wire.OrientXBits);
        RPCSetFloatBits(info.Orientation.y, wire.OrientYBits);
        RPCSetFloatBits(info.Orientation.z, wire.OrientZBits);
        RPCSetFloatBits(info.Velocity.x, wire.VelXBits);
        RPCSetFloatBits(info.Velocity.y, wire.VelYBits);
        RPCSetFloatBits(info.Velocity.z, wire.VelZBits);
        RPCSetFloatBits(info.AngularVelocity.x, wire.AngVelXBits);
        RPCSetFloatBits(info.AngularVelocity.y, wire.AngVelYBits);
        RPCSetFloatBits(info.AngularVelocity.z, wire.AngVelZBits);
        info.OwnerPlayer = wire.OwnerPlayer;
        client->SendServerCreateCounter(LOCAL_CLIENT_ID, info);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x37 FLPACKET_SERVER_CREATEGUIDED
// Fourteen fields, rotated; the receiver is the strict inverse. LOCAL_CLIENT_ID is by
// reference.
// ===========================================================================
bool Fill(CServerCreateGuidedPacket& packet, const ServerCreateGuidedInfo& info)
{
    PayloadServerCreateGuided& wire = packet.Wire;
    wire.OwnerPlayer = info.OwnerPlayer;
    wire.ArchetypeNickname = info.ArchetypeNickname;
    wire.OwnerID = info.OwnerID;
    wire.SubObjID = info.SubObjID;               // a word
    wire.TargetID = info.TargetID;
    wire.TargetSubObjID = info.TargetSubObjID;         // a word
    // Position and orientation are copied as plain dwords.
    wire.ObjID = info.ObjID;
    BitCopy(wire.PosXBits, info.Position.x);
    BitCopy(wire.PosYBits, info.Position.y);
    BitCopy(wire.PosZBits, info.Position.z);
    BitCopy(wire.OrientWBits, info.Orientation.w);
    BitCopy(wire.OrientXBits, info.Orientation.x);
    BitCopy(wire.OrientYBits, info.Orientation.y);
    BitCopy(wire.OrientZBits, info.Orientation.z);
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverCreateGuided(const CServerCreateGuidedPacket& packet, IClient* client,
                             IChatClient*)
    {
        const PayloadServerCreateGuided& wire = packet.Wire;
        ServerCreateGuidedInfo info;
        info.ObjID = wire.ObjID;
        BitCopy(info.Position.x, wire.PosXBits);
        BitCopy(info.Position.y, wire.PosYBits);
        BitCopy(info.Position.z, wire.PosZBits);
        BitCopy(info.Orientation.w, wire.OrientWBits);
        BitCopy(info.Orientation.x, wire.OrientXBits);
        BitCopy(info.Orientation.y, wire.OrientYBits);
        BitCopy(info.Orientation.z, wire.OrientZBits);
        info.TargetID = wire.TargetID;
        info.TargetSubObjID = wire.TargetSubObjID;
        info.Pad26 = 0;
        info.ArchetypeNickname = wire.ArchetypeNickname;
        info.OwnerPlayer = wire.OwnerPlayer;
        info.OwnerID = wire.OwnerID;
        info.SubObjID = wire.SubObjID;
        info.Pad36 = 0;
        client->SendServerCreateGuided(LOCAL_CLIENT_ID, info);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT
// LOCAL_CLIENT_ID is by value here.
// ===========================================================================
bool Fill(CServerRequestSpaceScriptPacket& packet, const ServerRequestSpaceScriptInfo& info)
{
    PayloadServerRequestSpaceScript& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.PosXBits = info.PosXBits;
    wire.PosYBits = info.PosYBits;
    wire.PosZBits = info.PosZBits;
    // Only REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM and REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY
    // are mapped; any other value keeps the constructor's seed of 1, so it ships 1.
    if (info.CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM)
    {
        wire.CameraModeWire = 1;
    }
    else if (info.CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY)
    {
        wire.CameraModeWire = 0;
    }
    else
    {
        wire.CameraModeWire = 1;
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
        // A name that cannot be copied (memory exhausted) fails the packet.
        if (wire.Name == nullptr)
        {
            return false;
        }
        wire.NameSize = length + 1;
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // A zero camera byte selects identity orientation. All other values keep the transform.
    bool DeliverRequestSpaceScript(const CServerRequestSpaceScriptPacket& packet,
                                   IClient* client, IChatClient*)
    {
        const PayloadServerRequestSpaceScript& wire = packet.Wire;
        ServerRequestSpaceScriptInfo info;
        info.ObjectID = wire.ObjectID;
        info.PosXBits = wire.PosXBits;
        info.PosYBits = wire.PosYBits;
        info.PosZBits = wire.PosZBits;
        info.CameraMode = (wire.CameraModeWire == 0) ? REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY : REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
        // Copied up to and including the NUL with no bound, skipped on null. The rest of the
        // field is zero.
        for (unsigned int i = 0; i < REQUEST_SPACE_SCRIPT_NAME_SIZE; ++i)
        {
            info.Name[i] = '\0';
        }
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
bool Fill(CServerSetDirectivePacket& packet, const PayloadServerSetDirective& info)
{
    packet.Wire = info;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverSetDirective(const CServerSetDirectivePacket& packet, IClient* client,
                             IChatClient*)
    {
        const PayloadServerSetDirective& wire = packet.Wire;
        PayloadServerSetDirective info = wire;
        client->SendServerSetDirective(LOCAL_CLIENT_ID, info);
        return true;
    }

    // ===========================================================================
    // The flattened-FmtStr family: ch2 0x29, 0x2b, 0x34, 0x35, 0x45.
    //
    // The COMMON.DLL entry points used for this (Flatten, Unflatten, ~FmtStr,
    // Val::GetFlattenedSize) are declared in FmtStr.h; see the family section in
    // Payloads.h. RPCFlattenFmtStr / RPCUnflattenFmtStr live in Containers.cpp (ch1
    // POP_UP_DIALOG uses the same pair).
    // ===========================================================================

} // namespace

// ===========================================================================
// ch2 0x29 FLPACKET_SERVER_SETREPUTATION
// The receiver calls the same method on the real IClient, so the argument struct
// round-trips: VibeHandle, Attitude and Affiliation, the relation array via the packet's
// list, both FmtStrs and the wide name. LOCAL_CLIENT_ID is by value.
//
// The sender omits Rank even when Reputation::Vibe::Get fills it.
// ===========================================================================
bool Fill(CServerSetReputationPacket& packet, const ServerSetReputationInfo& info)
{
    // Stores go field by field into the freshly built packet; everything else
    // keeps the constructor's seed: five fields set to 1, 2, 4, 8 and 0x10, a zero mask
    // byte, a null display name and the relation list's dummy. A whole-payload write would
    // clobber those and leak the dummy.
    PayloadServerSetReputation* wire = &packet.Wire;
    wire->VibeHandle = (unsigned int)info.VibeHandle;
    wire->Affiliation = info.Affiliation;
    // Size (6 + the Val sizes), bare operator new, FmtStr::Flatten.
    wire->NameABuffer = RPCFlattenFmtStr(info.NameA, wire->NameASize);
    wire->NameBBuffer = RPCFlattenFmtStr(info.NameB, wire->NameBSize);
    // A block, name or relation that cannot be allocated (memory exhausted) fails the
    // packet, which frees what it already holds.
    if (wire->NameABuffer == nullptr || wire->NameBBuffer == nullptr)
    {
        return false;
    }

    // Unbounded wcslen, then the copy: an empty name ships no block. The block is operator
    // new((len+1)*4) -- four bytes per wchar_t -- but only (len+1)*2 bytes are copied.
    const wchar_t* nameSource = info.DisplayName;
    unsigned int nameChars = 0;
    while (nameSource[nameChars] != L'\0')
    {
        ++nameChars;
    }
    if (nameChars != 0)
    {
        const unsigned int total = nameChars + 1;
        wchar_t* nameBlock = static_cast<wchar_t*>(::operator new(total * 4, std::nothrow));
        if (nameBlock == nullptr)
        {
            return false;
        }
        for (unsigned int i = 0; i < total; ++i)
        {
            nameBlock[i] = nameSource[i];
        }
        wire->DisplayName = nameBlock;
        wire->DisplayNameLength = total;
    }

    // One push_back per element (see the relation-list note in Containers.h).
    RPCRelationList* list = &wire->Relations;
    const unsigned int count = info.RelationCount;
    for (unsigned int i = 0; i < count; ++i)
    {
        // Reputation::Relation -> its wire view RPCRelation (same two dwords).
        if (!RPCRelationListPushBack(list,
                reinterpret_cast<const RPCRelation&>(info.Relations[i])))
        {
            return false;
        }
    }
    wire->Attitude = info.Attitude;
    return true;
}

// Helpers local to this file.
namespace
{
    // Builds the client relation array from the non-null entries and passes its count as a byte.
    bool DeliverSetReputation(const CServerSetReputationPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerSetReputation& wire = packet.Wire;

        ServerSetReputationInfo info;
        info.VibeHandle = (int)wire.VibeHandle;
        info.Attitude = wire.Attitude;
        info.Affiliation = wire.Affiliation;
        info.Rank = 0;
        info.Relations = nullptr;
        info.RelationCount = 0;
        info.Pad_0x15[0] = 0;
        info.Pad_0x15[1] = 0;
        info.Pad_0x15[2] = 0;
        for (unsigned int i = 0; i < 24; ++i)
        {
            info.DisplayName[i] = L'\0';
        }

        RPCUnflattenFmtStr(info.NameA, wire.NameABuffer, wire.NameASize);
        RPCUnflattenFmtStr(info.NameB, wire.NameBBuffer, wire.NameBSize);

        // A longer name than the record holds is cut.
        if (wire.DisplayName != nullptr)
        {
            const unsigned int nameLength = sizeof(info.DisplayName) / sizeof(info.DisplayName[0]);
            wcsncpy(info.DisplayName, wire.DisplayName, nameLength - 1);
            info.DisplayName[nameLength - 1] = L'\0';
        }

        const RPCRelationList* list = &packet.Wire.Relations;
        // The packet's list is read in place; size counts only its non-null values.
        unsigned int size = 0;
        for (const RPCRelationNode* node = list->Head->Next; node != list->Head;
             node = node->Next)
        {
            if (node->Value != nullptr)
            {
                ++size;
            }
        }
        // The size is tested as a dword but ships as a byte count.
        info.RelationCount = (unsigned char)(size & 0xff);
        RPCRelation* items = nullptr;
        if (size != 0)
        {
            // The walk covers the whole list with a 16-bit index, no bound against size.
            items = static_cast<RPCRelation*>(
                ::operator new(sizeof(RPCRelation) * size, std::nothrow));
            // Without the array (memory exhausted) the packet is dropped.
            if (items == nullptr)
            {
                return true;
            }
            const RPCRelationNode* dummy = list->Head;
            unsigned short at = 0;
            for (const RPCRelationNode* node = dummy->Next; node != dummy; node = node->Next)
            {
                if (node->Value != nullptr)
                {
                    items[at] = *node->Value;
                    ++at;
                }
            }
            // The wire view back to Reputation::Relation (same two dwords).
            info.Relations = reinterpret_cast< ::Reputation::Relation*>(items);
        }

        client->SendServerSetReputation(LOCAL_CLIENT_ID, info);

        // Freed only when the byte count is non-zero, so a list of exactly 256*k
        // relations leaks the array. Count and pointer are read back from the local.
        if (info.RelationCount > 0)
        {
            ::operator delete(info.Relations);
        }
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x2b FLPACKET_SERVER_SETGROUPFEELINGS
// The receiver calls the same method. No FmtStr: the name is a narrow string written with
// operator new + strncpy (the count in NameSize) and read back by strncpy. The relation list is the same
// std::list<Relation*> as 0x29.
// ===========================================================================
bool Fill(CServerSetGroupFeelingsPacket& packet, const ServerSetGroupFeelingsInfo& info)
{
    // The constructor zeroed the name pair and built the relation list's
    // dummy, so no whole-payload write (it would leak the dummy).
    PayloadServerSetGroupFeelings* wire = &packet.Wire;

    // Unbounded strlen+1 is both block size and count; no zero-length test, so an empty
    // name still ships one byte.
    unsigned int length = 0;
    while (info.Name[length] != '\0')
    {
        ++length;
    }
    const unsigned int total = length + 1;
    char* block = static_cast<char*>(::operator new(total, std::nothrow));
    // A name or relation that cannot be allocated (memory exhausted) fails the packet,
    // which frees what it already holds.
    if (block == nullptr)
    {
        return false;
    }
    for (unsigned int i = 0; i < total; ++i)
    {
        block[i] = info.Name[i];
    }
    wire->Name = block;
    wire->NameSize = total;

    // As in SETREPUTATION, one push_back per element (Containers.h, relation list).
    RPCRelationList* list = &wire->Relations;
    const unsigned int count = info.RelationCount;
    for (unsigned int i = 0; i < count; ++i)
    {
        if (!RPCRelationListPushBack(list,
                reinterpret_cast<const RPCRelation&>(info.Relations[i])))
        {
            return false;
        }
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // Skips null relations. The array stays allocated after the client call.
    bool DeliverSetGroupFeelings(const CServerSetGroupFeelingsPacket& packet,
                                 IClient* client, IChatClient*)
    {
        const PayloadServerSetGroupFeelings& wire = packet.Wire;

        ServerSetGroupFeelingsInfo info;
        for (unsigned int i = 0; i < 0x10; ++i)
        {
            info.Name[i] = '\0';
        }
        info.Relations = nullptr;
        info.RelationCount = 0;
        info.Pad_0x15[0] = 0;
        info.Pad_0x15[1] = 0;
        info.Pad_0x15[2] = 0;

        // A longer name than the record holds is cut.
        if (wire.Name != nullptr)
        {
            const unsigned int count = wire.NameSize < sizeof(info.Name) ? wire.NameSize : sizeof(info.Name);
            strncpy(info.Name, wire.Name, count);
            info.Name[sizeof(info.Name) - 1] = '\0';
        }

        const RPCRelationList* list = &packet.Wire.Relations;
        // Null values are not counted.
        unsigned int size = 0;
        for (const RPCRelationNode* node = list->Head->Next; node != list->Head;
             node = node->Next)
        {
            if (node->Value != nullptr)
            {
                ++size;
            }
        }
        info.RelationCount = (unsigned char)(size & 0xff);
        RPCRelation* items = nullptr;
        if (size != 0) // tested as a dword
        {
            // Whole list, 16-bit index, null values skipped, no bound against size.
            items = static_cast<RPCRelation*>(
                ::operator new(sizeof(RPCRelation) * size, std::nothrow));
            // Without the array (memory exhausted) the packet is dropped.
            if (items == nullptr)
            {
                return true;
            }
            const RPCRelationNode* dummy = list->Head;
            unsigned short at = 0;
            for (const RPCRelationNode* node = dummy->Next; node != dummy; node = node->Next)
            {
                if (node->Value != nullptr)
                {
                    items[at] = *node->Value;
                    ++at;
                }
            }
            info.Relations = reinterpret_cast< ::Reputation::Relation*>(items);
        }

        client->SendServerSetGroupFeelings(LOCAL_CLIENT_ID, info);

        // The receiver copies the relations, so the array is freed after the call.
        ::operator delete(items);
        return true;
    }

} // namespace

// ===========================================================================
// ch2 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE
// The receiver calls the same method. The index byte is zero-extended to a dword going out and read back as a byte. The
// literal 1 travels by reference.
// ===========================================================================
bool Fill(CServerReplaceMissionObjectivePacket& packet,
          const ServerReplaceMissionObjectiveInfo& info)
{
    PayloadServerReplaceMissionObjective* wire =
        &packet.Wire;
    wire->MissionID = info.MissionID;
    wire->ObjectiveIndex = info.ObjectiveIndex;
    wire->TextBuffer = RPCFlattenFmtStr(info.Text, wire->TextSize);
    // A text block that cannot be allocated (memory exhausted) fails the packet.
    if (wire->TextBuffer == nullptr)
    {
        return false;
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // The packet carries the objective index and text. The client receives zero for the type.
    bool DeliverReplaceMissionObjective(const CServerReplaceMissionObjectivePacket& packet,
                                        IClient* client, IChatClient*)
    {
        const PayloadServerReplaceMissionObjective& wire = packet.Wire;

        ServerReplaceMissionObjectiveInfo info;
        info.MissionID = wire.MissionID;
        info.ObjectiveType = 0;
        info.ObjectiveIndex = (unsigned char)(wire.ObjectiveIndex & 0xff);
        info.Pad_0x21[0] = 0;
        info.Pad_0x21[1] = 0;
        info.Pad_0x21[2] = 0;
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
bool Fill(CServerSetMissionMessagePacket& packet, const SetMissionMessageInfo& message)
{
    PayloadServerSetMissionMessage* wire = &packet.Wire;
    wire->TextBuffer = RPCFlattenFmtStr(message.Text, wire->TextSize);
    // A text block that cannot be allocated (memory exhausted) fails the packet.
    if (wire->TextBuffer == nullptr)
    {
        return false;
    }
    wire->Type = message.Type;
    return true;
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
// The receiver calls the same method. Two top-level FmtStrs, a count, and a list of
// per-objective records.
//
// The receiver rebuilds the element array with an array new (count cookie, FmtStr
// constructor per element) and walks the list with the linear accessor
// RPCMissionObjectiveListAt (element i costs i steps; null once the walk runs off the
// end). LOCAL_CLIENT_ID is by reference.
// ===========================================================================
bool Fill(CServerSetMissionObjectivesPacket& packet, const ServerSetMissionObjectivesInfo& info)
{
    // The constructor zeroed the two text pairs and built the record list's dummy, so no
    // whole-payload write (it would leak the dummy).
    PayloadServerSetMissionObjectives* wire =
        &packet.Wire;
    wire->MissionID = info.MissionID;
    wire->MissionType = info.MissionType;                   // zero-extended
    wire->TextABuffer = RPCFlattenFmtStr(info.Title, wire->TextASize);
    wire->TextBBuffer = RPCFlattenFmtStr(info.Description, wire->TextBSize);
    // A text block, record or node that cannot be allocated (memory exhausted) fails the
    // packet, which frees what it already holds.
    if (wire->TextABuffer == nullptr || wire->TextBBuffer == nullptr)
    {
        return false;
    }
    // The dword Count is the only bound.
    const unsigned int count = info.Count;
    for (unsigned int i = 0; i < count; ++i)
    {
        RPCMissionObjectiveRecord* record =
            static_cast<RPCMissionObjectiveRecord*>(
                ::operator new(sizeof(RPCMissionObjectiveRecord), std::nothrow));
        if (record == nullptr)
        {
            return false;
        }
        record->TextSize = 0;
        record->TextBuffer = nullptr;
        record->State = (unsigned char)(info.Entries[i].State & 0xff);
        record->TextBuffer = RPCFlattenFmtStr(info.Entries[i].Text, record->TextSize);
        // The list size and Count go up together.
        if (record->TextBuffer == nullptr || !wire->Objectives.PushBack(record))
        {
            ::operator delete(record->TextBuffer);
            ::operator delete(record);
            return false;
        }
        ++wire->Count;
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // Rebuilds a temporary array for the client. Each lookup starts at the head of the list.
    bool DeliverSetMissionObjectives(const CServerSetMissionObjectivesPacket& packet,
                                     IClient* client, IChatClient*)
    {
        const PayloadServerSetMissionObjectives* wire =
            &packet.Wire;

        ServerSetMissionObjectivesInfo info;
        info.MissionID = wire->MissionID;
        info.Entries = nullptr;
        info.Count = wire->Count;
        info.MissionType = (unsigned char)(wire->MissionType & 0xff);
        info.Pad_0x3d[0] = 0;
        info.Pad_0x3d[1] = 0;
        info.Pad_0x3d[2] = 0;

        RPCUnflattenFmtStr(info.Title, wire->TextABuffer, wire->TextASize);
        RPCUnflattenFmtStr(info.Description, wire->TextBBuffer, wire->TextBSize);

        ServerMissionObjectiveEntry* entries = nullptr;
        const unsigned int count = wire->Count;
        if (count != 0)
        {
            entries = new (std::nothrow) ServerMissionObjectiveEntry[count];
            // Without the array (memory exhausted) the packet is dropped.
            if (entries == nullptr)
            {
                return true;
            }
            for (unsigned int i = 0; i < count; ++i)
            {
                // The sender bumps count and list size together, so the walk never passes the
                // end.
                const RPCMissionObjectiveRecord* record =
                    RPCMissionObjectiveListAt(&wire->Objectives, i);
                entries[i].State = record->State;
                RPCUnflattenFmtStr(entries[i].Text, record->TextBuffer, record->TextSize);
            }
            info.Entries = entries;
        }

        client->SendServerSetMissionObjectives(LOCAL_CLIENT_ID, info);

        // Count and pointer are re-read from the local the slot was handed.
        if (info.Count != 0 && info.Entries != nullptr)
        {
            delete[] info.Entries;
        }
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x4d FLPACKET_SERVER_LOADHINT
// The receiver calls the same method. The object is a CCostumeHint (see Payloads.h).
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
bool Fill(CServerLoadHintPacket& packet, CBaseHint* hint)
{
    PayloadServerLoadHint* wire = &packet.Wire;

    // Serialize returns the byte count.
    unsigned char* serialized = nullptr;
    const unsigned int size = hint->Serialize(&serialized);
    // The copy. A block that cannot be allocated (memory exhausted) fails the packet once the
    // serialized bytes are cleaned up.
    {
        void* block = ::operator new(size, std::nothrow);
        if (block == nullptr)
        {
            hint->CleanUp(serialized);
            return false;
        }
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
    return true;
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
        hint = new (std::nothrow) CRPCLocalCostumeHint;
        // Without the hint (memory exhausted) the packet is dropped.
        if (hint == nullptr)
        {
            return true;
        }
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
bool Fill(CServerObjectCargoUpdatePacket& packet, unsigned int objectID, const EquipDesc& item)
{
    PayloadServerObjectCargoUpdate* wire = &packet.Wire;
    wire->ObjectID = objectID;
    wire->EquipID = item.ID;                              // word
    wire->ArchID = item.ArchID;
    wire->Count = (unsigned short)(item.Count & 0xffff);  // truncated to a word
    wire->Status = item.Health;
    // The Mission byte as stored, not normalised.
    wire->Mission = *reinterpret_cast<const unsigned char*>(&item.Mission);
    return true;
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
// The sender supplies 23 argument dwords. Layout and the per-field accessor list are on
// PayloadServerSendComm.
// ===========================================================================
bool Fill(CServerSendCommPacket& packet, unsigned int senderID, unsigned int receiverID,
          unsigned int voiceID, const Costume& commCostume, unsigned int captionIDs,
          const unsigned int* textIDs, int textCount, unsigned int permutationIDs, float duration,
          bool receiverIsOwnShip)
{
    PayloadServerSendComm& wire = packet.Wire;
    wire.SenderID = senderID;
    wire.ReceiverID = receiverID;
    wire.VoiceID = voiceID;

    wire.CommCostume.Head = commCostume.PartIDs[COSTUME_HEAD];
    wire.CommCostume.Body = commCostume.PartIDs[COSTUME_BODY];
    wire.CommCostume.LeftHand = commCostume.PartIDs[COSTUME_LEFT_HAND];
    wire.CommCostume.RightHand = commCostume.PartIDs[COSTUME_RIGHT_HAND];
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
    wire.CommCostume.Count = accessoryCount;
    for (int i = 0; i < accessoryCount; ++i)
    {
        wire.CommCostume.IDs[i] = commCostume.AccessoryIDs[i];
    }

    wire.CaptionIDs = captionIDs;
    // The old TextIDs pointer is tested and freed.
    if (wire.TextIDs != nullptr)
    {
        ::operator delete(wire.TextIDs);
    }
    // operator new(textCount << 2) whatever its sign, then textCount dwords copied out of
    // textIDs while textCount > 0.
    wire.TextIDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)textCount << 2, std::nothrow));
    // The block is null when memory is exhausted; a comm with texts is then not sent.
    if (wire.TextIDs == nullptr && textCount > 0)
    {
        return false;
    }
    // Truncated to a byte here and sign-extended back by the receiver; both reproduced.
    wire.TextCount = (unsigned char)((unsigned int)textCount & 0xff);
    for (int i = 0; i < textCount; ++i)
    {
        wire.TextIDs[i] = textIDs[i];
    }

    wire.PermutationIDs = permutationIDs;
    wire.DurationBits = BitCast<unsigned int>(duration);
    wire.ReceiverIsOwnShip = (unsigned char)(receiverIsOwnShip ? 1 : 0);
    return true;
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
    // The thirteen CommCostume dwords are the by-value Costume, in its own order: PartIDs[4],
    // AccessoryIDs[8], AccessoryCount.
    Costume commCostume;
    commCostume.PartIDs[COSTUME_HEAD] = wire.CommCostume.Head;
    commCostume.PartIDs[COSTUME_BODY] = wire.CommCostume.Body;
    commCostume.PartIDs[COSTUME_LEFT_HAND] = wire.CommCostume.LeftHand;
    commCostume.PartIDs[COSTUME_RIGHT_HAND] = wire.CommCostume.RightHand;
    for (unsigned int i = 0; i < COSTUME_ACCESSORY_CAPACITY; ++i)
    {
        commCostume.AccessoryIDs[i] = wire.CommCostume.IDs[i];
    }
    commCostume.AccessoryCount = (unsigned int)wire.CommCostume.Count;
    float duration = 0.0f;
    RPCSetFloatBits(duration, wire.DurationBits);
    client->SendServerSendComm(LOCAL_CLIENT_ID,
                               wire.SenderID, wire.ReceiverID, wire.VoiceID,
                               commCostume,
                               wire.CaptionIDs,
                               wire.TextIDs,
                               bufferCount,
                               wire.PermutationIDs,
                               duration,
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

// True when the create-object record holds one equipment item per wire record. The record's
// vector leaves out an item it cannot grow for (memory exhausted); the receivers then drop the
// packet, as a ship or solar created without the item would differ from the server's.
bool RPCCreateObjectEquipmentComplete(const CEqObjCreateInfo& dest,
                                      const RPCCreateObjectWire& wire)
{
    const RPCEquipWireListHeader* const list = wire.Equipment.GetList();
    const unsigned int expected = (list != nullptr) ? list->Size : 0;
    return (unsigned int)(dest.Equipment.End - dest.Equipment.begin()) == expected;
}

} // namespace

// Always sends Destructible and MarkedBy. Only multiplayer adds names and reputation.
bool Fill(CServerCreateSolarPacket& packet, const CSolarCreateInfo& info)
{
    PayloadServerCreateSolar* wire =
        &packet.Wire;
    RPCCreateObjectHeaderWrite(&wire->Header, info);
    wire->Destructible = info.Destructible;
    wire->MarkedBy = info.MarkedBy;
    // The name block keeps the constructor's zeroes; Affiliation and Attitude are not
    // seeded, so in single player they ship uninitialised (the receiver reads them only when
    // !SinglePlayer()).
    if (SinglePlayer())
    {
        return true;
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
    // CREATESOLAR drops the wide name; only CREATESHIP ships it. A block that cannot be
    // allocated (memory exhausted) fails the packet.
    wire->NameABuffer = RPCFlattenFmtStr(nameA, wire->NameASize);
    wire->NameBBuffer = RPCFlattenFmtStr(nameB, wire->NameBSize);
    return wire->NameABuffer != nullptr && wire->NameBBuffer != nullptr;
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
    RPCCreateObjectHeaderRead(info, &wire->Header);
    if (!RPCCreateObjectEquipmentComplete(info, wire->Header))
    {
        return true;
    }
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
bool Fill(CServerCreateShipPacket& packet, const CShipCreateInfo& info)
{
    PayloadServerCreateShip* wire =
        &packet.Wire;
    RPCCreateObjectHeaderWrite(&wire->Header, info);
    wire->UsingTradelane = info.UsingTradelane;
    // The two Vectors move as integers, not through the x87 stack, so bit copies.
    wire->VelXBits = BitCast<unsigned int>(info.Velocity.x);
    std::memcpy(&wire->VelY, &info.Velocity.y, sizeof(wire->VelY));
    std::memcpy(&wire->VelZ, &info.Velocity.z, sizeof(wire->VelZ));
    wire->AngVelXBits = BitCast<unsigned int>(info.AngularVelocity.x);
    std::memcpy(&wire->AngVelY, &info.AngularVelocity.y, sizeof(wire->AngVelY));
    std::memcpy(&wire->AngVelZ, &info.AngularVelocity.z, sizeof(wire->AngVelZ));
    std::memcpy(&wire->Throttle, &info.Throttle, sizeof(wire->Throttle));
    wire->OwnerPlayer = info.OwnerPlayer;
    wire->GroupNameID = (unsigned short)(info.GroupNameID & 0xffff);
    wire->ReputationRank = (unsigned char)(info.ReputationRank & 0xff);
    wire->GroupID = (unsigned short)(info.GroupID & 0xffff);
    wire->MarkedBy = info.MarkedBy;
    // The name block, display name, Affiliation and Attitude keep the constructor's zeroes.
    if (SinglePlayer())
    {
        return true;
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
    // A block that cannot be allocated (memory exhausted) fails the packet.
    if (displayLength == 0)
    {
        wire->NameABuffer = RPCFlattenFmtStr(nameA, wire->NameASize);
        wire->NameBBuffer = RPCFlattenFmtStr(nameB, wire->NameBSize);
        if (wire->NameABuffer == nullptr || wire->NameBBuffer == nullptr)
        {
            return false;
        }
    }
    else
    {
        // DisplayNameLength = wcslen, DisplayName = operator new((len*2)+2) + wcscpy.
        wchar_t* copy = static_cast<wchar_t*>(
            ::operator new((displayLength * 2) + 2u, std::nothrow));
        if (copy == nullptr)
        {
            return false;
        }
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
    return true;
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
    RPCCreateObjectHeaderRead(info, &wire->Header);
    if (!RPCCreateObjectEquipmentComplete(info, wire->Header))
    {
        return true;
    }
    info.UsingTradelane = wire->UsingTradelane != 0;
    info.OwnerPlayer = wire->OwnerPlayer;
    info.GroupID = (unsigned int)wire->GroupID;      // zero-extended
    info.GroupNameID = (unsigned int)wire->GroupNameID;      // zero-extended
    info.ReputationRank = (unsigned int)wire->ReputationRank;  // zero-extended
    info.Throttle = wire->Throttle;
    std::memcpy(&info.AngularVelocity.x, &wire->AngVelXBits,
                sizeof(wire->AngVelXBits));
    info.AngularVelocity.y = wire->AngVelY;
    info.AngularVelocity.z = wire->AngVelZ;
    std::memcpy(&info.Velocity.x, &wire->VelXBits,
                sizeof(wire->VelXBits));
    info.Velocity.y = wire->VelY;
    info.Velocity.z = wire->VelZ;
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
bool Fill(CDAPCharacterInfo& packet, const CharacterSet& characters)
{
    // The caller's CharacterSet is Server.dll's IServerImpl::CharacterInfoReq local. The packet
    // ctor already built the list's dummy.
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
        // A record that cannot be allocated, built or linked (memory exhausted) fails the
        // packet, which frees the records it already holds.
        RPCCharacterInfoWireRecord* copy = new (std::nothrow) RPCCharacterInfoWireRecord();
        if (copy == nullptr)
        {
            return false;
        }
        if (!RPCCharacterInfoRecordToWire(copy, record))
        {
            delete copy;
            return false;
        }
        if (!wire->Records.PushBack(copy))
        {
            RPCCharacterInfoWireRecordFree(copy);
            return false;
        }
        previous = record;
    }
    wire->SaveFailureCount = characters.SaveFailureCount;
    return true;
}

// Helpers local to this file.
namespace
{


// HandleCharacterInfo's own local std::list<record*>: a bare operator new dummy linked to
// itself; torn down after the client call node by node, then the dummy. Nodes only: each
// record was freed inside the loop right after its conversion. A throw tears the list down
// too.
struct CharacterInfoLocalList
{
    RPCCharacterInfoWireList List;

    CharacterInfoLocalList()
    {
        List.Allocator = 0;
        RPCCharacterInfoWireNode* dummy = static_cast<RPCCharacterInfoWireNode*>(
            ::operator new(sizeof(RPCCharacterInfoWireNode)));
        dummy->Next = dummy;
        dummy->Prev = dummy;
        dummy->Value = nullptr;      // the dummy's value is never read
        List.Head = dummy;
        List.Size = 0;
    }

    // The conversion loop frees the copied records. Only the nodes and sentinel remain.
    ~CharacterInfoLocalList()
    {
        RPCCharacterInfoWireNode* node = List.Head->Next;
        while (node != List.Head)
        {
            RPCCharacterInfoWireNode* erased = node;
            node = node->Next;
            erased->Prev->Next = erased->Next;
            erased->Next->Prev = erased->Prev;
            ::operator delete(erased);
            --List.Size;
        }
        ::operator delete(List.Head);
        List.Head = nullptr;
        List.Size = 0;
    }

private:
    CharacterInfoLocalList(const CharacterInfoLocalList&);
    CharacterInfoLocalList& operator=(const CharacterInfoLocalList&);
};

}  // namespace

// The body of IServerImpl::HandleCharacterInfo; IServerImpl.cpp's exported member forwards
// here. clientID is SendServerCharacterInfo's first argument (the HandlePacket case passes
// 1). The packet must not be null, unlike in HandleDamageObject.
__declspec(dllexport) bool RPCHandleCharacterInfo(const CDAPacket* packet, IClient* client, unsigned int clientID)
{
    const PayloadServerCharacterInfo* wire =
        &static_cast<const CDAPCharacterInfo*>(packet)->Wire;
    // The local CharacterSet: a MetaList (m_UseHeap = false) that behaves as a
    // COwnerList<CharacterSet::CharacterInfo>; its destructor frees every record and node
    // after the client has consumed it.
    CharacterSet set;

    // The packet's records are deep-copied into the local list; everything below reads the
    // copy, not the packet.
    CharacterInfoLocalList local;
    local.List.Copy(&wire->Records);

    for (const RPCCharacterInfoWireNode* node = local.List.Head->Next;
         node != local.List.Head; node = node->Next)
    {
        // The copy never appends a null value.
        const RPCCharacterInfoWireRecord* source = node->Value;
        // The game reads every entry of the set; a character that cannot be allocated (memory
        // exhausted) is left out.
        CharacterSet::CharacterInfo* record =
            new (std::nothrow) CharacterSet::CharacterInfo();
        if (record != nullptr)
        {
            RPCCharacterInfoRecordFromWire(record, source);
            // MetaList::Append.
            set.Characters.Append(record);
        }
        // The copied wire record is torn down on the spot; the node keeps the pointer.
        if (node->Value != nullptr)
        {
            RPCCharacterInfoWireRecordFree(node->Value);
        }
    }
    set.SaveFailureCount = wire->SaveFailureCount;
    client->SendServerCharacterInfo(clientID, set);
    return true;
}

// Helpers local to this file.
namespace
{
    // The HandlePacket case: HandleCharacterInfo(packet, the real client, 1).
    bool DeliverCharacterInfo(const CDAPCharacterInfo& packet,
                              IClient* client, IChatClient*)
    {
        return RPCHandleCharacterInfo(&packet, client, 1);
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
