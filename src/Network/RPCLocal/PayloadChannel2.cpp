// The channel 2 packets (server to client): the Fill function of each (PayloadChannel2Internal.h)
// stores the arguments of the local client proxy's sender, the Deliver function calls the real
// IClient in freelancer.exe. The table at the end lists them.
//
// Retail: rpclocal.dll, the channel-2 cases of IServerImpl::HandlePacket.

#include "PayloadChannel2Internal.h"
#include "CodecInternal.h"
#include "PacketClassesInternal.h"
#include "ContainersInternal.h"
#include "RPC/IClient.h"
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "RPC/IClientArgs.h"
#include "Decomp/BitCast.h"

#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <new>

// Every client id passed to the client is LOCAL_CLIENT_ID. A value that the packet carries wider
// or narrower than the argument is cut or widened without a test.

// Helpers local to this file.
namespace
{
    // Delivery functions for several packets.

    // Passes the value of the packet, converted to ParamType.
    template<typename PacketType, typename ParamType,
             void (IClient::*Method)(unsigned int, ParamType)>
    void DeliverValue(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, (ParamType)packet.Wire.Value);
    }

    template<typename PacketType, typename ParamType,
             void (IClient::*Method)(const unsigned int&, ParamType)>
    void DeliverValueByRef(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, (ParamType)packet.Wire.Value);
    }

    template<typename PacketType,
             void (IClient::*Method)(unsigned int, unsigned int, unsigned int)>
    void DeliverPair(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, packet.Wire.Field_0x00, packet.Wire.Field_0x04);
    }

    template<typename PacketType,
             void (IClient::*Method)(unsigned int, const unsigned char*, unsigned int)>
    void DeliverBlob(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(packet.Wire.Buffer),
                          packet.Wire.Size);
    }
} // namespace

void Fill(CServerSetShipArchPacket& packet, unsigned int shipArchID)
{
    packet.Wire.Value = shipArchID;
}

void Fill(CServerSendNNMessagePacket& packet, unsigned int messageID)
{
    packet.Wire.Value = messageID;
}

void Fill(CServerLoginResponsePacket& packet, unsigned char status)
{
    packet.Wire.Value = status;
}

// Helpers local to this file.
namespace
{
    void DeliverLoginResponse(const CServerLoginResponsePacket& packet,
                              IClient* client, IChatClient*)
    {
        client->SendServerLoginResponse(LOCAL_CLIENT_ID, packet.Wire.Value);
    }
} // namespace

void Fill(CServerDestroyObjectPacket& packet, const ServerDestroyObjectInfo& info)
{
    packet.Wire.ObjectID = info.ObjectID;
    packet.Wire.DestroyType = (unsigned char)info.DestroyType;
}

// Helpers local to this file.
namespace
{
    void DeliverDestroyObject(const CServerDestroyObjectPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerDestroyObject& wire = packet.Wire;
        ServerDestroyObjectInfo info;
        info.ObjectID = wire.ObjectID;
        info.DestroyType = wire.DestroyType;
        client->SendServerDestroyObject(LOCAL_CLIENT_ID, info);
    }
} // namespace

void Fill(CServerLaunchPacket& packet, const ServerLaunchInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverLaunch(const CServerLaunchPacket& packet, IClient* client,
                       IChatClient*)
    {
        client->SendServerLaunch(LOCAL_CLIENT_ID, packet.Wire);
    }
} // namespace

void Fill(CServerActivateObjectPacket& packet, const PayloadServerActivateObject& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverActivateObject(const CServerActivateObjectPacket& packet,
                               IClient* client, IChatClient*)
    {
        client->SendServerActivateObject(LOCAL_CLIENT_ID, packet.Wire);
    }
} // namespace

void Fill(CServerLandPacket& packet, const ServerLandInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverLand(const CServerLandPacket& packet, IClient* client, IChatClient*)
    {
        client->SendServerLand(LOCAL_CLIENT_ID, packet.Wire);
    }
} // namespace

void Fill(CServerSystemSwitchOutPacket& packet, const ServerSystemSwitchOutInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverSystemSwitchOut(const CServerSystemSwitchOutPacket& packet,
                                IClient* client, IChatClient*)
    {
        client->SendServerSystemSwitchOut(LOCAL_CLIENT_ID, packet.Wire);
    }
} // namespace

void Fill(CServerRequestCreateShipRespPacket& packet, bool success, unsigned int shipID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.Success = (unsigned char)(success ? 1 : 0);
}

// Helpers local to this file.
namespace
{
    void DeliverRequestCreateShipResp(const CServerRequestCreateShipRespPacket& packet,
                                      IClient* client, IChatClient*)
    {
        const PayloadServerRequestCreateShipResp& wire = packet.Wire;
        client->SendServerRequestCreateShipResp(LOCAL_CLIENT_ID, wire.Success != 0, wire.ShipID);
    }
} // namespace

void Fill(CServerCreateMinePacket& packet, const ServerCreateProjectileInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverCreateMine(const CServerCreateMinePacket& packet, IClient* client,
                           IChatClient*)
    {
        client->SendServerCreateMine(LOCAL_CLIENT_ID, packet.Wire);
    }
} // namespace

