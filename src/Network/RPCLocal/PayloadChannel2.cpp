// The channel 2 packets (server to client): the Fill function of each (PayloadChannel2Internal.h)
// stores the arguments of the local client proxy's sender, the Deliver function calls the real
// IClient in freelancer.exe. The table at the end lists them.
//
// Retail: rpclocal.dll, the channel-2 cases of IServerImpl::HandlePacket.

#include "PayloadChannel2Internal.h"
#include "PacketDeliveryInternal.h"
#include "PacketClassesInternal.h"
#include "ContainersInternal.h"
#include "RPC/IClient.h"
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "RPC/IClientArgs.h"

#include <cstring>
#include <cwchar>
#include <iterator>
#include <utility>

// Every client id passed to the client is LOCAL_CLIENT_ID. A value that the packet carries wider
// or narrower than the argument is cut or widened without a test.

// Helpers local to this file.
namespace
{
    // The packets with two ids; the first one is a base or a room.
    template<typename PacketType, auto Method, typename FirstType, typename SecondType = unsigned int>
    void DeliverPair(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, (FirstType)packet.Wire.First, (SecondType)packet.Wire.Second);
    }

    void DeliverScanNotify(const CServerScanNotifyPacket& packet, IClient* client, IChatClient*)
    {
        client->SendServerScanNotify(LOCAL_CLIENT_ID, (WorldObjectID)packet.Wire.First, (TradeGoodID)packet.Wire.Second);
    }

    // The packets with one byte block.
    template<typename PacketType, auto Method>
    void DeliverBytes(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, packet.Wire.data(), (unsigned int)packet.Wire.size());
    }

    void DeliverRequestCreateShipResp(const CServerRequestCreateShipRespPacket& packet,
                                      IClient* client, IChatClient*)
    {
        const PayloadServerRequestCreateShipResp& wire = packet.Wire;
        client->SendServerRequestCreateShipResp(LOCAL_CLIENT_ID, wire.Success != 0, wire.ShipID);
    }

    void DeliverSetAddItem(const CServerSetAddItemPacket& packet, IClient* client,
                           IChatClient*)
    {
        EquipDesc item;
        RPCApplyEquipWireRecord(packet.Wire.Item, item, true);
        client->SendServerSetAddItem(LOCAL_CLIENT_ID, packet.Wire.AddResult, item);
    }

    void DeliverSetRemoveItem(const CServerSetRemoveItemPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerSetRemoveItem& wire = packet.Wire;
        client->SendServerSetRemoveItem(LOCAL_CLIENT_ID, wire.RemoveResult, wire.ItemID, wire.Count);
    }

    // Response and Extra keep their sign.
    void DeliverRequestReturned(const CServerRequestReturnedPacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadServerRequestReturned& wire = packet.Wire;
        client->SendServerRequestReturned(LOCAL_CLIENT_ID, wire.ShipID, wire.RequestType, wire.Response,
                                          wire.Extra);
    }

    void DeliverMarkObj(const CServerMarkObjPacket& packet, IClient* client,
                        IChatClient*)
    {
        client->SendServerMarkObj(LOCAL_CLIENT_ID, packet.Wire.ObjectID, packet.Wire.MarkType);
    }

    void DeliverSetGuidedTarget(const CServerSetGuidedTargetPacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadServerSetGuidedTarget& wire = packet.Wire;
        client->SendServerSetGuidedTarget(LOCAL_CLIENT_ID, wire.GuidedID, wire.TargetID, wire.TargetSubObjID);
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

    // The only call without a leading client id.
    void DeliverConnectResponse(const CServerConnectResponsePacket& packet,
                                IClient* client, IChatClient*)
    {
        client->OnConnect((GameClientID)packet.Wire);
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
        client->SendServerSetMusic(LOCAL_CLIENT_ID, wire.SpaceMusic, wire.DangerMusic, wire.BattleMusic,
                                   wire.OverrideMusic, wire.PlayOnce, wire.Fade);
    }

    // Any other kind is dropped.
    void DeliverPlayerList(const CServerPlayerListPacket& packet, IClient* client,
                           IChatClient*)
    {
        const PayloadServerPlayerList& wire = packet.Wire;
        switch (wire.Kind)
        {
        case PLAYER_LIST_KIND_CLEAR:
            client->SendServerPlayerListClear(LOCAL_CLIENT_ID);
            break;
        case PLAYER_LIST_KIND_ENTRY:
            client->SendServerPlayerListAdd(LOCAL_CLIENT_ID, wire.Name.c_str(), wire.PlayerID, wire.AlreadyPresent);
            break;
        case PLAYER_LIST_KIND_DROP:
            client->SendServerPlayerListRemove(LOCAL_CLIENT_ID, wire.PlayerID);
            break;
        }
    }

    // One packet can cause several calls.
    void DeliverMiscObjUpdate(const CServerMiscObjUpdatePacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerMiscObjUpdate& wire = packet.Wire;

        if ((wire.Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0)
        {
            client->SendServerMiscObjUpdateAffiliation(LOCAL_CLIENT_ID, wire.ObjectID, wire.Affiliation);
        }
        if ((wire.Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0)
        {
            if ((wire.Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0)
            {
                client->SendServerMiscObjUpdatePlayerGroup(LOCAL_CLIENT_ID, wire.PlayerID, wire.GroupID);
            }
            else
            {
                client->SendServerMiscObjUpdateObjectGroup(LOCAL_CLIENT_ID, wire.ObjectID, wire.GroupID);
            }
        }
        if ((wire.Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0)
        {
            client->SendServerMiscObjUpdateMission(LOCAL_CLIENT_ID, wire.MissionID, wire.MissionSetBy);
        }
        if ((wire.Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0)
        {
            client->SendServerMiscObjUpdateMotd(LOCAL_CLIENT_ID, wire.Text);
        }
        if ((wire.Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0)
        {
            client->SendServerMiscObjUpdateRank(LOCAL_CLIENT_ID, wire.PlayerID, (int)wire.Rank);
        }
        if ((wire.Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0)
        {
            client->SendServerMiscObjUpdateSystem(LOCAL_CLIENT_ID, wire.PlayerID, wire.SystemID);
        }
        if ((wire.Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0)
        {
            client->SendServerMiscObjUpdateFormation(LOCAL_CLIENT_ID, wire.IDs);
        }
    }

    // Retail: 0x06d84c60
    void DeliverDamageObject(const CDAPDamageSpaceObj& packet, IClient* client,
                             IChatClient*)
    {
        client->SendServerDamageObject(LOCAL_CLIENT_ID, packet.Wire.ObjectID, packet.Wire.Damage);
    }

    // Without loot there is no call.
    void DeliverCreateLoot(const CServerCreateLootPacket& packet, IClient* client,
                           IChatClient*)
    {
        const PayloadServerCreateLoot& wire = packet.Wire;
        if (wire.Items.empty())
        {
            return;
        }
        std::vector<ServerLootDesc> items(wire.Items);
        for (ServerLootDesc& item : items)
        {
            // X and Y are exchanged, as in Freelancer 1.1; only single player has the orientation.
            std::swap(item.Orientation.x, item.Orientation.y);
        }

        ServerCreateLootRequest info = {};
        info.OwnerID = wire.OwnerID;
        info.Kind = wire.Kind;
        info.Items = items.data();
        info.Count = (unsigned char)items.size();
        client->SendServerCreateLoot(LOCAL_CLIENT_ID, info);
    }

    void DeliverSetReputation(const CServerSetReputationPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadServerSetReputation& wire = packet.Wire;

        // Rank stays 0.
        ServerSetReputationInfo info = {};
        RPCUnflattenFmtStr(info.NameA, wire.NameA);
        RPCUnflattenFmtStr(info.NameB, wire.NameB);
        // A longer name is cut; the rest of info.DisplayName is zero.
        wcsncpy(info.DisplayName, wire.DisplayName.c_str(), std::size(info.DisplayName) - 1);
        info.VibeHandle = wire.VibeHandle;
        info.Attitude = wire.Attitude;
        info.Affiliation = wire.Affiliation;

        std::vector< ::Reputation::Relation> relations(wire.Relations);
        info.Relations = relations.data();
        info.RelationCount = (unsigned char)relations.size();

        client->SendServerSetReputation(LOCAL_CLIENT_ID, info);
    }

    void DeliverSetGroupFeelings(const CServerSetGroupFeelingsPacket& packet,
                                 IClient* client, IChatClient*)
    {
        ServerSetGroupFeelingsInfo info = {};
        // A longer name is cut; the rest of info.Name is zero.
        strncpy(info.Name, packet.Wire.Name.c_str(), std::size(info.Name) - 1);

        std::vector< ::Reputation::Relation> relations(packet.Wire.Relations);
        info.Relations = relations.data();
        info.RelationCount = (unsigned char)relations.size();

        client->SendServerSetGroupFeelings(LOCAL_CLIENT_ID, info);
    }

    // The type of the objective is not sent; the client gets 0.
    void DeliverReplaceMissionObjective(const CServerReplaceMissionObjectivePacket& packet,
                                        IClient* client, IChatClient*)
    {
        ServerReplaceMissionObjectiveInfo info = {};
        info.MissionID = packet.Wire.MissionID;
        info.ObjectiveIndex = packet.Wire.ObjectiveIndex;
        RPCUnflattenFmtStr(info.Text, packet.Wire.Text);

        client->SendServerReplaceMissionObjective(LOCAL_CLIENT_ID, info);
    }

    void DeliverSetMissionMessage(const CServerSetMissionMessagePacket& packet,
                                  IClient* client, IChatClient*)
    {
        ServerSetMissionMessageInfo info;
        info.Type = packet.Wire.Type;
        RPCUnflattenFmtStr(info.Text, packet.Wire.Text);

        client->SendServerSetMissionMessage(LOCAL_CLIENT_ID, info);
    }

    void DeliverSetMissionObjectives(const CServerSetMissionObjectivesPacket& packet,
                                     IClient* client, IChatClient*)
    {
        const PayloadServerSetMissionObjectives& wire = packet.Wire;

        std::vector<ServerMissionObjectiveEntry> entries(wire.Objectives.size());
        for (unsigned int i = 0; i < entries.size(); ++i)
        {
            entries[i].State = wire.Objectives[i].State;
            RPCUnflattenFmtStr(entries[i].Text, wire.Objectives[i].Text);
        }

        ServerSetMissionObjectivesInfo info = {};
        info.MissionID = wire.MissionID;
        info.MissionType = wire.MissionType;
        RPCUnflattenFmtStr(info.Title, wire.Title);
        RPCUnflattenFmtStr(info.Description, wire.Description);
        info.Entries = entries.data();
        info.Count = (unsigned int)entries.size();

        client->SendServerSetMissionObjectives(LOCAL_CLIENT_ID, info);
    }

    // The hint that the receiver builds.
    struct CRPCLocalCostumeHint final : public CCostumeHint
    {
    };

    // Only a costume hint is rebuilt. For any other kind the client gets null.
    void DeliverLoadHint(const CServerLoadHintPacket& packet, IClient* client,
                         IChatClient*)
    {
        const PayloadServerLoadHint& wire = packet.Wire;

        if (wire.Kind != LOAD_HINT_KIND_COSTUME)
        {
            client->SendServerLoadHint(LOCAL_CLIENT_ID, nullptr);
            return;
        }

        CRPCLocalCostumeHint hint;
        // UnSerialize takes a pointer that is not const, but only reads.
        hint.UnSerialize(const_cast<unsigned char*>(wire.Data.data()), (unsigned int)wire.Data.size());
        client->SendServerLoadHint(LOCAL_CLIENT_ID, &hint);
    }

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
        desc.Mission = wire.Mission;

        client->SendServerObjectCargoUpdate(LOCAL_CLIENT_ID, wire.ObjectID, desc);
    }

    void DeliverSendComm(const CServerSendCommPacket& packet, IClient* client,
                         IChatClient*)
    {
        const PayloadServerSendComm& wire = packet.Wire;
        // receiverIsOwnShip is not sent; the client gets false.
        client->SendServerSendComm(LOCAL_CLIENT_ID, wire.SenderID, wire.ReceiverID, wire.VoiceID,
                                   wire.CommCostume, wire.CaptionIDs, wire.TextIDs.data(),
                                   (signed char)wire.TextCount, wire.PermutationIDs, wire.Duration, false);
    }

    void DeliverCreateSolar(const CServerCreateSolarPacket& packet, IClient* client,
                            IChatClient*)
    {
        const PayloadServerCreateSolar& wire = packet.Wire;
        CSolarCreateInfo info;
        RPCCreateObjectHeaderRead(info, wire.Header);
        info.Destructible = wire.Destructible != 0;
        info.MarkedBy = wire.MarkedBy != 0;
        if (!SinglePlayer())
        {
            FmtStr nameA;
            FmtStr nameB;
            RPCUnflattenFmtStr(nameA, wire.NameA);
            RPCUnflattenFmtStr(nameB, wire.NameB);
            Reputation::Vibe::EnsureExists(wire.Header.VibeHandle);
            Reputation::Vibe::SetName(wire.Header.VibeHandle, nameA, nameB, nullptr);
            Reputation::Vibe::SetAffiliation(wire.Header.VibeHandle, wire.Affiliation, false);
            Reputation::Vibe::SetAttitudeTowardsPlayer(wire.Header.VibeHandle, wire.Attitude);
        }
        client->SendServerCreateSolar(LOCAL_CLIENT_ID, info);
    }

    // In multiplayer the reputation is set before the client gets the ship.
    void DeliverCreateShip(const CServerCreateShipPacket& packet, IClient* client,
                           IChatClient*)
    {
        const PayloadServerCreateShip& wire = packet.Wire;
        CShipCreateInfo info;
        RPCCreateObjectHeaderRead(info, wire.Header);
        info.UsingTradelane = wire.UsingTradelane != 0;
        info.OwnerPlayer = wire.OwnerPlayer;
        info.GroupID = (PlayerGroupID)wire.GroupID;
        info.GroupNameID = (unsigned int)wire.GroupNameID;
        info.ReputationRank = (unsigned int)wire.ReputationRank;
        info.Throttle = wire.Throttle;
        info.AngularVelocity = wire.AngularVelocity;
        info.Velocity = wire.Velocity;
        info.MarkedBy = wire.MarkedBy != 0;
        if (!SinglePlayer())
        {
            FmtStr nameA;
            FmtStr nameB;
            RPCUnflattenFmtStr(nameA, wire.NameA);
            RPCUnflattenFmtStr(nameB, wire.NameB);
            Reputation::Vibe::EnsureExists(wire.Header.VibeHandle);
            Reputation::Vibe::SetName(wire.Header.VibeHandle, nameA, nameB,
                                      wire.DisplayName.empty() ? nullptr : wire.DisplayName.c_str());
            Reputation::Vibe::SetAffiliation(wire.Header.VibeHandle, wire.Affiliation, false);
            Reputation::Vibe::SetAttitudeTowardsPlayer(wire.Header.VibeHandle, wire.Attitude);
        }
        client->SendServerCreateShip(LOCAL_CLIENT_ID, info);
    }

    // Retail: 0x06d84490
    void DeliverCharacterInfo(const CDAPCharacterInfo& packet, IClient* client, IChatClient*)
    {
        const PayloadServerCharacterInfo& wire = packet.Wire;
        // set owns the records and deletes them after the call.
        CharacterSet set;
        for (const RPCCharacterInfoWireRecord& source : wire.Records)
        {
            CharacterSet::CharacterInfo* record = new CharacterSet::CharacterInfo();
            RPCCharacterInfoRecordFromWire(*record, source);
            set.Characters.Append(record);
        }
        set.SaveFailureCount = wire.SaveFailureCount;
        client->SendServerCharacterInfo(LOCAL_CLIENT_ID, set);
    }
} // namespace

void Fill(CServerRequestCreateShipRespPacket& packet, bool success, WorldObjectID shipID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.Success = (unsigned char)(success ? 1 : 0);
}

// A mounted item with an empty hardpoint name arrives as internal equipment.
void Fill(CServerSetAddItemPacket& packet, int addResult, const EquipDesc& item)
{
    EquipDesc sent = item;
    if (sent.Hardpoint.Value[0] == '\0')
    {
        sent.MakeInternal();
    }
    packet.Wire.AddResult = addResult;
    packet.Wire.Item = RPCMakeEquipWireRecord(sent, HardpointRule::SKIP_INTERNAL, true);
}

void Fill(CServerSetRemoveItemPacket& packet, int removeResult, unsigned short itemID, int count)
{
    packet.Wire = {removeResult, itemID, count};
}

// The last three values are cut to a byte.
void Fill(CServerRequestReturnedPacket& packet, WorldObjectID shipID, int requestType, int response,
          int extra)
{
    PayloadServerRequestReturned& wire = packet.Wire;
    wire.ShipID = shipID;
    wire.RequestType = (unsigned char)requestType;
    wire.Response = (signed char)response;
    wire.Extra = (signed char)extra;
}

void Fill(CServerMarkObjPacket& packet, WorldObjectID objectID, MarkObjMode markType)
{
    packet.Wire = {objectID, markType};
}

void Fill(CServerSetGuidedTargetPacket& packet, WorldObjectID guidedID, WorldObjectID targetID,
          unsigned short targetSubObjID)
{
    packet.Wire = {guidedID, targetID, targetSubObjID};
}

// The client gets only the low byte.
void Fill(CServerGFMissionVendorWhyEmptyPacket& packet, unsigned int reason)
{
    packet.Wire = (unsigned char)reason;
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
void Fill(CServerRemoteObjectCargoUpdatePacket& packet, WorldObjectID objectID,
          const EquipDescVector& cargo, unsigned char flag)
{
    packet.Wire.Flag = flag;
    packet.Wire.ObjectID = objectID;
    packet.Wire.Equipment.AddItems(cargo, false);
}

void Fill(CServerFormationUpdatePacket& packet, WorldObjectID leaderID, const Vector& offset)
{
    packet.Wire = {leaderID, offset};
}

void Fill(CServerSetMusicPacket& packet, unsigned int spaceMusic, unsigned int dangerMusic,
          unsigned int battleMusic, unsigned int overrideMusic, bool playOnce, float fade)
{
    packet.Wire = {spaceMusic, dangerMusic, battleMusic, overrideMusic, playOnce, fade};
}

// Three senders, told apart by Kind. Each sets only the fields of its kind.
void Fill(CServerPlayerListPacket& packet, PlayerListAdd, const wchar_t* name,
          GameClientID playerID, bool alreadyPresent)
{
    PayloadServerPlayerList& wire = packet.Wire;
    wire.Kind = PLAYER_LIST_KIND_ENTRY;
    wire.Name = name;
    wire.PlayerID = playerID;
    wire.AlreadyPresent = alreadyPresent;
}

void Fill(CServerPlayerListPacket& packet, PlayerListRemove, GameClientID playerID)
{
    packet.Wire.Kind = PLAYER_LIST_KIND_DROP;
    packet.Wire.PlayerID = playerID;
}

void Fill(CServerPlayerListPacket& packet, PlayerListClear)
{
    packet.Wire.Kind = PLAYER_LIST_KIND_CLEAR;
}

// Eight senders share this packet. Each sets the flags of the fields it stores.

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateObjectGroup, WorldObjectID objectID,
          PlayerGroupID groupID)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = MISC_OBJ_UPDATE_FLAG_OBJECT_ID | MISC_OBJ_UPDATE_FLAG_GROUP_ID;
    wire.ObjectID = objectID;
    wire.GroupID = groupID;
}

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMission, ContentControllerID missionID,
          GameClientID missionSetBy)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = MISC_OBJ_UPDATE_FLAG_MISSION;
    wire.MissionID = missionID;
    wire.MissionSetBy = missionSetBy;
}

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMotd, const std::wstring& motd)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = MISC_OBJ_UPDATE_FLAG_TEXT;
    wire.Text = motd;
}

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateAffiliation, WorldObjectID objectID,
          ReputationGroupID affiliation)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = MISC_OBJ_UPDATE_FLAG_OBJECT_ID | MISC_OBJ_UPDATE_FLAG_AFFILIATION;
    wire.ObjectID = objectID;
    wire.Affiliation = affiliation;
}

