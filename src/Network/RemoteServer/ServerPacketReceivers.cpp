// The receiving side of RemoteServer: IServerImpl::HandlePacket turns the common and server
// packets into calls of the game's IClient.
//
// Retail: RemoteServer.dll.

#define RPCLOCAL_EXPORTS
#include <windows.h>
#include "RPC/IServerImpl.h"
#include "Server/Pub.h"
#include "RPC/IClient.h"
#include "Server/CreateInfo.h"
#include "Server/CharacterSet.h"
#include "Common/CmnMisc.h"
#include "Common/Archetype.h"
#include "RPC/Packet.h"
#include "RPC/IClientArgs.h"
#include "Freelancer/IClientImpl.h"
#include "Common/EquipDesc.h"
#include "../RemoteCommon/CommonPacketCodecs.h"
#include "../RemoteCommon/PacketHandlerTable.h"
#include "../RemoteCommon/ServerChannelCodecs.h"
#include "../RemoteCommon/ServerChannelCodecs01To1F.h"
#include "../RemoteCommon/ServerChannelCodecs20To3F.h"
#include "../RemoteCommon/ServerChannelCodecs40To5B.h"

#include <list>
#include <memory>
#include <new>
#include <cstring>
#include <cwchar>
#include <vector>
#include "Decomp/BitCast.h"

// Variables local to this file.
namespace
{
    IClient* s_GameClient = static_cast<IClient*>(&g_Client);
    IChatClient* s_GameChatClient = static_cast<IChatClient*>(&g_Client);
} // namespace

struct CRPCLocalCostumeHint final : public CCostumeHint
{
};

// Helpers local to this file.
namespace
{
    void ForwardCharacterInfo(const CDAPCharacterInfo& packet, IClient* client, unsigned int clientID)
    {
        CharacterSet set;
        for (const RPCServerCharacterRecord& record : packet.Records)
        {
            CharacterSet::CharacterInfo* info = new (std::nothrow) CharacterSet::CharacterInfo();
            // Without memory the entry is left out; the game reads every entry of the set.
            if (info != nullptr)
            {
                record.FillInfo(info);
                set.Characters.Append(info);
            }
        }
        set.SaveFailureCount = packet.SaveFailureCount;
        client->SendServerCharacterInfo(clientID, set);
    }

    void ForwardDamageObject(const CDAPDamageSpaceObj& packet, IClient* client, unsigned int clientID)
    {
        client->SendServerDamageObject(clientID, packet.ObjectID, packet.Damage);
    }
} // namespace

// Retail: 0x06bd4750
bool IServerImpl::HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, unsigned int clientID)
{
    ForwardCharacterInfo(*packet, client, clientID);
    return true;
}

// Retail: 0x06bd5030
bool IServerImpl::HandleDamageObject(CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID)
{
    if (packet == nullptr)
    {
        return false;
    }
    ForwardDamageObject(*packet, client, clientID);
    return true;
}

// Helpers local to this file.
namespace
{
    void HandleServerCreateShip(const CServerCreateShipPacket& packet, IClient* client)
    {
        // Unflatten does not test the size of the block. A packet whose block is too short for
        // its FmtStr is dropped. A block of 0 bytes means no name.
        if (!SinglePlayer() &&
            ((packet.NameASize != 0 && !RPCFlatFmtStrFits(packet.NameA.get(), packet.NameASize)) ||
             (packet.NameBSize != 0 && !RPCFlatFmtStrFits(packet.NameB.get(), packet.NameBSize))))
        {
            return;
        }
        CShipCreateInfo createInfo;
        RPCServerCreateObjectRead(&packet.Object, &createInfo);
        createInfo.UsingTradelane = packet.UsingTradelane != 0;
        createInfo.OwnerPlayer = packet.OwnerPlayer;
        createInfo.GroupID = (unsigned int)packet.GroupID;
        createInfo.GroupNameID = (unsigned int)packet.GroupNameID;
        createInfo.ReputationRank = (unsigned int)packet.ReputationRank;
        BitCopy(createInfo.Throttle, packet.Throttle);
        createInfo.AngularVelocity = packet.AngularVelocity;
        createInfo.Velocity = packet.Velocity;
        createInfo.MarkedBy = packet.MarkedBy != 0;
        if (!SinglePlayer())
        {
            FmtStr nameA;
            FmtStr nameB;
            nameA.Unflatten(packet.NameASize != 0 ? packet.NameA.get() : nullptr, packet.NameASize);
            nameB.Unflatten(packet.NameBSize != 0 ? packet.NameB.get() : nullptr, packet.NameBSize);
            const int& group = packet.Object.VibeGroupID;
            Reputation::Vibe::EnsureExists(group);
            Reputation::Vibe::SetName(group, nameA, nameB, packet.DisplayName.get());
            Reputation::Vibe::SetAffiliation(group, packet.Affiliation, false);
            Reputation::Vibe::SetAttitudeTowardsPlayer(group, packet.Attitude);
        }
        client->SendServerCreateShip(LOCAL_CLIENT_ID, createInfo);
    }

    void HandleServerCreateLoot(const CServerCreateLootPacket& packet, IClient* client)
    {
        // An empty list makes no call. The decoder allows at most 255 records, so the byte is
        // enough.
        const std::list<RPCServerLootRecord>& loot = packet.Loot;
        if (loot.size() == 0)
        {
            return;
        }
        const unsigned char count = (unsigned char)loot.size();
        ServerCreateLootRequest request;
        request.Count = count;
        request.OwnerID = packet.OwnerID;
        request.Kind = (LootCreateKind)packet.Kind;
        std::vector<ServerLootDesc> items(loot.size());
        request.Items = items.data();
        unsigned int at = 0;
        for (const RPCServerLootRecord& record : loot)
        {
            ServerLootDesc& desc = items[at];
            ++at;
            desc.LootID = record.LootID;
            desc.ContentsNickname = record.ContentsNickname;
            BitCopy(desc.ContentsHitPts, record.ContentsHitPts);
            desc.Units = record.Units;
            desc.ContainerNickname = record.ContainerNickname;
            BitCopy(desc.HitPts, record.HitPts);
            desc.NameOverride = record.NameOverride;
            BitCopy(desc.Position, record.Position);
            BitCopy(desc.Velocity, record.Velocity);
            BitCopy(desc.Orientation, record.Orientation);
            desc.MarkedBy = record.MarkedBy != 0;
            desc.Temporary = record.Temporary != 0;
        }
        client->SendServerCreateLoot(LOCAL_CLIENT_ID, request);
    }