// Only a name that is not empty and belongs to a mounted item is sent.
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

    // Internal equipment has a name too (that of the cargo bay), so the name alone does not tell.
    if (!item.IsInternal())
    {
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
    // The hardpoint name is copied with StringAlloc, because the packet is freed after the call.
    void DeliverSetAddItem(const CServerSetAddItemPacket& packet, IClient* client,
                           IChatClient*)
    {
        const PayloadServerSetAddItem& wire = packet.Wire;
        EquipDesc desc;
        desc.SetArchID(wire.ArchID);
        desc.SetID((unsigned short)wire.ID);
        desc.SetCount(wire.Count);
        desc.SetStatus(wire.Health);
        desc.SetEquipped(wire.Equipped);
        desc.Mission = (wire.Mission != 0);
        if (wire.HardpointSize != 0)
        {
            CacheString interned;
            interned.Value = StringAlloc(wire.Hardpoint, false);
            desc.SetHardpoint(interned);
        }
        else
        {
            desc.MakeInternal();
        }
        client->SendServerSetAddItem(LOCAL_CLIENT_ID, (int)wire.AddResult, desc);
    }
} // namespace

void Fill(CServerSetRemoveItemPacket& packet, int removeResult, unsigned short itemID, int count)
{
    PayloadServerSetRemoveItem& wire = packet.Wire;
    wire.RemoveResult = (unsigned int)removeResult;
    wire.ItemID = itemID;
    wire.Count = (unsigned int)count;
}

// Helpers local to this file.
namespace
{
    void DeliverSetRemoveItem(const CServerSetRemoveItemPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerSetRemoveItem& wire = packet.Wire;
        client->SendServerSetRemoveItem(LOCAL_CLIENT_ID, (int)wire.RemoveResult,
                                        (unsigned short)wire.ItemID,
                                        (int)wire.Count);
    }
} // namespace

void Fill(CServerExplodeAsteroidMinePacket& packet, const MineExplosion& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverExplodeAsteroidMine(const CServerExplodeAsteroidMinePacket& packet,
                                    IClient* client, IChatClient*)
    {
        client->SendServerExplodeAsteroidMine(LOCAL_CLIENT_ID, packet.Wire);
    }
} // namespace

void Fill(CServerSetMissionObjectiveStatePacket& packet, const ServerMissionObjectiveStateInfo& info)
{
    PayloadServerSetMissionObjectiveState& wire = packet.Wire;
    wire.MissionID = info.MissionID;
    wire.ObjectiveIndex = (unsigned int)info.ObjectiveIndex;
    wire.State = (unsigned short)info.State;
}

// Helpers local to this file.
namespace
{
    void DeliverSetMissionObjectiveState(const CServerSetMissionObjectiveStatePacket& packet,
                                         IClient* client, IChatClient*)
    {
        const PayloadServerSetMissionObjectiveState& wire = packet.Wire;
        ServerMissionObjectiveStateInfo info = {};
        info.MissionID = wire.MissionID;
        info.ObjectiveIndex = (unsigned char)wire.ObjectiveIndex;
        info.State = (unsigned int)wire.State;
        client->SendServerSetMissionObjectiveState(LOCAL_CLIENT_ID, info);
    }
} // namespace

void Fill(CServerItemTractoredPacket& packet, const PayloadServerItemTractored& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverItemTractored(const CServerItemTractoredPacket& packet,
                              IClient* client, IChatClient*)
    {
        client->SendServerItemTractored(LOCAL_CLIENT_ID, packet.Wire);
    }
} // namespace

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
    void DeliverRepairObject(const CServerRepairObjectPacket& packet, IClient* client,
                             IChatClient*)
    {
        const PayloadServerRepairObject& wire = packet.Wire;
        ServerRepairObjectInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.EquipID = (unsigned short)wire.EquipID;
        info.Points = wire.Points;
        client->SendServerRepairObject(LOCAL_CLIENT_ID, info);
    }
} // namespace

void Fill(CServerBurnFusePacket& packet, const ServerBurnFuseInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverBurnFuse(const CServerBurnFusePacket& packet, IClient* client,
                         IChatClient*)
    {
        client->SendServerBurnFuse(LOCAL_CLIENT_ID, packet.Wire);
    }

    void DeliverSetStoryCue(const CServerSetStoryCuePacket& packet, IClient* client,
                            IChatClient*)
    {
        client->SendServerSetStoryCue(LOCAL_CLIENT_ID, packet.Wire.Value);
    }
} // namespace

// The last three values are cut to a byte.
void Fill(CServerRequestReturnedPacket& packet, unsigned int shipID, int requestType, int response,
          int extra)
{
    PayloadServerRequestReturned& wire = packet.Wire;
    wire.ShipID = shipID;
    wire.RequestType = (unsigned char)requestType;
    wire.Response = (signed char)response;
    wire.Extra = (signed char)extra;
}

// Helpers local to this file.
namespace
{
    // Response and Extra keep their sign.
    void DeliverRequestReturned(const CServerRequestReturnedPacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadServerRequestReturned& wire = packet.Wire;
        client->SendServerRequestReturned(LOCAL_CLIENT_ID,
                       wire.ShipID,
                       (int)wire.RequestType,
                       (int)wire.Response,
                       (int)wire.Extra);
    }

} // namespace