// The rank is cut to a word.
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateRank, GameClientID playerID, int rank)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = MISC_OBJ_UPDATE_FLAG_PLAYER_ID | MISC_OBJ_UPDATE_FLAG_RANK;
    wire.PlayerID = playerID;
    wire.Rank = (unsigned short)rank;
}

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdatePlayerGroup, GameClientID playerID,
          PlayerGroupID groupID)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = MISC_OBJ_UPDATE_FLAG_PLAYER_ID | MISC_OBJ_UPDATE_FLAG_GROUP_ID;
    wire.PlayerID = playerID;
    wire.GroupID = groupID;
}

void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateSystem, GameClientID playerID,
          StarSystemID systemID)
{
    PayloadServerMiscObjUpdate& wire = packet.Wire;
    wire.Flags = MISC_OBJ_UPDATE_FLAG_PLAYER_ID | MISC_OBJ_UPDATE_FLAG_SYSTEM_ID;
    wire.PlayerID = playerID;
    wire.SystemID = systemID;
}

// Without a member the flag stays clear and the client gets no formation update.
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateFormation,
          const std::vector<WorldObjectID>& memberIDs)
{
    if (!memberIDs.empty())
    {
        packet.Wire.Flags = MISC_OBJ_UPDATE_FLAG_IDS;
        packet.Wire.IDs = memberIDs;
    }
}