    void HandleServerSetReputation(const CServerSetReputationPacket& packet, IClient* client)
    {
        ServerSetReputationInfo info;
        info.Rank = 0;
        for (unsigned int index = 0; index < sizeof(info.DisplayName) / sizeof(info.DisplayName[0]); ++index)
        {
            info.DisplayName[index] = L'\0';
        }
        info.VibeHandle = (int)packet.Target;
        info.Affiliation = packet.Affiliation;
        BitCopy(info.Attitude, packet.Attitude);
        info.NameA.Unflatten(packet.NameA.Data.get(), packet.NameA.Size);
        info.NameB.Unflatten(packet.NameB.Data.get(), packet.NameB.Size);
        if (packet.DisplayName != nullptr)
        {
            wcsncpy_s(info.DisplayName, packet.DisplayName.get(), _TRUNCATE);
        }
        std::vector< ::Reputation::Relation> relations(packet.Relations.begin(), packet.Relations.end());
        info.RelationCount = (unsigned char)relations.size();
        info.Relations = relations.empty() ? nullptr : relations.data();
        client->SendServerSetReputation(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSetGroupFeelings(const CServerSetGroupFeelingsPacket& packet, IClient* client)
    {
        // The decoder allows at most 16 bytes, the size of Name.
        ServerSetGroupFeelingsInfo info;
        std::memset(info.Name, 0, sizeof(info.Name));
        std::strncpy(info.Name, packet.Name.data(), packet.Name.size());
        std::vector< ::Reputation::Relation> relations(packet.Relations.begin(), packet.Relations.end());
        info.RelationCount = (unsigned char)relations.size();
        info.Relations = relations.empty() ? nullptr : relations.data();
        client->SendServerSetGroupFeelings(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSetAddItem(const CServerSetAddItemPacket& packet, IClient* client)
    {
        EquipDesc desc;
        desc.SetArchID(packet.ArchID);
        desc.SetID((unsigned short)packet.ID);
        desc.SetCount(packet.Count);
        desc.SetStatus(packet.Health);
        desc.SetEquipped(packet.Equipped);
        BitCopy(desc.Mission, packet.Mission);
        if (packet.HardpointSize != 0)
        {
            CacheString interned;
            interned.Value = StringAlloc(packet.Hardpoint.get(), false);
            desc.SetHardpoint(interned);
        }
        else
        {
            desc.MakeInternal();
        }
        client->SendServerSetAddItem(LOCAL_CLIENT_ID, (int)packet.AddResult, desc);
    }

    void HandleServerRequestSpaceScript(const CServerRequestSpaceScriptPacket& packet,
                                        IClient* client)
    {
        // The position and the camera mode are not in the packet. The decoder makes sure that the
        // name ends within REQUEST_SPACE_SCRIPT_NAME_SIZE bytes. An empty name counts as a
        // missing script.
        ServerRequestSpaceScriptInfo info;
        info.ObjectID = packet.ObjectID;
        info.Position = {0.0f, 0.0f, 0.0f};
        info.CameraMode = REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
        info.Name[0] = '\0';
        if (!packet.Name.empty())
        {
            unsigned int i = 0;
            do
            {
                info.Name[i] = packet.Name[i];
            } while (packet.Name[i++] != '\0');
        }
        client->SendServerRequestSpaceScript(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSetMissionObjectives(const CServerSetMissionObjectivesPacket& packet,
                                          IClient* client)
    {
        // The number of records is Count; the decoder refuses anything else. Without memory for
        // the entries the packet is dropped.
        // Unflatten does not test the size of the block, so a packet with a block that is too
        // short for its FmtStr is dropped too.
        if (!RPCFlatFmtStrFits(packet.Title.Data.get(), packet.Title.Size) ||
            !RPCFlatFmtStrFits(packet.Description.Data.get(), packet.Description.Size))
        {
            return;
        }
        bool textsFit = true;
        for (const RPCServerMissionObjectiveRecord& record : packet.Objectives)
        {
            if (!RPCFlatFmtStrFits(record.Data.get(), record.Size))
            {
                textsFit = false;
            }
        }
        if (!textsFit)
        {
            return;
        }
        ServerSetMissionObjectivesInfo info;
        info.MissionID = packet.MissionID;
        info.Entries = nullptr;
        info.Title.Unflatten(packet.Title.Data.get(), packet.Title.Size);
        info.Description.Unflatten(packet.Description.Data.get(), packet.Description.Size);
        info.MissionType = (unsigned char)packet.MissionType;
        info.Count = packet.Count;
        std::unique_ptr<ServerMissionObjectiveEntry[]> entries;
        if (info.Count != 0)
        {
            entries.reset(new (std::nothrow) ServerMissionObjectiveEntry[info.Count]);
            info.Entries = entries.get();
            if (info.Entries == nullptr)
            {
                return;
            }
            for (unsigned int index = 0; index < info.Count; ++index)
            {
                const RPCServerMissionObjectiveRecord* record = packet.ObjectiveAt(index);
                info.Entries[index].State = record->State;
                info.Entries[index].Text.Unflatten(record->Data.get(), record->Size);
            }
        }
        client->SendServerSetMissionObjectives(LOCAL_CLIENT_ID, info);
    }

    void HandleServerCreateSolar(const CServerCreateSolarPacket& packet, IClient* client)
    {
        // Unflatten does not test the size of the block. A packet whose block is too short for
        // its FmtStr is dropped.
        if (!SinglePlayer() && (!RPCFlatFmtStrFits(packet.NameA.get(), packet.NameASize) ||
                                !RPCFlatFmtStrFits(packet.NameB.get(), packet.NameBSize)))
        {
            return;
        }
        CSolarCreateInfo createInfo;
        RPCServerCreateObjectRead(&packet.Object, &createInfo);
        createInfo.Destructible = packet.Destructible != 0;
        createInfo.MarkedBy = packet.MarkedBy != 0;
        if (!SinglePlayer())
        {
            FmtStr nameA;
            FmtStr nameB;
            nameA.Unflatten(packet.NameA.get(), packet.NameASize);
            nameB.Unflatten(packet.NameB.get(), packet.NameBSize);
            Reputation::Vibe::EnsureExists(packet.Object.VibeGroupID);
            Reputation::Vibe::SetName(packet.Object.VibeGroupID, nameA, nameB, nullptr);
            Reputation::Vibe::SetAffiliation(packet.Object.VibeGroupID, packet.Affiliation, false);
            Reputation::Vibe::SetAttitudeTowardsPlayer(packet.Object.VibeGroupID, packet.Attitude);
        }
        client->SendServerCreateSolar(LOCAL_CLIENT_ID, createInfo);
    }

    void HandleServerLoadHint(const CServerLoadHintPacket& packet, IClient* client)
    {
        // Only a costume is rebuilt; any other kind is dropped, and so is a costume with more
        // than COSTUME_ACCESSORY_CAPACITY accessories.
        if (packet.Kind != LOAD_HINT_KIND_COSTUME || packet.Size > sizeof(Costume))
        {
            return;
        }
        CCostumeHint* hint = new (std::nothrow) CRPCLocalCostumeHint;
        // Out of memory.
        if (hint == nullptr)
        {
            return;
        }
        hint->UnSerialize(packet.Data.get(), packet.Size);
        if (hint->GetCost().AccessoryCount > COSTUME_ACCESSORY_CAPACITY)
        {
            delete hint;
            return;
        }
        client->SendServerLoadHint(LOCAL_CLIENT_ID, hint);
        delete hint;
    }

    void HandleServerPlayerList(const CServerPlayerListPacket& packet, IClient* client)
    {
        // Any other Kind does nothing.
        if (packet.Kind == PLAYER_LIST_KIND_CLEAR)
        {
            client->SendServerPlayerListClear(LOCAL_CLIENT_ID);
            return;
        }
        if (packet.Kind == PLAYER_LIST_KIND_ENTRY)
        {
            // Without a name the entry is dropped; the game needs one.
            if (!packet.Name.empty())
            {
                client->SendServerPlayerListAdd(LOCAL_CLIENT_ID, packet.Name.data(),
                    packet.PlayerID,
                    packet.AlreadyPresent != 0);
            }
            return;
        }
        if (packet.Kind == PLAYER_LIST_KIND_DROP)
        {
            client->SendServerPlayerListRemove(LOCAL_CLIENT_ID, packet.PlayerID);
        }
    }

    void HandleServerMiscObjUpdate(const CServerMiscObjUpdatePacket& packet, IClient* client)
    {
        if ((packet.Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0)
        {
            client->SendServerMiscObjUpdateAffiliation(LOCAL_CLIENT_ID, packet.ObjectID,
                packet.Affiliation);
        }
        const unsigned short snapshot = packet.Flags;
        if ((snapshot & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0)
        {
            if ((snapshot & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0)
            {
                client->SendServerMiscObjUpdatePlayerGroup(LOCAL_CLIENT_ID, packet.PlayerID,
                    packet.GroupID);
            }
            else
            {
                client->SendServerMiscObjUpdateObjectGroup(LOCAL_CLIENT_ID, packet.ObjectID,
                    packet.GroupID);
            }
        }
        if ((packet.Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0)
        {
            client->SendServerMiscObjUpdateMission(LOCAL_CLIENT_ID, packet.MissionID,
                packet.MissionSetBy);
        }
        if ((packet.Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0)
        {
            client->SendServerMiscObjUpdateMotd(LOCAL_CLIENT_ID, packet.Text);
        }
        if ((packet.Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0)
        {
            client->SendServerMiscObjUpdateRank(LOCAL_CLIENT_ID, packet.PlayerID,
                (int)packet.Rank);
        }
        if ((packet.Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0)
        {
            client->SendServerMiscObjUpdateSystem(LOCAL_CLIENT_ID, packet.PlayerID,
                packet.SystemID);
        }
        if ((packet.Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0)
        {
            client->SendServerMiscObjUpdateFormation(LOCAL_CLIENT_ID, packet.IDs);
        }
    }

    void HandleServerCharacterInfo(const CDAPCharacterInfo& packet, IClient* client)
    {
        ForwardCharacterInfo(packet, client, LOCAL_CLIENT_ID);
    }

    void HandleServerConnectResponse(const CConnectResponsePacket& packet, IClient* client)
    {
        // The id that the server gave to this client.
        client->OnConnect(packet.Value);
    }

    void HandleServerDamageObject(const CDAPDamageSpaceObj& packet, IClient* client)
    {
        ForwardDamageObject(packet, client, LOCAL_CLIENT_ID);
    }

    void HandleServerDestroyObject(const CServerDestroyObjectPacket& packet, IClient* client)
    {
        ServerDestroyObjectInfo info;
        info.ObjectID = packet.ObjectID;
        info.DestroyType = packet.DestroyType;
        client->SendServerDestroyObject(LOCAL_CLIENT_ID, info);
    }

    void HandleServerLaunch(const CServerLaunchPacket& packet, IClient* client)
    {
        ServerLaunchInfo info;
        info.ShipID = packet.ShipID;
        info.LaunchObjID = packet.LaunchObjID;
        info.LaunchPosIndex = packet.LaunchPosIndex;
        BitCopy(info.Orientation, packet.Orientation);
        BitCopy(info.Position, packet.Position);
        client->SendServerLaunch(LOCAL_CLIENT_ID, info);
    }

    void HandleServerCharSelectVerified(const CServerCharSelectVerifiedPacket& packet, IClient* client)
    {
        // Field_0x04 is not in the packet and stays unset; the game does not read it.
        ServerCharSelectVerifiedInfo info;
        info.VibeHandle = (int)packet.RepInstance;
        BitCopy(info.ServerTime, packet.Time);
        client->SendServerCharSelectVerified(LOCAL_CLIENT_ID, info);
    }

    void HandleServerActivateObject(const CServerActivateObjectPacket& packet, IClient* client)
    {
        PayloadServerActivateObject info;
        info.ObjectID = packet.ObjectID;
        info.Activate = packet.Activate;
        info.ActivateParam = packet.ActivateParam;
        client->SendServerActivateObject(LOCAL_CLIENT_ID, info);
    }

    void HandleServerLand(const CServerLandPacket& packet, IClient* client)
    {
        ServerLandInfo info;
        info.ShipID = packet.First;
        info.DockID = packet.Second;
        info.BaseID = packet.Third;
        client->SendServerLand(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSystemSwitchOut(const CServerSystemSwitchOutPacket& packet, IClient* client)
    {
        ServerSystemSwitchOutInfo info;
        info.ShipID = packet.First;
        info.GateID = packet.Second;
        client->SendServerSystemSwitchOut(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSystemSwitchIn(const CServerSystemSwitchInPacket& packet, IClient* client)
    {
        PayloadServerSystemSwitchIn info;
        BitCopy(info.Position, packet.Position);
        BitCopy(info.Orientation, packet.Orientation);
        info.ShipID = packet.ShipID;
        info.JumpObjTypeBits = packet.JumpObjTypeBits;
        client->SendServerSystemSwitchIn(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSetEquipment(const CServerSetEquipmentPacket& packet, IClient* client)
    {
        EquipDescVector vector;
        RPCServerEquipVectorFromRecords(packet.Equipment, &vector);
        client->SendServerSetEquipment(LOCAL_CLIENT_ID, vector);
    }

    void HandleServerSetCargo(const CServerSetCargoPacket& packet, IClient* client)
    {
        EquipDescVector vector;
        RPCServerEquipVectorFromRecords(packet.Equipment, &vector);
        client->SendServerSetCargo(LOCAL_CLIENT_ID, vector);
    }

    void HandleServerRequestCreateShipResp(const CServerRequestCreateShipRespPacket& packet, IClient* client)
    {
        client->SendServerRequestCreateShipResp(LOCAL_CLIENT_ID, packet.Success != 0,
            packet.ShipID);
    }

    void HandleServerAdjustAttitude(const CServerAdjustAttitudePacket& packet, IClient* client)
    {
        PayloadServerAdjustAttitude local;
        local.VibeHandle = packet.VibeHandle;
        local.Attitude = packet.Attitude;
        client->SendServerAdjustAttitude(LOCAL_CLIENT_ID, local);
    }

    // CREATEMINE and CREATECOUNTER have the same content.
    template<typename PacketType>
    ServerCreateProjectileInfo ToProjectileInfo(const PacketType& packet)
    {
        ServerCreateProjectileInfo info;
        info.ObjID = packet.ObjID;
        info.ArchetypeNickname = packet.ArchetypeNickname;
        info.OwnerID = packet.OwnerID;
        info.SubObjID = packet.SubObjID;
        BitCopy(info.Position, packet.Position);
        BitCopy(info.Orientation, packet.Orientation);
        BitCopy(info.Velocity, packet.Velocity);
        BitCopy(info.AngularVelocity, packet.AngularVelocity);
        info.OwnerPlayer = packet.OwnerPlayer;
        return info;
    }

    void HandleServerCreateMine(const CServerCreateMinePacket& packet, IClient* client)
    {
        client->SendServerCreateMine(LOCAL_CLIENT_ID, ToProjectileInfo(packet));
    }

    void HandleServerCreateCounter(const CServerCreateCounterPacket& packet, IClient* client)
    {
        client->SendServerCreateCounter(LOCAL_CLIENT_ID, ToProjectileInfo(packet));
    }

    void HandleServerSetRemoveItem(const CServerSetRemoveItemPacket& packet, IClient* client)
    {
        client->SendServerSetRemoveItem(LOCAL_CLIENT_ID, (int)packet.Third,
            (unsigned short)packet.First, (int)packet.Second);
    }

    void HandleServerExplodeAsteroidMine(const CServerExplodeAsteroidMinePacket& packet, IClient* client)
    {
        MineExplosion info;
        info.MineID = packet.MineID;
        BitCopy(info.Offset, packet.Position);
        client->SendServerExplodeAsteroidMine(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSetMissionObjectiveState(const CServerSetMissionObjectiveStatePacket& packet,
                                              IClient* client)
    {
        ServerMissionObjectiveStateInfo info;
        info.MissionID = packet.MissionID;
        info.ObjectiveIndex = (unsigned char)packet.ObjectiveIndex;
        info.State = packet.State;
        client->SendServerSetMissionObjectiveState(LOCAL_CLIENT_ID, info);
    }

    void HandleServerReplaceMissionObjective(const CServerReplaceMissionObjectivePacket& packet,
                                             IClient* client)
    {
        // Unflatten does not test the size of the block. A packet whose block is too
        // short for its FmtStr is dropped.
        if (!RPCFlatFmtStrFits(packet.TextData.get(), packet.TextSize))
            return;
        ServerReplaceMissionObjectiveInfo info;
        info.MissionID = packet.MissionID;
        info.ObjectiveType = 0;
        info.ObjectiveIndex = (unsigned char)packet.ObjectiveIndex;
        info.Text.Unflatten(packet.TextData.get(), packet.TextSize);
        client->SendServerReplaceMissionObjective(LOCAL_CLIENT_ID, info);
    }

    void HandleServerCreateGuided(const CServerCreateGuidedPacket& packet, IClient* client)
    {
        // OwnerPlayer is not in the packet; the decoder sets it to 0.
        ServerCreateGuidedInfo info;
        info.ObjID = packet.ObjID;
        BitCopy(info.Position, packet.Position);
        BitCopy(info.Orientation, packet.Orientation);
        info.TargetID = packet.TargetID;
        info.TargetSubObjID = packet.TargetSubObjID;
        info.ArchetypeNickname = packet.ArchetypeNickname;
        info.OwnerPlayer = packet.OwnerPlayer;
        info.OwnerID = packet.OwnerID;
        info.SubObjID = packet.SubObjID;
        client->SendServerCreateGuided(LOCAL_CLIENT_ID, info);
    }

    void HandleServerItemTractored(const CServerItemTractoredPacket& packet, IClient* client)
    {
        PayloadServerItemTractored info;
        info.LootID = packet.LootID;
        info.ShipID = packet.ShipID;
        info.TractorEquipID = packet.TractorEquipID;
        info.UnitsTaken = packet.UnitsTaken;
        client->SendServerItemTractored(LOCAL_CLIENT_ID, info);
    }

    void HandleServerRepairObject(const CServerRepairObjectPacket& packet, IClient* client)
    {
        ServerRepairObjectInfo info;
        info.ObjectID = packet.ObjectID;
        info.EquipID = (unsigned short)packet.EquipID;
        info.Points = (unsigned int)packet.Points;
        client->SendServerRepairObject(LOCAL_CLIENT_ID, info);
    }

    void HandleServerRemoteObjectCargoUpdate(const CServerRemoteObjectCargoUpdatePacket& packet,
                                             IClient* client)
    {
        EquipDescVector vector;
        RPCServerEquipVectorFromRecords(packet.Equipment, &vector);
        client->SendServerRemoteObjectCargoUpdate(LOCAL_CLIENT_ID, packet.ObjectID, vector, packet.Flag);
    }

    void HandleServerBurnFuse(const CServerBurnFusePacket& packet, IClient* client)
    {
        ServerBurnFuseInfo info = {};
        info.SourceID = packet.SourceID;
        info.ObjectID = packet.ObjectID;
        info.FuseID = packet.FuseID;
        info.SubObjID = packet.SubObjID;
        BitCopy(info.AtT, packet.AtT);
        BitCopy(info.Lifetime, packet.Lifetime);
        info.Lit = packet.Lit;
        client->SendServerBurnFuse(LOCAL_CLIENT_ID, info);
    }

    void HandleServerRequestReturned(const CServerRequestReturnedPacket& packet, IClient* client)
    {
        client->SendServerRequestReturned(LOCAL_CLIENT_ID, packet.ObjectID,
            (int)packet.RequestType,
            (int)(signed char)packet.Response,
            (int)(signed char)packet.DockPort);
    }

    void HandleServerSetMissionMessage(const CServerSetMissionMessagePacket& packet, IClient* client)
    {
        // Unflatten does not test the size of the block. A packet whose block is too
        // short for its FmtStr is dropped.
        if (!RPCFlatFmtStrFits(packet.TextData.get(), packet.TextSize))
            return;
        SetMissionMessageInfo info;
        info.Text.Unflatten(packet.TextData.get(), packet.TextSize);
        info.Type = packet.Type;
        client->SendServerSetMissionMessage(LOCAL_CLIENT_ID, info);
    }

    void HandleServerMarkObj(const CServerMarkObjPacket& packet, IClient* client)
    {
        client->SendServerMarkObj(LOCAL_CLIENT_ID, packet.ObjectID, (MarkObjMode)packet.MarkType);
    }

    void HandleServerCfgInterfaceNotification(const CServerCfgInterfaceNotificationPacket& packet,
                                              IClient* client)
    {
        PayloadServerCfgInterfaceNotification info = {};
        info.NotifType = packet.NotifType;
        info.Param = packet.Param;
        info.Enable = (unsigned char)(packet.Enable != 0 ? 1 : 0);
        client->SendServerCfgInterfaceNotification(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSetCollisionGroups(const CServerSetCollisionGroupsPacket& packet, IClient* client)
    {
        client->SendServerSetCollisionGroups(LOCAL_CLIENT_ID, packet.Groups);
    }

    void HandleServerSetGuidedTarget(const CServerSetGuidedTargetPacket& packet, IClient* client)
    {
        client->SendServerSetGuidedTarget(LOCAL_CLIENT_ID, packet.GuidedID, packet.TargetID,
            packet.TargetSubObjID);
    }

    void HandleServerSetCamera(const CServerSetCameraPacket& packet, IClient* client)
    {
        PayloadServerSetCamera info;
        info.Position = packet.Position;
        info.Orient = packet.Orientation;
        info.Fov = packet.Fov;
        info.Aspect = packet.Aspect;
        client->SendServerSetCamera(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSetDirective(const CServerSetDirectivePacket& packet, IClient* client)
    {
        PayloadServerSetDirective info;
        BitCopy(info, packet.Directive);
        client->SendServerSetDirective(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSendComm(const CServerSendCommPacket& packet, IClient* client)
    {
        client->SendServerSendComm(LOCAL_CLIENT_ID, packet.SenderID, packet.ReceiverID,
            packet.VoiceID, packet.Body, packet.CaptionIDs, packet.TextIDs.data(),
            (int)packet.TextIDs.size(), packet.PermutationIDs, packet.Duration, false);
    }

    void HandleServerUseItem(const CServerUseItemPacket& packet, IClient* client)
    {
        PayloadServerUseItem info;
        info.ObjectID = packet.ObjectID;
        info.EquipID = packet.EquipID;
        info.Count = packet.Count;
        client->SendServerUseItem(LOCAL_CLIENT_ID, info);
    }

    void HandleServerFormationUpdate(const CServerFormationUpdatePacket& packet, IClient* client)
    {
        client->SendServerFormationUpdate(LOCAL_CLIENT_ID, packet.LeaderID, packet.Offset);
    }

    void HandleServerObjectCargoUpdate(const CServerObjectCargoUpdatePacket& packet, IClient* client)
    {
        EquipDesc desc;
        desc.SetID(packet.EquipID);
        desc.SetArchID(packet.ArchID);
        desc.SetCount((int)packet.Count);
        desc.SetStatus(packet.Status);
        desc.MakeInternal();
        desc.SetEquipped(0);
        desc.Mission = (packet.Mission != 0);
        client->SendServerObjectCargoUpdate(LOCAL_CLIENT_ID, packet.ObjectID, desc);
    }

    void HandleServerSetMusic(const CServerSetMusicPacket& packet, IClient* client)
    {
        client->SendServerSetMusic(LOCAL_CLIENT_ID, packet.SpaceMusic, packet.DangerMusic,
            packet.BattleMusic, packet.OverrideMusic, packet.NoLoop != 0, packet.Fade);
    }

    void HandleCommonPlayerTrade(const CPlayerTradePacket& packet, IClient* client)
    {
        switch (packet.Action)
        {
        case PLAYER_TRADE_INITIATE_TRADE:
            client->SendCommonPlayerTradeInitiateTrade(LOCAL_CLIENT_ID, packet.TargetPlayer);
            break;
        case PLAYER_TRADE_TERMINATE_TRADE:
            client->SendCommonPlayerTradeTerminateTrade(LOCAL_CLIENT_ID, packet.Reason);
            break;
        case PLAYER_TRADE_SET_TRADE_MONEY:
            client->SendCommonPlayerTradeSetTradeMoney(LOCAL_CLIENT_ID, packet.TargetPlayer,
                (unsigned long)packet.Money);
            break;
        case PLAYER_TRADE_ADD_TRADE_EQUIP:
        {
            EquipDesc equip;
            equip.SetArchID(packet.EquipArchID);
            equip.SetCount(packet.EquipCount);
            equip.SetStatus(packet.EquipHealth);
            equip.SetID(packet.EquipID);
            client->SendCommonPlayerTradeAddTradeEquip(LOCAL_CLIENT_ID, packet.TargetPlayer, equip);
            break;
        }
        case PLAYER_TRADE_DEL_TRADE_EQUIP:
        {
            EquipDesc equip;
            equip.SetArchID(packet.EquipArchID);
            equip.SetCount(packet.EquipCount);
            equip.SetID(packet.EquipID);
            client->SendCommonPlayerTradeDelTradeEquip(LOCAL_CLIENT_ID, packet.TargetPlayer, equip);
            break;
        }
        case PLAYER_TRADE_REQUEST_TRADE:
            client->SendCommonPlayerTradeRequestTrade(LOCAL_CLIENT_ID, packet.TargetPlayer);
            break;
        case PLAYER_TRADE_ACCEPT_TRADE:
            client->SendCommonPlayerTradeAcceptTrade(LOCAL_CLIENT_ID, packet.TargetPlayer,
                packet.Accepted != 0);
            break;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            client->SendCommonPlayerTradeStopTradeRequest(LOCAL_CLIENT_ID, packet.TargetPlayer);
            break;
        default:
            break;
        }
    }

    void HandleCommonUpdateObject(const CUpdateObjectPacket& packet, IClient* client)
    {
        CommonUpdateObjectInfo info;
        info.ObjectID = packet.ObjectID;
        info.Orientation = packet.Orientation;
        info.Position = packet.Position;
        info.Timestamp = packet.UpdateTime;
        info.Throttle = packet.Throttle;
        info.State = packet.State;
        client->SendCommonUpdateObject(LOCAL_CLIENT_ID, info);
    }

    void HandleCommonChatMsg(const CChatMsgPacket& packet, IClient*)
    {
        s_GameChatClient->SendCommonChatMsg(ChatID(LOCAL_CLIENT_ID), ChatID(packet.SenderID),
            packet.DataSize, packet.Data.get());
    }

    void HandleCommonStopTradeLane(const CStopTradeLanePacket& packet, IClient* client)
    {
        client->SendCommonStopTradeLane(LOCAL_CLIENT_ID, packet.ShipID, packet.TradeLaneRing1,
            packet.TradeLaneRing2);
    }

    void HandleCommonPopUpDialog(const CPopUpDialogPacket& packet, IClient* client)
    {
        // Unflatten does not test the size of the block. A packet whose block is too short for
        // its FmtStr is dropped.
        if (!RPCFlatFmtStrFits(packet.TitleData.get(), packet.TitleSize) ||
            !RPCFlatFmtStrFits(packet.TextData.get(), packet.TextSize))
            return;
        FmtStr title;
        FmtStr text;
        title.Unflatten(packet.TitleData.get(), packet.TitleSize);
        text.Unflatten(packet.TextData.get(), packet.TextSize);
        client->SendCommonPopUpDialog(LOCAL_CLIENT_ID, title, text, packet.Buttons);
    }

    // Handlers for packets whose content goes to the game as it is. Every call names the local
    // client, because the server's packets have no client id.
    template<auto method>
    void ForwardNothing(const CDAPacket&, IClient* client)
    {
        (client->*method)(LOCAL_CLIENT_ID);
    }

    template<typename PacketType, auto method>
    void ForwardValue(const PacketType& packet, IClient* client)
    {
        (client->*method)(LOCAL_CLIENT_ID, packet.Value);
    }

    template<typename PacketType, auto method>
    void ForwardPair(const PacketType& packet, IClient* client)
    {
        (client->*method)(LOCAL_CLIENT_ID, packet.First, packet.Second);
    }

    template<typename PacketType, auto method>
    void ForwardBlock(const PacketType& packet, IClient* client)
    {
        (client->*method)(LOCAL_CLIENT_ID, packet.Data.get(), packet.Size);
    }

    template<typename PacketType, auto method>
    void ForwardData(const PacketType& packet, IClient* client)
    {
        (client->*method)(LOCAL_CLIENT_ID, packet.Data, packet.DataSize);
    }

    template<typename PacketType, typename InfoType, auto method>
    void ForwardInfo(const PacketType& packet, IClient* client)
    {
        InfoType info;
        packet.GetInfo(info);
        (client->*method)(LOCAL_CLIENT_ID, info);
    }

    // In the order of the opcodes.
    const PacketHandler<IClient*> COMMON_PACKET_HANDLERS[] = {
        { FLPACKET_COMMON_UPDATEOBJECT, HandlePacketAs<HandleCommonUpdateObject> },
        { FLPACKET_COMMON_FIREWEAPON,
          HandlePacketAs<ForwardInfo<CFireWeaponPacket, FireWeaponInfo, &IClient::SendCommonFireWeapon>> },
        { FLPACKET_COMMON_SETTARGET,
          HandlePacketAs<ForwardInfo<CSetTargetPacket, SetTargetInfo, &IClient::SendCommonSetTarget>> },
        { FLPACKET_COMMON_CHATMSG, HandlePacketAs<HandleCommonChatMsg> },
        { FLPACKET_COMMON_ACTIVATEEQUIP,
          HandlePacketAs<ForwardInfo<CActivateEquipPacket, ActivateEquipInfo, &IClient::SendCommonActivateEquip>> },
        { FLPACKET_COMMON_ACTIVATECRUISE,
          HandlePacketAs<ForwardInfo<CActivateCruisePacket, ActivateCruiseInfo, &IClient::SendCommonActivateCruise>> },
        { FLPACKET_COMMON_GOTRADELANE,
          HandlePacketAs<ForwardInfo<CGoTradeLanePacket, GoTradelaneInfo, &IClient::SendCommonGoTradeLane>> },
        { FLPACKET_COMMON_STOPTRADELANE, HandlePacketAs<HandleCommonStopTradeLane> },
        { FLPACKET_COMMON_SET_WEAPON_GROUP,
          HandlePacketAs<ForwardData<CSetWeaponGroupPacket, &IClient::SendCommonSetWeaponGroup>> },
        { FLPACKET_COMMON_PLAYER_TRADE, HandlePacketAs<HandleCommonPlayerTrade> },
        { FLPACKET_COMMON_SET_VISITED_STATE,
          HandlePacketAs<ForwardData<CSetVisitedStatePacket, &IClient::SendCommonSetVisitedState>> },
        { FLPACKET_COMMON_JETTISONCARGO,
          HandlePacketAs<ForwardInfo<CJettisonCargoPacket, JettisonCargoInfo, &IClient::SendCommonJettisonCargo>> },
        { FLPACKET_COMMON_ACTIVATETHRUSTERS,
          HandlePacketAs<ForwardInfo<CActivateThrustersPacket, ActivateThrustersInfo, &IClient::SendCommonActivateThrusters>> },
        { FLPACKET_COMMON_REQUEST_BEST_PATH,
          HandlePacketAs<ForwardData<CRequestBestPathPacket, &IClient::SendCommonRequestBestPath>> },
        { FLPACKET_COMMON_REQUEST_GROUP_POSITIONS,
          HandlePacketAs<ForwardData<CRequestGroupPositionsPacket, &IClient::SendCommonRequestGroupPositions>> },
        { FLPACKET_COMMON_REQUEST_PLAYER_STATS,
          HandlePacketAs<ForwardData<CRequestPlayerStatsPacket, &IClient::SendCommonRequestPlayerStats>> },
        { FLPACKET_COMMON_SET_MISSION_LOG,
          HandlePacketAs<ForwardData<CSetMissionLogPacket, &IClient::SendCommonSetMissionLog>> },
        { FLPACKET_COMMON_REQUEST_RANK_LEVEL,
          HandlePacketAs<ForwardData<CRequestRankLevelPacket, &IClient::SendCommonRequestRankLevel>> },
        { FLPACKET_COMMON_POP_UP_DIALOG, HandlePacketAs<HandleCommonPopUpDialog> },
        { FLPACKET_COMMON_SET_INTERFACE_STATE,
          HandlePacketAs<ForwardData<CSetInterfaceStatePacket, &IClient::SendCommonSetInterfaceState>> },
        { FLPACKET_COMMON_TRACTOROBJECTS,
          HandlePacketAs<ForwardInfo<CTractorObjectsPacket, TractorObjectsInfo, &IClient::SendCommonTractorObjects>> },
    };

    const PacketHandler<IClient*> SERVER_PACKET_HANDLERS[] = {
        { FLPACKET_SERVER_CONNECTRESPONSE, HandlePacketAs<HandleServerConnectResponse> },
        { FLPACKET_SERVER_LOGINRESPONSE,
          HandlePacketAs<ForwardValue<CLoginResponsePacket, &IClient::SendServerLoginResponse>> },
        { FLPACKET_SERVER_CHARACTERINFO, HandlePacketAs<HandleServerCharacterInfo> },
        { FLPACKET_SERVER_CREATESHIP, HandlePacketAs<HandleServerCreateShip> },
        { FLPACKET_SERVER_DAMAGEOBJECT, HandlePacketAs<HandleServerDamageObject> },
        { FLPACKET_SERVER_DESTROYOBJECT, HandlePacketAs<HandleServerDestroyObject> },
        { FLPACKET_SERVER_LAUNCH, HandlePacketAs<HandleServerLaunch> },
        { FLPACKET_SERVER_CHARSELECTVERIFIED, HandlePacketAs<HandleServerCharSelectVerified> },
        { FLPACKET_SERVER_ACTIVATEOBJECT, HandlePacketAs<HandleServerActivateObject> },
        { FLPACKET_SERVER_LAND, HandlePacketAs<HandleServerLand> },
        { FLPACKET_SERVER_SETSTARTROOM,
          HandlePacketAs<ForwardPair<CServerSetStartRoomPacket, &IClient::SendServerSetStartRoom>> },
        { FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST,
          HandlePacketAs<ForwardValue<CServerGFCompleteNewsBroadcastListPacket, &IClient::SendServerGFCompleteNewsBroadcastList>> },
        { FLPACKET_SERVER_GFCOMPLETECHARLIST,
          HandlePacketAs<ForwardValue<CServerGFCompleteCharListPacket, &IClient::SendServerGFCompleteCharList>> },
        { FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST,
          HandlePacketAs<ForwardValue<CServerGFCompleteMissionComputerListPacket, &IClient::SendServerGFCompleteMissionComputerList>> },
        { FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST,
          HandlePacketAs<ForwardValue<CServerGFCompleteScriptBehaviorListPacket, &IClient::SendServerGFCompleteScriptBehaviorList>> },
        { FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST,
          HandlePacketAs<ForwardValue<CServerGFCompleteAmbientScriptListPacket, &IClient::SendServerGFCompleteAmbientScriptList>> },
        { FLPACKET_SERVER_GFDESTROYNEWSBROADCAST,
          HandlePacketAs<ForwardPair<CServerGFDestroyNewsBroadcastPacket, &IClient::SendServerGFDestroyNewsBroadcast>> },
        { FLPACKET_SERVER_GFDESTROYCHARACTER,
          HandlePacketAs<ForwardPair<CServerGFDestroyCharacterPacket, &IClient::SendServerGFDestroyCharacter>> },
        { FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER,
          HandlePacketAs<ForwardPair<CServerGFDestroyMissionComputerPacket, &IClient::SendServerGFDestroyMissionComputer>> },
        { FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR,
          HandlePacketAs<ForwardPair<CServerGFDestroyScriptBehaviorPacket, &IClient::SendServerGFDestroyScriptBehavior>> },
        { FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT,
          HandlePacketAs<ForwardPair<CServerGFDestroyAmbientScriptPacket, &IClient::SendServerGFDestroyAmbientScript>> },
        { FLPACKET_SERVER_GFSCRIPTBEHAVIOR,
          HandlePacketAs<ForwardBlock<CServerGFScriptBehaviorPacket, &IClient::SendServerGFScriptBehavior>> },
        { FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER,
          HandlePacketAs<ForwardBlock<CServerGFUpdateMissionComputerPacket, &IClient::SendServerGFUpdateMissionComputer>> },
        { FLPACKET_SERVER_GFUPDATENEWSBROADCAST,
          HandlePacketAs<ForwardBlock<CServerGFUpdateNewsBroadcastPacket, &IClient::SendServerGFUpdateNewsBroadcast>> },
        { FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT,
          HandlePacketAs<ForwardBlock<CServerGFUpdateAmbientScriptPacket, &IClient::SendServerGFUpdateAmbientScript>> },
        { FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE,
          HandlePacketAs<ForwardBlock<CServerGFMissionVendorAcceptancePacket, &IClient::SendServerGFMissionVendorAcceptance>> },
        { FLPACKET_SERVER_SYSTEM_SWITCH_OUT, HandlePacketAs<HandleServerSystemSwitchOut> },
        { FLPACKET_SERVER_SYSTEM_SWITCH_IN, HandlePacketAs<HandleServerSystemSwitchIn> },
        { FLPACKET_SERVER_SETSHIPARCH,
          HandlePacketAs<ForwardValue<CSetShipArchPacket, &IClient::SendServerSetShipArch>> },
        { FLPACKET_SERVER_SETEQUIPMENT, HandlePacketAs<HandleServerSetEquipment> },
        { FLPACKET_SERVER_SETCARGO, HandlePacketAs<HandleServerSetCargo> },
        { FLPACKET_SERVER_GFUPDATECHAR,
          HandlePacketAs<ForwardBlock<CServerGFUpdateCharPacket, &IClient::SendServerGFUpdateChar>> },
        { FLPACKET_SERVER_REQUESTCREATESHIPRESP, HandlePacketAs<HandleServerRequestCreateShipResp> },
        { FLPACKET_SERVER_CREATELOOT, HandlePacketAs<HandleServerCreateLoot> },
        { FLPACKET_SERVER_SETREPUTATION, HandlePacketAs<HandleServerSetReputation> },
        { FLPACKET_SERVER_ADJUSTATTITUDE, HandlePacketAs<HandleServerAdjustAttitude> },
        { FLPACKET_SERVER_SETGROUPFEELINGS, HandlePacketAs<HandleServerSetGroupFeelings> },
        { FLPACKET_SERVER_CREATEMINE, HandlePacketAs<HandleServerCreateMine> },
        { FLPACKET_SERVER_CREATECOUNTER, HandlePacketAs<HandleServerCreateCounter> },
        { FLPACKET_SERVER_SETADDITEM, HandlePacketAs<HandleServerSetAddItem> },
        { FLPACKET_SERVER_SETREMOVEITEM, HandlePacketAs<HandleServerSetRemoveItem> },
        { FLPACKET_SERVER_SETCASH,
          HandlePacketAs<ForwardValue<CServerSetCashPacket, &IClient::SendServerSetCash>> },
        { FLPACKET_SERVER_EXPLODEASTEROIDMINE, HandlePacketAs<HandleServerExplodeAsteroidMine> },
        { FLPACKET_SERVER_REQUESTSPACESCRIPT, HandlePacketAs<HandleServerRequestSpaceScript> },
        { FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE, HandlePacketAs<HandleServerSetMissionObjectiveState> },
        { FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE, HandlePacketAs<HandleServerReplaceMissionObjective> },
        { FLPACKET_SERVER_SETMISSIONOBJECTIVES, HandlePacketAs<HandleServerSetMissionObjectives> },
        { FLPACKET_SERVER_CREATEGUIDED, HandlePacketAs<HandleServerCreateGuided> },
        { FLPACKET_SERVER_ITEMTRACTORED, HandlePacketAs<HandleServerItemTractored> },
        { FLPACKET_SERVER_SCANNOTIFY,
          HandlePacketAs<ForwardPair<CServerScanNotifyPacket, &IClient::SendServerScanNotify>> },
        { FLPACKET_SERVER_REPAIROBJECT, HandlePacketAs<HandleServerRepairObject> },
        { FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE, HandlePacketAs<HandleServerRemoteObjectCargoUpdate> },
        { FLPACKET_SERVER_SETNUMKILLS,
          HandlePacketAs<ForwardValue<CServerSetNumKillsPacket, &IClient::SendServerSetNumKills>> },
        { FLPACKET_SERVER_SETMISSIONSUCCESSES,
          HandlePacketAs<ForwardValue<CServerSetMissionSuccessesPacket, &IClient::SendServerSetMissionSuccesses>> },
        { FLPACKET_SERVER_SETMISSIONFAILURES,
          HandlePacketAs<ForwardValue<CServerSetMissionFailuresPacket, &IClient::SendServerSetMissionFailures>> },
        { FLPACKET_SERVER_BURNFUSE, HandlePacketAs<HandleServerBurnFuse> },
        { FLPACKET_SERVER_CREATESOLAR, HandlePacketAs<HandleServerCreateSolar> },
        { FLPACKET_SERVER_SET_STORY_CUE,
          HandlePacketAs<ForwardValue<CServerSetStoryCuePacket, &IClient::SendServerSetStoryCue>> },
        { FLPACKET_SERVER_REQUEST_RETURNED, HandlePacketAs<HandleServerRequestReturned> },
        { FLPACKET_SERVER_SET_MISSION_MESSAGE, HandlePacketAs<HandleServerSetMissionMessage> },
        { FLPACKET_SERVER_MARKOBJ, HandlePacketAs<HandleServerMarkObj> },
        { FLPACKET_SERVER_CFGINTERFACENOTIFICATION, HandlePacketAs<HandleServerCfgInterfaceNotification> },
        { FLPACKET_SERVER_SETCOLLISIONGROUPS, HandlePacketAs<HandleServerSetCollisionGroups> },
        { FLPACKET_SERVER_SETHULLSTATUS,
          HandlePacketAs<ForwardValue<CSetHullStatusPacket, &IClient::SendServerSetHullStatus>> },
        { FLPACKET_SERVER_SETGUIDEDTARGET, HandlePacketAs<HandleServerSetGuidedTarget> },
        { FLPACKET_SERVER_SET_CAMERA, HandlePacketAs<HandleServerSetCamera> },
        { FLPACKET_SERVER_REVERT_CAMERA, HandlePacketAs<ForwardNothing<&IClient::SendServerRevertCamera>> },
        { FLPACKET_SERVER_LOADHINT, HandlePacketAs<HandleServerLoadHint> },
        { FLPACKET_SERVER_SETDIRECTIVE, HandlePacketAs<HandleServerSetDirective> },
        { FLPACKET_SERVER_SENDCOMM, HandlePacketAs<HandleServerSendComm> },
        { FLPACKET_SERVER_USE_ITEM, HandlePacketAs<HandleServerUseItem> },
        { FLPACKET_SERVER_PLAYERLIST, HandlePacketAs<HandleServerPlayerList> },
        { FLPACKET_SERVER_FORMATION_UPDATE, HandlePacketAs<HandleServerFormationUpdate> },
        { FLPACKET_SERVER_MISCOBJUPDATE, HandlePacketAs<HandleServerMiscObjUpdate> },
        { FLPACKET_SERVER_OBJECTCARGOUPDATE, HandlePacketAs<HandleServerObjectCargoUpdate> },
        { FLPACKET_SERVER_SENDNNMESSAGE,
          HandlePacketAs<ForwardValue<CServerSendNNMessagePacket, &IClient::SendServerSendNNMessage>> },
        { FLPACKET_SERVER_SET_MUSIC, HandlePacketAs<HandleServerSetMusic> },
        { FLPACKET_SERVER_CANCEL_MUSIC, HandlePacketAs<ForwardNothing<&IClient::SendServerCancelMusic>> },
        { FLPACKET_SERVER_PLAY_SOUND_EFFECT,
          HandlePacketAs<ForwardValue<CServerPlaySoundEffectPacket, &IClient::SendServerPlaySoundEffect>> },
        { FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY,
          HandlePacketAs<ForwardValue<CServerGFMissionVendorWhyEmptyPacket, &IClient::SendServerGFMissionVendorWhyEmpty>> },
        { FLPACKET_SERVER_MISSIONSAVEA,
          HandlePacketAs<ForwardValue<CServerMissionSaveAPacket, &IClient::SendServerMissionSaveA>> },
    };

    void RPCHandleIncomingPacket(CDAPacket* packet)
    {
        const unsigned int channel = packet->GetChannel();
        if (channel == PACKET_CHANNEL_COMMON)
        {
            DispatchPacket(COMMON_PACKET_HANDLERS, packet, s_GameClient);
        }
        else if (channel == PACKET_CHANNEL_SERVER)
        {
            DispatchPacket(SERVER_PACKET_HANDLERS, packet, s_GameClient);
        }
    }
} // namespace

// Releases the packet, also when its opcode is unknown.
// Retail: 0x06bd1260
void IServerImpl::HandlePacket(CDAPacket* packet)
{
    RPCHandleIncomingPacket(packet);
    packet->Release();
}