void Fill(CServerMarkObjPacket& packet, unsigned int objectID, MarkObjMode markType)
{
    packet.Wire.ObjectID = objectID;
    packet.Wire.MarkType = (unsigned char)markType;
}

// Helpers local to this file.
namespace
{
    void DeliverMarkObj(const CServerMarkObjPacket& packet, IClient* client,
                        IChatClient*)
    {
        const PayloadServerMarkObj& wire = packet.Wire;
        client->SendServerMarkObj(LOCAL_CLIENT_ID, wire.ObjectID, (MarkObjMode)wire.MarkType);
    }
} // namespace

void Fill(CServerCfgInterfaceNotificationPacket& packet,
          const PayloadServerCfgInterfaceNotification& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverCfgInterfaceNotification(const CServerCfgInterfaceNotificationPacket& packet,
                                         IClient* client, IChatClient*)
    {
        const PayloadServerCfgInterfaceNotification& wire = packet.Wire;
        PayloadServerCfgInterfaceNotification info = {};
        info.NotifType = wire.NotifType;
        info.Param = wire.Param;
        info.Enable = (unsigned char)((wire.Enable != 0) ? 1 : 0);
        client->SendServerCfgInterfaceNotification(LOCAL_CLIENT_ID, info);
    }
} // namespace

void Fill(CServerSetHullStatusPacket& packet, float hullStatus)
{
    packet.Wire.HullStatus = hullStatus;
}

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
    void DeliverSetGuidedTarget(const CServerSetGuidedTargetPacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadServerSetGuidedTarget& wire = packet.Wire;
        client->SendServerSetGuidedTarget(LOCAL_CLIENT_ID, wire.GuidedID, wire.TargetID, wire.TargetSubObjID);
    }
} // namespace

void Fill(CServerSetCameraPacket& packet, const PayloadServerSetCamera& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverSetCamera(const CServerSetCameraPacket& packet, IClient* client,
                          IChatClient*)
    {
        client->SendServerSetCamera(LOCAL_CLIENT_ID, packet.Wire);
    }

    void DeliverRevertCamera(const CServerRevertCameraPacket&, IClient* client,
                             IChatClient*)
    {
        client->SendServerRevertCamera(LOCAL_CLIENT_ID);
    }

    void DeliverCancelMusic(const CServerCancelMusicPacket&, IClient* client,
                            IChatClient*)
    {
        client->SendServerCancelMusic(LOCAL_CLIENT_ID);
    }
} // namespace

void Fill(CServerUseItemPacket& packet, const PayloadServerUseItem& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverUseItem(const CServerUseItemPacket& packet, IClient* client,
                        IChatClient*)
    {
        client->SendServerUseItem(LOCAL_CLIENT_ID, packet.Wire);
    }
} // namespace