void Fill(CDAPDamageSpaceObj& packet, WorldObjectID objectID, const DamageList& damage)
{
    packet.Wire.ObjectID = objectID;
    packet.Wire.Damage = damage;
}

void Fill(CServerCreateLootPacket& packet, const ServerCreateLootRequest& info)
{
    PayloadServerCreateLoot& wire = packet.Wire;
    wire.OwnerID = info.OwnerID;
    wire.Kind = info.Kind;
    wire.Items.assign(info.Items, info.Items + info.Count);
    for (ServerLootDesc& item : wire.Items)
    {
        // The client gets only the low word.
        item.Units = (unsigned short)item.Units;
    }
}

// A mode that the client does not know arrives as REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM.
void Fill(CServerRequestSpaceScriptPacket& packet, const ServerRequestSpaceScriptInfo& info)
{
    packet.Wire = info;
    if (info.CameraMode != REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY)
    {
        packet.Wire.CameraMode = REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
    }
}

void Fill(CServerSetReputationPacket& packet, const ServerSetReputationInfo& info)
{
    PayloadServerSetReputation& wire = packet.Wire;
    wire.NameA = RPCFlattenFmtStr(info.NameA);
    wire.NameB = RPCFlattenFmtStr(info.NameB);
    wire.DisplayName = info.DisplayName;
    wire.VibeHandle = info.VibeHandle;
    wire.Attitude = info.Attitude;
    wire.Affiliation = info.Affiliation;
    wire.Relations.assign(info.Relations, info.Relations + info.RelationCount);
}