// Types and helpers local to this file.
namespace
{
void DeliverSetHullStatus(const CServerSetHullStatusPacket& packet,
                          IClient* client, IChatClient*)
{
    client->SendServerSetHullStatus(LOCAL_CLIENT_ID, packet.Wire.HullStatus);
}

void DeliverGFMissionVendorWhyEmpty(const CServerGFMissionVendorWhyEmptyPacket& packet,
                                    IClient* client, IChatClient*)
{
    client->SendServerGFMissionVendorWhyEmpty(LOCAL_CLIENT_ID, (unsigned int)packet.Wire.Value);
}

// The hardpoint names in the result do not point into the packet.
EquipDescVector ToEquipDescVector(const RPCEquipWireList& equipment)
{
    EquipDescList items;
    equipment.ApplyTo(items, false);
    return EquipDescVector(items);
}

void DeliverSetEquipment(const CServerSetEquipmentPacket& packet, IClient* client,
                         IChatClient*)
{
    client->SendServerSetEquipment(LOCAL_CLIENT_ID, ToEquipDescVector(packet.Wire));
}

void DeliverSetCargo(const CServerSetCargoPacket& packet, IClient* client,
                     IChatClient*)
{
    client->SendServerSetCargo(LOCAL_CLIENT_ID, ToEquipDescVector(packet.Wire));
}

void DeliverRemoteObjectCargoUpdate(const CServerRemoteObjectCargoUpdatePacket& packet,
                                    IClient* client, IChatClient*)
{
    const PayloadServerRemoteObjectCargoUpdate& wire = packet.Wire;
    client->SendServerRemoteObjectCargoUpdate(LOCAL_CLIENT_ID, wire.ObjectID,
                                              ToEquipDescVector(wire.Equipment), wire.Flag);
}

void DeliverSetCollisionGroups(const CServerSetCollisionGroupsPacket& packet,
                               IClient* client, IChatClient*)
{
    client->SendServerSetCollisionGroups(LOCAL_CLIENT_ID, packet.Wire);
}

void DeliverConnectResponse(const CServerConnectResponsePacket& packet,
                            IClient* client, IChatClient*)
{
    const PayloadServerConnectResponse& wire = packet.Wire;
    // The only call without a leading client id.
    client->OnConnect(wire.ClientID);
}

void DeliverCharSelectVerified(const CServerCharSelectVerifiedPacket& packet,
                               IClient* client, IChatClient*)
{
    client->SendServerCharSelectVerified(LOCAL_CLIENT_ID, packet.Wire);
}

void DeliverSystemSwitchIn(const CServerSystemSwitchInPacket& packet,
                           IClient* client, IChatClient*)
{
    client->SendServerSystemSwitchIn(LOCAL_CLIENT_ID, packet.Wire);
}

void DeliverAdjustAttitude(const CServerAdjustAttitudePacket& packet,
                           IClient* client, IChatClient*)
{
    client->SendServerAdjustAttitude(LOCAL_CLIENT_ID, packet.Wire);
}

void DeliverFormationUpdate(const CServerFormationUpdatePacket& packet,
                            IClient* client, IChatClient*)
{
    client->SendServerFormationUpdate(LOCAL_CLIENT_ID, packet.Wire.LeaderID, packet.Wire.Offset);
}

void DeliverSetMusic(const CServerSetMusicPacket& packet, IClient* client,
                     IChatClient*)
{
    const PayloadServerSetMusic& wire = packet.Wire;
    client->SendServerSetMusic(LOCAL_CLIENT_ID, wire.SpaceMusic, wire.DangerMusic, wire.BattleMusic, wire.OverrideMusic,
                               wire.NoLoop != 0, wire.Fade);
}

// Made with _wcsdup; the packet frees it with free. text may be null.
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

void DeliverPlayerList(const CServerPlayerListPacket& packet, IClient* client,
                       IChatClient*)
{
    const PayloadServerPlayerList& wire = packet.Wire;
    if (wire.Kind == PLAYER_LIST_KIND_CLEAR)
    {
        client->SendServerPlayerListClear(LOCAL_CLIENT_ID);
        return;
    }
    if (wire.Kind == PLAYER_LIST_KIND_ENTRY)
    {
        client->SendServerPlayerListAdd(LOCAL_CLIENT_ID, wire.Name, wire.PlayerID, wire.AlreadyPresent != 0);
        return;
    }
    if (wire.Kind == PLAYER_LIST_KIND_DROP)
    {
        client->SendServerPlayerListRemove(LOCAL_CLIENT_ID, wire.PlayerID);
        return;
    }
    // Any other kind is dropped.
}
}  // namespace

void Fill(CServerGFMissionVendorWhyEmptyPacket& packet, unsigned int reason)
{
    packet.Wire.Value = (unsigned char)reason;
}

void Fill(CServerSetEquipmentPacket& packet, const EquipDescVector& equipment)
{
    packet.Wire.AddItems(equipment, true);
}

void Fill(CServerSetCargoPacket& packet, const EquipDescVector& cargo)
{
    packet.Wire.AddItems(cargo, true);
}

// Equipped items are left out.
void Fill(CServerRemoteObjectCargoUpdatePacket& packet, unsigned int objectID,
          const EquipDescVector& cargo, unsigned char flag)
{
    packet.Wire.Flag = flag;
    packet.Wire.ObjectID = objectID;
    packet.Wire.Equipment.AddItems(cargo, false);
}

void Fill(CServerSetCollisionGroupsPacket& packet, const std::list<CollisionGroupDesc>& groups)
{
    packet.Wire = groups;
}

void Fill(CServerConnectResponsePacket& packet)
{
    packet.Wire.ClientID = LOCAL_CLIENT_ID;
}

// Field_0x04 stays 0.
void Fill(CServerCharSelectVerifiedPacket& packet, const ServerCharSelectVerifiedInfo& info)
{
    packet.Wire.VibeHandle = info.VibeHandle;
    packet.Wire.ServerTime = info.ServerTime;
}

void Fill(CServerSystemSwitchInPacket& packet, const PayloadServerSystemSwitchIn& info)
{
    packet.Wire = info;
}

void Fill(CServerAdjustAttitudePacket& packet, const PayloadServerAdjustAttitude& info)
{
    packet.Wire = info;
}

void Fill(CServerFormationUpdatePacket& packet, unsigned int leaderID, const Vector& offset)
{
    packet.Wire.LeaderID = leaderID;
    packet.Wire.Offset = offset;
}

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

// Three senders, told apart by Kind. Each sets only the fields of its kind.
void Fill(CServerPlayerListPacket& packet, PlayerListAdd, const wchar_t* name,
          unsigned int playerID, bool alreadyPresent)
{
    PayloadServerPlayerList& wire = packet.Wire;
    wire.Kind = PLAYER_LIST_KIND_ENTRY;
    wire.Name = RPCDupWide(name);
    wire.PlayerID = playerID;
    wire.AlreadyPresent = (unsigned char)(alreadyPresent ? 1 : 0);
}

void Fill(CServerPlayerListPacket& packet, PlayerListRemove, unsigned int playerID)
{
    packet.Wire.Kind = PLAYER_LIST_KIND_DROP;
    packet.Wire.PlayerID = playerID;
}

void Fill(CServerPlayerListPacket& packet, PlayerListClear)
{
    packet.Wire.Kind = PLAYER_LIST_KIND_CLEAR;
}

// Eight senders share this packet. Each sets the flags of the fields it stores.

// The flag is set for an empty text too.
// Retail: 0x06d98b20
void PayloadServerMiscObjUpdate::SetText(const std::wstring& source)
{
    Flags = (unsigned short)(Flags | MISC_OBJ_UPDATE_FLAG_TEXT);
    Text.assign(source, 0, std::wstring::npos);
}

// Without a call the flag stays clear and the client gets no formation update.
// Retail: 0x06d98cf0
void PayloadServerMiscObjUpdate::AddID(unsigned int value)
{
    Flags = (unsigned short)(Flags | MISC_OBJ_UPDATE_FLAG_IDS);
    IDs.push_back(value);
    // the low byte of the size; the count in the packet
    IDCount = (unsigned char)IDs.size();
}

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateObjectGroup, unsigned int objectID,
          unsigned int groupID)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_OBJECT_ID);
    wire.ObjectID = objectID;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_GROUP_ID);
    wire.GroupID = groupID;
}

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMission, unsigned int missionID,
          unsigned int missionSetBy)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = (unsigned short)(wire.Flags | MISC_OBJ_UPDATE_FLAG_MISSION);
    wire.MissionID = missionID;
    wire.MissionSetBy = missionSetBy;
}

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
    wire.Rank = (unsigned short)rank;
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

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateFormation,
          const std::vector<unsigned int>& memberIDs)
{
    for (unsigned int memberID : memberIDs)
    {
        packet.Wire.AddID(memberID);
    }
}

// Helpers local to this file.
namespace
{
    // One packet can cause several calls.
    void DeliverMiscObjUpdate(const CServerMiscObjUpdatePacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerMiscObjUpdate* wire = &packet.Wire;

        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0)
        {
            client->SendServerMiscObjUpdateAffiliation(LOCAL_CLIENT_ID, wire->ObjectID, wire->Affiliation);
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
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0)
        {
            client->SendServerMiscObjUpdateMission(LOCAL_CLIENT_ID, wire->MissionID, wire->MissionSetBy);
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0)
        {
            client->SendServerMiscObjUpdateMotd(LOCAL_CLIENT_ID, wire->Text);
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0)
        {
            client->SendServerMiscObjUpdateRank(LOCAL_CLIENT_ID, wire->PlayerID, (int)wire->Rank);
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0)
        {
            client->SendServerMiscObjUpdateSystem(LOCAL_CLIENT_ID, wire->PlayerID, wire->SystemID);
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0)
        {
            client->SendServerMiscObjUpdateFormation(LOCAL_CLIENT_ID, wire->IDs);
        }
    }
} // namespace

void Fill(CDAPDamageSpaceObj& packet, unsigned int objectID, const DamageList& damage)
{
    packet.Wire.ObjectID = objectID;
    packet.Wire.Damage = damage;
}

// Helpers local to this file.
namespace
{
    void DeliverDamageObject(const CDAPDamageSpaceObj& packet, IClient* client,
                             IChatClient*)
    {
        const PayloadServerDamageObject* wire = &packet.Wire;
        DamageList local;
        local = wire->Damage;
        client->SendServerDamageObject(LOCAL_CLIENT_ID, wire->ObjectID, local);
    }
} // namespace

// Like DeliverDamageObject, for any client id. A null packet gives false.
bool RPCHandleDamageObject(const CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID)
{
    if (packet == nullptr)
    {
        return false;
    }
    const PayloadServerDamageObject* wire = &packet->Wire;
    DamageList local;
    local = wire->Damage;
    client->SendServerDamageObject(clientID, wire->ObjectID, local);
    return true;
}