void Fill(CServerSetGroupFeelingsPacket& packet, const ServerSetGroupFeelingsInfo& info)
{
    packet.Wire.Name = info.Name;
    packet.Wire.Relations.assign(info.Relations, info.Relations + info.RelationCount);
}

void Fill(CServerReplaceMissionObjectivePacket& packet,
          const ServerReplaceMissionObjectiveInfo& info)
{
    packet.Wire.MissionID = info.MissionID;
    packet.Wire.ObjectiveIndex = info.ObjectiveIndex;
    packet.Wire.Text = RPCFlattenFmtStr(info.Text);
}

void Fill(CServerSetMissionMessagePacket& packet, const SetMissionMessageInfo& message)
{
    packet.Wire.Text = RPCFlattenFmtStr(message.Text);
    packet.Wire.Type = message.Type;
}

void Fill(CServerSetMissionObjectivesPacket& packet, const ServerSetMissionObjectivesInfo& info)
{
    PayloadServerSetMissionObjectives& wire = packet.Wire;
    wire.MissionID = info.MissionID;
    wire.MissionType = info.MissionType;
    wire.Title = RPCFlattenFmtStr(info.Title);
    wire.Description = RPCFlattenFmtStr(info.Description);
    for (unsigned int i = 0; i < info.Count; ++i)
    {
        // The client gets only the low byte of the state, so without OBJECTIVE_KEEP_REQUESTS.
        wire.Objectives.push_back({(unsigned char)info.Entries[i].State,
                                   RPCFlattenFmtStr(info.Entries[i].Text)});
    }
}