void Fill(CServerCreateLootPacket& packet, const ServerCreateLootRequest& info)
{
    PayloadServerCreateLoot* wire = &packet.Wire;
    wire->OwnerID = info.OwnerID;
    wire->Kind = (unsigned char)info.Kind;

    const unsigned int count = info.Count;
    for (unsigned int i = 0; i < count; ++i)
    {
        const ServerLootDesc& in = info.Items[i];
        RPCLootWireRecord out = {};
        out.LootID = in.LootID;
        out.ContentsNickname = in.ContentsNickname;
        out.ContentsHitPts = in.ContentsHitPts;
        // Cut to a word.
        out.Units = (unsigned short)in.Units;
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
    // The orientation arrives with X and Y exchanged.
    void DeliverCreateLoot(const CServerCreateLootPacket& packet, IClient* client,
                           IChatClient*)
    {
        const PayloadServerCreateLoot* wire = &packet.Wire;
        if (wire->Items.empty())
        {
            // Without loot there is no call.
            return;
        }
        const unsigned char count = (unsigned char)wire->Items.size();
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
            // X and Y are exchanged, as in Freelancer 1.1; only single player has the orientation.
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
        info.Count = count;
        client->SendServerCreateLoot(LOCAL_CLIENT_ID, info);
    }

} // namespace

void Fill(CServerCreateCounterPacket& packet, const ServerCreateProjectileInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverCreateCounter(const CServerCreateCounterPacket& packet,
                              IClient* client, IChatClient*)
    {
        client->SendServerCreateCounter(LOCAL_CLIENT_ID, packet.Wire);
    }

} // namespace

void Fill(CServerCreateGuidedPacket& packet, const ServerCreateGuidedInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverCreateGuided(const CServerCreateGuidedPacket& packet, IClient* client,
                             IChatClient*)
    {
        client->SendServerCreateGuided(LOCAL_CLIENT_ID, packet.Wire);
    }

} // namespace

void Fill(CServerRequestSpaceScriptPacket& packet, const ServerRequestSpaceScriptInfo& info)
{
    PayloadServerRequestSpaceScript& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    BitCopy(wire.Position, info.Position);
    // Unknown modes keep the transform too.
    wire.CameraModeWire = (info.CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY)
        ? SPACE_SCRIPT_CAMERA_WIRE_IDENTITY : SPACE_SCRIPT_CAMERA_WIRE_KEEP_TRANSFORM;

    // An empty name is not sent.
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
    void DeliverRequestSpaceScript(const CServerRequestSpaceScriptPacket& packet,
                                   IClient* client, IChatClient*)
    {
        const PayloadServerRequestSpaceScript& wire = packet.Wire;
        ServerRequestSpaceScriptInfo info = {};
        info.ObjectID = wire.ObjectID;
        BitCopy(info.Position, wire.Position);
        info.CameraMode = (wire.CameraModeWire == SPACE_SCRIPT_CAMERA_WIRE_IDENTITY)
            ? REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY : REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
        // The name has no length test here; the sender took it from the same array.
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
    }

} // namespace

void Fill(CServerSetDirectivePacket& packet, const PayloadServerSetDirective& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverSetDirective(const CServerSetDirectivePacket& packet, IClient* client,
                             IChatClient*)
    {
        client->SendServerSetDirective(LOCAL_CLIENT_ID, packet.Wire);
    }

} // namespace

// Rank is not sent.

// Constants local to this file.
namespace
{
    // The block for the name is twice as large as needed.
    constexpr int REPUTATION_NAME_BYTES_PER_CHARACTER = 4;
    constexpr int TEXT_ID_SIZE_SHIFT = 2;
} // namespace

void Fill(CServerSetReputationPacket& packet, const ServerSetReputationInfo& info)
{
    PayloadServerSetReputation* wire = &packet.Wire;
    wire->VibeHandle = (unsigned int)info.VibeHandle;
    wire->Affiliation = info.Affiliation;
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
    // The number of relations is cut to a byte.
    void DeliverSetReputation(const CServerSetReputationPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerSetReputation& wire = packet.Wire;

        // Rank stays 0.
        ServerSetReputationInfo info = {};
        info.VibeHandle = (int)wire.VibeHandle;
        info.Attitude = wire.Attitude;
        info.Affiliation = wire.Affiliation;

        RPCUnflattenFmtStr(info.NameA, wire.NameABuffer, wire.NameASize);
        RPCUnflattenFmtStr(info.NameB, wire.NameBBuffer, wire.NameBSize);

        // A longer name is cut.
        if (wire.DisplayName != nullptr)
        {
            const unsigned int nameLength = sizeof(info.DisplayName) / sizeof(info.DisplayName[0]);
            wcsncpy(info.DisplayName, wire.DisplayName, nameLength - 1);
            info.DisplayName[nameLength - 1] = L'\0';
        }

        std::vector< ::Reputation::Relation> items(wire.Relations);
        info.RelationCount = (unsigned char)items.size();
        info.Relations = items.empty() ? nullptr : items.data();

        client->SendServerSetReputation(LOCAL_CLIENT_ID, info);
    }

} // namespace

// The number of relations is cut to a byte on delivery.
void Fill(CServerSetGroupFeelingsPacket& packet, const ServerSetGroupFeelingsInfo& info)
{
    PayloadServerSetGroupFeelings* wire = &packet.Wire;

    // An empty name is sent as its terminator.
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
    void DeliverSetGroupFeelings(const CServerSetGroupFeelingsPacket& packet,
                                 IClient* client, IChatClient*)
    {
        const PayloadServerSetGroupFeelings& wire = packet.Wire;

        ServerSetGroupFeelingsInfo info = {};

        // A longer name is cut.
        if (wire.Name != nullptr)
        {
            const unsigned int count = wire.NameSize < sizeof(info.Name) ? wire.NameSize : sizeof(info.Name);
            strncpy(info.Name, wire.Name, count);
            info.Name[sizeof(info.Name) - 1] = '\0';
        }

        std::vector< ::Reputation::Relation> items(wire.Relations);
        info.RelationCount = (unsigned char)items.size();
        info.Relations = items.empty() ? nullptr : items.data();

        client->SendServerSetGroupFeelings(LOCAL_CLIENT_ID, info);
    }

} // namespace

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
    // The type of the objective is not sent; the client gets 0.
    void DeliverReplaceMissionObjective(const CServerReplaceMissionObjectivePacket& packet,
                                        IClient* client, IChatClient*)
    {
        const PayloadServerReplaceMissionObjective& wire = packet.Wire;

        ServerReplaceMissionObjectiveInfo info = {};
        info.MissionID = wire.MissionID;
        info.ObjectiveIndex = (unsigned char)wire.ObjectiveIndex;
        RPCUnflattenFmtStr(info.Text, wire.TextBuffer, wire.TextSize);

        client->SendServerReplaceMissionObjective(LOCAL_CLIENT_ID, info);
    }

} // namespace

void Fill(CServerSetMissionMessagePacket& packet, const SetMissionMessageInfo& message)
{
    PayloadServerSetMissionMessage* wire = &packet.Wire;
    wire->TextBuffer = RPCFlattenFmtStr(message.Text, wire->TextSize);
    wire->Type = message.Type;
}

// Helpers local to this file.
namespace
{
    void DeliverSetMissionMessage(const CServerSetMissionMessagePacket& packet,
                                  IClient* client, IChatClient*)
    {
        const PayloadServerSetMissionMessage& wire = packet.Wire;

        ServerSetMissionMessageInfo info;
        info.Type = wire.Type;
        RPCUnflattenFmtStr(info.Text, wire.TextBuffer, wire.TextSize);

        client->SendServerSetMissionMessage(LOCAL_CLIENT_ID, info);
    }

} // namespace

void Fill(CServerSetMissionObjectivesPacket& packet, const ServerSetMissionObjectivesInfo& info)
{
    PayloadServerSetMissionObjectives* wire =
        &packet.Wire;
    wire->MissionID = info.MissionID;
    wire->MissionType = info.MissionType;
    wire->TextABuffer = RPCFlattenFmtStr(info.Title, wire->TextASize);
    wire->TextBBuffer = RPCFlattenFmtStr(info.Description, wire->TextBSize);
    // Reserved first, so that every text block belongs to a record as soon as it is made.
    const unsigned int count = info.Count;
    wire->Objectives.reserve(count);
    for (unsigned int i = 0; i < count; ++i)
    {
        wire->Objectives.push_back(RPCMissionObjectiveRecord());
        RPCMissionObjectiveRecord& record = wire->Objectives.back();
        record.State = (unsigned char)info.Entries[i].State;
        record.TextBuffer = RPCFlattenFmtStr(info.Entries[i].Text, record.TextSize);
    }
}

// Helpers local to this file.
namespace
{
    void DeliverSetMissionObjectives(const CServerSetMissionObjectivesPacket& packet,
                                     IClient* client, IChatClient*)
    {
        const PayloadServerSetMissionObjectives* wire =
            &packet.Wire;

        ServerSetMissionObjectivesInfo info = {};
        info.MissionID = wire->MissionID;
        const unsigned int count = (unsigned int)wire->Objectives.size();
        info.Count = count;
        info.MissionType = (unsigned char)wire->MissionType;

        RPCUnflattenFmtStr(info.Title, wire->TextABuffer, wire->TextASize);
        RPCUnflattenFmtStr(info.Description, wire->TextBBuffer, wire->TextBSize);

        std::vector<ServerMissionObjectiveEntry> entries(count);
        for (unsigned int i = 0; i < count; ++i)
        {
            const RPCMissionObjectiveRecord& record = wire->Objectives[i];
            entries[i].State = record.State;
            RPCUnflattenFmtStr(entries[i].Text, record.TextBuffer, record.TextSize);
        }
        info.Entries = entries.empty() ? nullptr : entries.data();

        client->SendServerSetMissionObjectives(LOCAL_CLIENT_ID, info);
    }
} // namespace

// The hint that the receiver builds.
struct CRPCLocalCostumeHint final : public CCostumeHint
{
};