// Copies the serialized hint, then lets the hint free its buffer.
void Fill(CServerLoadHintPacket& packet, CBaseHint* hint)
{
    unsigned char* serialized = nullptr;
    const unsigned int size = hint->Serialize(&serialized);
    packet.Wire.Data.assign(serialized, serialized + size);
    packet.Wire.Kind = hint->GetKind();
    hint->CleanUp(serialized);
}

void Fill(CServerObjectCargoUpdatePacket& packet, WorldObjectID objectID, const EquipDesc& item)
{
    PayloadServerObjectCargoUpdate& wire = packet.Wire;
    wire.ObjectID = objectID;
    wire.EquipID = item.ID;
    wire.ArchID = item.ArchID;
    wire.Count = (unsigned short)item.Count;  // cut to a word
    wire.Status = item.Health;
    wire.Mission = item.Mission;
}

void Fill(CServerSendCommPacket& packet, WorldObjectID senderID, WorldObjectID receiverID,
          VoiceProfileID voiceID, const Costume& commCostume, unsigned int captionIDs,
          const VoiceLineID* textIDs, int textCount, unsigned int permutationIDs, float duration)
{
    PayloadServerSendComm& wire = packet.Wire;
    wire.SenderID = senderID;
    wire.ReceiverID = receiverID;
    wire.VoiceID = voiceID;
    // A pub::SpaceObj::SendComm of another module can ask for more accessories than fit; CopyFrom
    // limits them.
    wire.CommCostume.CopyFrom(&commCostume);
    wire.CaptionIDs = captionIDs;
    if (textCount > 0)
    {
        wire.TextIDs.assign(textIDs, textIDs + textCount);
    }
    // The low byte. The receiver takes it as signed, so 128 texts or more arrive as a negative
    // count.
    wire.TextCount = (unsigned char)textCount;
    wire.PermutationIDs = permutationIDs;
    wire.Duration = duration;
}