// Copies the serialized hint, then lets the hint free its buffer.
void Fill(CServerLoadHintPacket& packet, CBaseHint* hint)
{
    PayloadServerLoadHint* wire = &packet.Wire;

    unsigned char* serialized = nullptr;
    const unsigned int size = hint->Serialize(&serialized);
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

// Only a costume hint is rebuilt. For any other kind the client gets null.
void DeliverLoadHint(const CServerLoadHintPacket& packet, IClient* client,
                     IChatClient*)
{
    const PayloadServerLoadHint& wire = packet.Wire;

    CCostumeHint* hint = nullptr;
    if (wire.Kind == LOAD_HINT_KIND_COSTUME)
    {
        hint = new CRPCLocalCostumeHint;
        hint->UnSerialize(static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    client->SendServerLoadHint(LOCAL_CLIENT_ID, hint);

    delete hint;
}

} // namespace

void Fill(CServerObjectCargoUpdatePacket& packet, unsigned int objectID, const EquipDesc& item)
{
    PayloadServerObjectCargoUpdate* wire = &packet.Wire;
    wire->ObjectID = objectID;
    wire->EquipID = item.ID;
    wire->ArchID = item.ArchID;
    wire->Count = (unsigned short)item.Count;  // cut to a word
    wire->Status = item.Health;
    // Copied as it is; the receiver makes it 0 or 1.
    BitCopy(wire->Mission, item.Mission);
}

// Helpers local to this file.
namespace
{

// The hardpoint and the mounted state are not sent: the item arrives internal and not equipped.
void DeliverObjectCargoUpdate(const CServerObjectCargoUpdatePacket& packet,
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
    desc.Mission = (wire.Mission != 0);

    client->SendServerObjectCargoUpdate(LOCAL_CLIENT_ID, wire.ObjectID, desc);
}

} // namespace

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
    // At most eight accessories fit; a pub::SpaceObj::SendComm of another module can ask for
    // more.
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
    if (wire.TextIDs != nullptr)
    {
        ::operator delete(wire.TextIDs);
    }
    // A negative count gets no block; the receiver reads none.
    wire.TextIDs = nullptr;
    if (textCount >= 0)
    {
        wire.TextIDs =
            static_cast<unsigned int*>(::operator new((unsigned int)textCount << TEXT_ID_SIZE_SHIFT));
    }
    // The low byte. The receiver takes it as signed, so 128 texts or more arrive as a negative
    // count.
    wire.TextCount = (unsigned char)textCount;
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

void DeliverSendComm(const CServerSendCommPacket& packet, IClient* client,
                     IChatClient*)
{
    const PayloadServerSendComm& wire = packet.Wire;
    const int bufferCount = (int)(signed char)wire.TextCount;
    client->SendServerSendComm(LOCAL_CLIENT_ID,
                               wire.SenderID, wire.ReceiverID, wire.VoiceID,
                               wire.CommCostume,
                               wire.CaptionIDs,
                               wire.TextIDs,
                               bufferCount,
                               wire.PermutationIDs,
                               wire.Duration,
                               // ReceiverIsOwnShip is not passed on.
                               false);
}

} // namespace

// Names and reputation are sent only in multiplayer.
void Fill(CServerCreateSolarPacket& packet, const CSolarCreateInfo& info)
{
    PayloadServerCreateSolar* wire =
        &packet.Wire;
    RPCCreateObjectHeaderWrite(wire->Header, info);
    wire->Destructible = info.Destructible;
    wire->MarkedBy = info.MarkedBy;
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
    // The display name is not sent, unlike in CREATESHIP.
    wire->NameABuffer = RPCFlattenFmtStr(nameA, wire->NameASize);
    wire->NameBBuffer = RPCFlattenFmtStr(nameB, wire->NameBSize);
}

// Helpers local to this file.
namespace
{

void DeliverCreateSolar(const CServerCreateSolarPacket& packet, IClient* client,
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
}

} // namespace

// Names and reputation are sent only in multiplayer.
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
    wire->GroupNameID = (unsigned short)info.GroupNameID;
    wire->ReputationRank = (unsigned char)info.ReputationRank;
    wire->GroupID = (unsigned short)info.GroupID;
    wire->MarkedBy = info.MarkedBy;
    if (SinglePlayer())
    {
        return;
    }
    FmtStr nameA;
    FmtStr nameB;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(wire->Header.VibeGroupID, nameA, nameB, displayName);
    // A display name takes the place of the two FmtStrs.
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

// In multiplayer the reputation is set before the client gets the ship.
void DeliverCreateShip(const CServerCreateShipPacket& packet, IClient* client,
                       IChatClient*)
{
    const PayloadServerCreateShip* wire =
        &packet.Wire;
    CShipCreateInfo info;
    RPCCreateObjectHeaderRead(info, wire->Header);
    info.UsingTradelane = wire->UsingTradelane != 0;
    info.OwnerPlayer = wire->OwnerPlayer;
    info.GroupID = (unsigned int)wire->GroupID;
    info.GroupNameID = (unsigned int)wire->GroupNameID;
    info.ReputationRank = (unsigned int)wire->ReputationRank;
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
        Reputation::Vibe::SetName(wire->Header.VibeGroupID, nameA, nameB,
                                  wire->DisplayName);
        Reputation::Vibe::SetAffiliation(wire->Header.VibeGroupID,
                                         wire->Affiliation, false);
        Reputation::Vibe::SetAttitudeTowardsPlayer(wire->Header.VibeGroupID,
                                                   wire->Attitude);
    }
    client->SendServerCreateShip(LOCAL_CLIENT_ID, info);
}

} // namespace

void Fill(CDAPCharacterInfo& packet, const CharacterSet& characters)
{
    PayloadServerCharacterInfo* wire =
        &packet.Wire;
    // A null entry sends the entry before it again; null entries at the start are left out.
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

// The packet must not be null, unlike in RPCHandleDamageObject.
bool RPCHandleCharacterInfo(const CDAPCharacterInfo* packet, IClient* client, unsigned int clientID)
{
    const PayloadServerCharacterInfo* wire = &packet->Wire;
    // set owns the records and deletes them after the call.
    CharacterSet set;
    for (const RPCCharacterInfoWireRecord& source : wire->Records)
    {
        CharacterSet::CharacterInfo* record = new CharacterSet::CharacterInfo();
        RPCCharacterInfoRecordFromWire(*record, source);
        set.Characters.Append(record);
    }
    set.SaveFailureCount = wire->SaveFailureCount;
    client->SendServerCharacterInfo(clientID, set);
    return true;
}

// Helpers local to this file.
namespace
{
    void DeliverCharacterInfo(const CDAPCharacterInfo& packet,
                              IClient* client, IChatClient*)
    {
        RPCHandleCharacterInfo(&packet, client, LOCAL_CLIENT_ID);
    }
} // namespace

// In the order of the opcodes.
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