// Names and reputation are sent only in multiplayer.
void Fill(CServerCreateSolarPacket& packet, const CSolarCreateInfo& info)
{
    PayloadServerCreateSolar& wire = packet.Wire;
    RPCCreateObjectHeaderWrite(wire.Header, info);
    wire.Destructible = info.Destructible;
    wire.MarkedBy = info.MarkedBy;
    if (SinglePlayer())
    {
        return;
    }
    Reputation::Vibe::GetAffiliation(wire.Header.VibeHandle, wire.Affiliation, false);
    Reputation::Vibe::AttitudeTowards(wire.Header.VibeHandle, info.PlayerVibeHandle, wire.Attitude);
    FmtStr nameA;
    FmtStr nameB;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(wire.Header.VibeHandle, nameA, nameB, displayName);
    // The display name is not sent, unlike in CREATESHIP.
    wire.NameA = RPCFlattenFmtStr(nameA);
    wire.NameB = RPCFlattenFmtStr(nameB);
}

// Names and reputation are sent only in multiplayer.
void Fill(CServerCreateShipPacket& packet, const CShipCreateInfo& info)
{
    PayloadServerCreateShip& wire = packet.Wire;
    RPCCreateObjectHeaderWrite(wire.Header, info);
    wire.UsingTradelane = info.UsingTradelane;
    wire.Velocity = info.Velocity;
    wire.AngularVelocity = info.AngularVelocity;
    wire.Throttle = info.Throttle;
    wire.OwnerPlayer = info.OwnerPlayer;
    wire.GroupNameID = (unsigned short)info.GroupNameID;
    wire.ReputationRank = (unsigned char)info.ReputationRank;
    wire.GroupID = (unsigned short)info.GroupID;
    wire.MarkedBy = info.MarkedBy;
    if (SinglePlayer())
    {
        return;
    }
    FmtStr nameA;
    FmtStr nameB;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(wire.Header.VibeHandle, nameA, nameB, displayName);
    // A display name takes the place of the two FmtStrs.
    if (displayName != nullptr && displayName[0] != L'\0')
    {
        wire.DisplayName = displayName;
    }
    else
    {
        wire.NameA = RPCFlattenFmtStr(nameA);
        wire.NameB = RPCFlattenFmtStr(nameB);
    }
    Reputation::Vibe::GetAffiliation(wire.Header.VibeHandle, wire.Affiliation, false);
    Reputation::Vibe::AttitudeTowards(wire.Header.VibeHandle, info.PlayerVibeHandle, wire.Attitude);
}

void Fill(CDAPCharacterInfo& packet, const CharacterSet& characters)
{
    PayloadServerCharacterInfo& wire = packet.Wire;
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
        wire.Records.emplace_back();
        RPCCharacterInfoRecordToWire(wire.Records.back(), *record);
        previous = record;
    }
    wire.SaveFailureCount = characters.SaveFailureCount;
}

namespace
{
    // In the order of the opcodes.
    const PacketHandler<IClient*, IChatClient*> SERVER_TO_CLIENT[] = {
        { FLPACKET_SERVER_CONNECTRESPONSE, HandlePacketAs<DeliverConnectResponse> },
        { FLPACKET_SERVER_LOGINRESPONSE,
          HandlePacketAs<DeliverRecord<CServerLoginResponsePacket, &IClient::SendServerLoginResponse>> },
        { FLPACKET_SERVER_CHARACTERINFO, HandlePacketAs<DeliverCharacterInfo> },
        { FLPACKET_SERVER_CREATESHIP, HandlePacketAs<DeliverCreateShip> },
        { FLPACKET_SERVER_DAMAGEOBJECT, HandlePacketAs<DeliverDamageObject> },
        { FLPACKET_SERVER_DESTROYOBJECT,
          HandlePacketAs<DeliverRecord<CServerDestroyObjectPacket, &IClient::SendServerDestroyObject>> },
        { FLPACKET_SERVER_LAUNCH,
          HandlePacketAs<DeliverRecord<CServerLaunchPacket, &IClient::SendServerLaunch>> },
        { FLPACKET_SERVER_CHARSELECTVERIFIED,
          HandlePacketAs<DeliverRecord<CServerCharSelectVerifiedPacket, &IClient::SendServerCharSelectVerified>> },
        { FLPACKET_SERVER_ACTIVATEOBJECT,
          HandlePacketAs<DeliverRecord<CServerActivateObjectPacket, &IClient::SendServerActivateObject>> },
        { FLPACKET_SERVER_LAND,
          HandlePacketAs<DeliverRecord<CServerLandPacket, &IClient::SendServerLand>> },
        { FLPACKET_SERVER_SETSTARTROOM,
          HandlePacketAs<DeliverPair<CServerSetStartRoomPacket, &IClient::SendServerSetStartRoom, UniverseBaseID, BaseRoomID>> },
        { FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST,
          HandlePacketAs<DeliverRecord<CServerGFCompleteNewsBroadcastListPacket, &IClient::SendServerGFCompleteNewsBroadcastList>> },
        { FLPACKET_SERVER_GFCOMPLETECHARLIST,
          HandlePacketAs<DeliverRecord<CServerGFCompleteCharListPacket, &IClient::SendServerGFCompleteCharList>> },
        { FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST,
          HandlePacketAs<DeliverRecord<CServerGFCompleteMissionComputerListPacket, &IClient::SendServerGFCompleteMissionComputerList>> },
        { FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST,
          HandlePacketAs<DeliverRecord<CServerGFCompleteScriptBehaviorListPacket, &IClient::SendServerGFCompleteScriptBehaviorList>> },
        { FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST,
          HandlePacketAs<DeliverRecord<CServerGFCompleteAmbientScriptListPacket, &IClient::SendServerGFCompleteAmbientScriptList>> },
        { FLPACKET_SERVER_GFDESTROYNEWSBROADCAST,
          HandlePacketAs<DeliverPair<CServerGFDestroyNewsBroadcastPacket, &IClient::SendServerGFDestroyNewsBroadcast, UniverseBaseID>> },
        { FLPACKET_SERVER_GFDESTROYCHARACTER,
          HandlePacketAs<DeliverPair<CServerGFDestroyCharacterPacket, &IClient::SendServerGFDestroyCharacter, BaseRoomID>> },
        { FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER,
          HandlePacketAs<DeliverPair<CServerGFDestroyMissionComputerPacket, &IClient::SendServerGFDestroyMissionComputer, UniverseBaseID>> },
        { FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR,
          HandlePacketAs<DeliverPair<CServerGFDestroyScriptBehaviorPacket, &IClient::SendServerGFDestroyScriptBehavior, BaseRoomID>> },
        { FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT,
          HandlePacketAs<DeliverPair<CServerGFDestroyAmbientScriptPacket, &IClient::SendServerGFDestroyAmbientScript, BaseRoomID>> },
        { FLPACKET_SERVER_GFSCRIPTBEHAVIOR,
          HandlePacketAs<DeliverBytes<CServerGFScriptBehaviorPacket, &IClient::SendServerGFScriptBehavior>> },
        { FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER,
          HandlePacketAs<DeliverBytes<CServerGFUpdateMissionComputerPacket, &IClient::SendServerGFUpdateMissionComputer>> },
        { FLPACKET_SERVER_GFUPDATENEWSBROADCAST,
          HandlePacketAs<DeliverBytes<CServerGFUpdateNewsBroadcastPacket, &IClient::SendServerGFUpdateNewsBroadcast>> },
        { FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT,
          HandlePacketAs<DeliverBytes<CServerGFUpdateAmbientScriptPacket, &IClient::SendServerGFUpdateAmbientScript>> },
        { FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE,
          HandlePacketAs<DeliverBytes<CServerGFMissionVendorAcceptancePacket, &IClient::SendServerGFMissionVendorAcceptance>> },
        { FLPACKET_SERVER_SYSTEM_SWITCH_OUT,
          HandlePacketAs<DeliverRecord<CServerSystemSwitchOutPacket, &IClient::SendServerSystemSwitchOut>> },
        { FLPACKET_SERVER_SYSTEM_SWITCH_IN,
          HandlePacketAs<DeliverRecord<CServerSystemSwitchInPacket, &IClient::SendServerSystemSwitchIn>> },
        { FLPACKET_SERVER_SETSHIPARCH,
          HandlePacketAs<DeliverRecord<CServerSetShipArchPacket, &IClient::SendServerSetShipArch>> },
        { FLPACKET_SERVER_SETEQUIPMENT, HandlePacketAs<DeliverSetEquipment> },
        { FLPACKET_SERVER_SETCARGO, HandlePacketAs<DeliverSetCargo> },
        { FLPACKET_SERVER_GFUPDATECHAR,
          HandlePacketAs<DeliverBytes<CServerGFUpdateCharPacket, &IClient::SendServerGFUpdateChar>> },
        { FLPACKET_SERVER_REQUESTCREATESHIPRESP,
          HandlePacketAs<DeliverRequestCreateShipResp> },
        { FLPACKET_SERVER_CREATELOOT, HandlePacketAs<DeliverCreateLoot> },
        { FLPACKET_SERVER_SETREPUTATION, HandlePacketAs<DeliverSetReputation> },
        { FLPACKET_SERVER_ADJUSTATTITUDE,
          HandlePacketAs<DeliverRecord<CServerAdjustAttitudePacket, &IClient::SendServerAdjustAttitude>> },
        { FLPACKET_SERVER_SETGROUPFEELINGS, HandlePacketAs<DeliverSetGroupFeelings> },
        { FLPACKET_SERVER_CREATEMINE,
          HandlePacketAs<DeliverRecord<CServerCreateMinePacket, &IClient::SendServerCreateMine>> },
        { FLPACKET_SERVER_CREATECOUNTER,
          HandlePacketAs<DeliverRecord<CServerCreateCounterPacket, &IClient::SendServerCreateCounter>> },
        { FLPACKET_SERVER_SETADDITEM, HandlePacketAs<DeliverSetAddItem> },
        { FLPACKET_SERVER_SETREMOVEITEM, HandlePacketAs<DeliverSetRemoveItem> },
        { FLPACKET_SERVER_SETCASH,
          HandlePacketAs<DeliverRecord<CServerSetCashPacket, &IClient::SendServerSetCash>> },
        { FLPACKET_SERVER_EXPLODEASTEROIDMINE,
          HandlePacketAs<DeliverRecord<CServerExplodeAsteroidMinePacket, &IClient::SendServerExplodeAsteroidMine>> },
        { FLPACKET_SERVER_REQUESTSPACESCRIPT,
          HandlePacketAs<DeliverRecord<CServerRequestSpaceScriptPacket, &IClient::SendServerRequestSpaceScript>> },
        { FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE,
          HandlePacketAs<DeliverRecord<CServerSetMissionObjectiveStatePacket, &IClient::SendServerSetMissionObjectiveState>> },
        { FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE,
          HandlePacketAs<DeliverReplaceMissionObjective> },
        { FLPACKET_SERVER_SETMISSIONOBJECTIVES,
          HandlePacketAs<DeliverSetMissionObjectives> },
        { FLPACKET_SERVER_CREATEGUIDED,
          HandlePacketAs<DeliverRecord<CServerCreateGuidedPacket, &IClient::SendServerCreateGuided>> },
        { FLPACKET_SERVER_ITEMTRACTORED,
          HandlePacketAs<DeliverRecord<CServerItemTractoredPacket, &IClient::SendServerItemTractored>> },
        { FLPACKET_SERVER_SCANNOTIFY,
          HandlePacketAs<DeliverScanNotify> },
        { FLPACKET_SERVER_REPAIROBJECT,
          HandlePacketAs<DeliverRecord<CServerRepairObjectPacket, &IClient::SendServerRepairObject>> },
        { FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE,
          HandlePacketAs<DeliverRemoteObjectCargoUpdate> },
        { FLPACKET_SERVER_SETNUMKILLS,
          HandlePacketAs<DeliverRecord<CServerSetNumKillsPacket, &IClient::SendServerSetNumKills>> },
        { FLPACKET_SERVER_SETMISSIONSUCCESSES,
          HandlePacketAs<DeliverRecord<CServerSetMissionSuccessesPacket, &IClient::SendServerSetMissionSuccesses>> },
        { FLPACKET_SERVER_SETMISSIONFAILURES,
          HandlePacketAs<DeliverRecord<CServerSetMissionFailuresPacket, &IClient::SendServerSetMissionFailures>> },
        { FLPACKET_SERVER_BURNFUSE,
          HandlePacketAs<DeliverRecord<CServerBurnFusePacket, &IClient::SendServerBurnFuse>> },
        { FLPACKET_SERVER_CREATESOLAR, HandlePacketAs<DeliverCreateSolar> },
        { FLPACKET_SERVER_SET_STORY_CUE,
          HandlePacketAs<DeliverRecord<CServerSetStoryCuePacket, &IClient::SendServerSetStoryCue>> },
        { FLPACKET_SERVER_REQUEST_RETURNED, HandlePacketAs<DeliverRequestReturned> },
        { FLPACKET_SERVER_SET_MISSION_MESSAGE, HandlePacketAs<DeliverSetMissionMessage> },
        { FLPACKET_SERVER_MARKOBJ, HandlePacketAs<DeliverMarkObj> },
        { FLPACKET_SERVER_CFGINTERFACENOTIFICATION,
          HandlePacketAs<DeliverRecord<CServerCfgInterfaceNotificationPacket, &IClient::SendServerCfgInterfaceNotification>> },
        { FLPACKET_SERVER_SETCOLLISIONGROUPS,
          HandlePacketAs<DeliverRecord<CServerSetCollisionGroupsPacket, &IClient::SendServerSetCollisionGroups>> },
        { FLPACKET_SERVER_SETHULLSTATUS,
          HandlePacketAs<DeliverRecord<CServerSetHullStatusPacket, &IClient::SendServerSetHullStatus>> },
        { FLPACKET_SERVER_SETGUIDEDTARGET, HandlePacketAs<DeliverSetGuidedTarget> },
        { FLPACKET_SERVER_SET_CAMERA,
          HandlePacketAs<DeliverRecord<CServerSetCameraPacket, &IClient::SendServerSetCamera>> },
        { FLPACKET_SERVER_REVERT_CAMERA, HandlePacketAs<DeliverRevertCamera> },
        { FLPACKET_SERVER_LOADHINT, HandlePacketAs<DeliverLoadHint> },
        { FLPACKET_SERVER_SETDIRECTIVE,
          HandlePacketAs<DeliverRecord<CServerSetDirectivePacket, &IClient::SendServerSetDirective>> },
        { FLPACKET_SERVER_SENDCOMM, HandlePacketAs<DeliverSendComm> },
        { FLPACKET_SERVER_USE_ITEM,
          HandlePacketAs<DeliverRecord<CServerUseItemPacket, &IClient::SendServerUseItem>> },
        { FLPACKET_SERVER_PLAYERLIST, HandlePacketAs<DeliverPlayerList> },
        { FLPACKET_SERVER_FORMATION_UPDATE, HandlePacketAs<DeliverFormationUpdate> },
        { FLPACKET_SERVER_MISCOBJUPDATE, HandlePacketAs<DeliverMiscObjUpdate> },
        { FLPACKET_SERVER_OBJECTCARGOUPDATE, HandlePacketAs<DeliverObjectCargoUpdate> },
        { FLPACKET_SERVER_SENDNNMESSAGE,
          HandlePacketAs<DeliverRecord<CServerSendNNMessagePacket, &IClient::SendServerSendNNMessage>> },
        { FLPACKET_SERVER_SET_MUSIC, HandlePacketAs<DeliverSetMusic> },
        { FLPACKET_SERVER_CANCEL_MUSIC, HandlePacketAs<DeliverCancelMusic> },
        { FLPACKET_SERVER_PLAY_SOUND_EFFECT,
          HandlePacketAs<DeliverRecord<CServerPlaySoundEffectPacket, &IClient::SendServerPlaySoundEffect>> },
        { FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY,
          HandlePacketAs<DeliverRecord<CServerGFMissionVendorWhyEmptyPacket, &IClient::SendServerGFMissionVendorWhyEmpty>> },
        { FLPACKET_SERVER_MISSIONSAVEA,
          HandlePacketAs<DeliverRecord<CServerMissionSaveAPacket, &IClient::SendServerMissionSaveA>> },
    };
} // namespace

void DispatchServerToClient(const CDAPacket* packet, IClient* client, IChatClient* chatClient)
{
    DispatchPacket(SERVER_TO_CLIENT, packet, client, chatClient);
}
