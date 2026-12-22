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
    bool RPCServerHandleCharacterInfo(const CDAPacket* packet, IClient* client,
        unsigned int clientID)
    {
        const CDAPCharacterInfo* typed =
            static_cast<const CDAPCharacterInfo*>(packet);
        CharacterSet set;
        for (const RPCServerCharacterRecord& record : typed->Records)
        {
            CharacterSet::CharacterInfo* info = new (std::nothrow) CharacterSet::CharacterInfo();
            // Without memory the entry is left out; the game reads every entry of the set.
            if (info != nullptr)
            {
                record.FillInfo(info);
                set.Characters.Append(info);
            }
        }
        set.SaveFailureCount = typed->SaveFailureCount;
        client->SendServerCharacterInfo(clientID, set);
        return true;
    }
} // namespace

// Retail: 0x06bd4750
bool IServerImpl::HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, unsigned int clientID)
{
    return RPCServerHandleCharacterInfo(reinterpret_cast<const CDAPacket*>(packet), client, clientID);
}

// Retail: 0x06bd5030
bool IServerImpl::HandleDamageObject(CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID)
{
    if (packet == nullptr)
    {
        return false;
    }
    const CDAPDamageSpaceObj* typed =
        reinterpret_cast<const CDAPDamageSpaceObj*>(packet);
    DamageList local;
    local = typed->Damage;
    client->SendServerDamageObject(clientID, typed->ObjectID, local);
    return true;
}

// Helpers local to this file.
namespace
{
    void HandleServerCreateShip(const CServerCreateShipPacket* typed, IClient* client)
    {
        // Unflatten does not test the size of the block. A packet whose block is too short for
        // its FmtStr is dropped. A block of 0 bytes means no name.
        if (!SinglePlayer() &&
            ((typed->NameASize != 0 && !RPCFlatFmtStrFits(typed->NameA.get(), typed->NameASize)) ||
             (typed->NameBSize != 0 && !RPCFlatFmtStrFits(typed->NameB.get(), typed->NameBSize))))
        {
            return;
        }
        CShipCreateInfo createInfo;
        RPCServerCreateObjectRead(&typed->Object, &createInfo);
        createInfo.UsingTradelane = typed->UsingTradelane != 0;
        createInfo.OwnerPlayer = typed->OwnerPlayer;
        createInfo.GroupID = (unsigned int)typed->GroupID;
        createInfo.GroupNameID = (unsigned int)typed->GroupNameID;
        createInfo.ReputationRank = (unsigned int)typed->ReputationRank;
        BitCopy(createInfo.Throttle, typed->Throttle);
        createInfo.AngularVelocity = typed->AngularVelocity;
        createInfo.Velocity = typed->Velocity;
        createInfo.MarkedBy = typed->MarkedBy != 0;
        if (!SinglePlayer())
        {
            FmtStr nameA;
            FmtStr nameB;
            nameA.Unflatten(typed->NameASize != 0 ? typed->NameA.get() : nullptr, typed->NameASize);
            nameB.Unflatten(typed->NameBSize != 0 ? typed->NameB.get() : nullptr, typed->NameBSize);
            const int& group = typed->Object.VibeGroupID;
            Reputation::Vibe::EnsureExists(group);
            Reputation::Vibe::SetName(group, nameA, nameB, typed->DisplayName.get());
            Reputation::Vibe::SetAffiliation(group, typed->Affiliation, false);
            Reputation::Vibe::SetAttitudeTowardsPlayer(group, typed->Attitude);
        }
        client->SendServerCreateShip(LOCAL_CLIENT_ID, createInfo);
    }

    void HandleServerCreateLoot(const CServerCreateLootPacket* typed, IClient* client)
    {
        // An empty list makes no call. The decoder allows at most 255 records, so the byte is
        // enough.
        const std::list<RPCServerLootRecord>& loot = typed->Loot;
        if (loot.size() == 0)
        {
            return;
        }
        const unsigned char count = (unsigned char)loot.size();
        ServerCreateLootRequest request;
        request.Count = count;
        request.OwnerID = typed->OwnerID;
        request.Kind = (LootCreateKind)typed->Kind;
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

    void HandleServerSetReputation(const CServerSetReputationPacket* typed, IClient* client)
    {
        ServerSetReputationInfo info;
        info.Rank = 0;
        for (unsigned int index = 0; index < sizeof(info.DisplayName) / sizeof(info.DisplayName[0]); ++index)
        {
            info.DisplayName[index] = L'\0';
        }
        info.VibeHandle = (int)typed->Target;
        info.Affiliation = typed->Affiliation;
        BitCopy(info.Attitude, typed->Attitude);
        info.NameA.Unflatten(typed->NameA.Data.get(), typed->NameA.Size);
        info.NameB.Unflatten(typed->NameB.Data.get(), typed->NameB.Size);
        if (typed->DisplayName != nullptr)
        {
            wcsncpy_s(info.DisplayName, typed->DisplayName.get(), _TRUNCATE);
        }
        std::vector< ::Reputation::Relation> relations(typed->Relations.begin(), typed->Relations.end());
        info.RelationCount = (unsigned char)relations.size();
        info.Relations = relations.empty() ? nullptr : relations.data();
        client->SendServerSetReputation(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSetGroupFeelings(const CServerSetGroupFeelingsPacket* typed, IClient* client)
    {
        // The decoder allows at most 16 bytes, the size of Name.
        ServerSetGroupFeelingsInfo info;
        std::memset(info.Name, 0, sizeof(info.Name));
        std::strncpy(info.Name, typed->Name.data(), typed->Name.size());
        std::vector< ::Reputation::Relation> relations(typed->Relations.begin(), typed->Relations.end());
        info.RelationCount = (unsigned char)relations.size();
        info.Relations = relations.empty() ? nullptr : relations.data();
        client->SendServerSetGroupFeelings(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSetAddItem(const CServerSetAddItemPacket* typed, IClient* client)
    {
        EquipDesc desc;
        desc.SetArchID(typed->ArchID);
        desc.SetID((unsigned short)typed->ID);
        desc.SetCount(typed->Count);
        desc.SetStatus(typed->Health);
        desc.SetEquipped(typed->Equipped);
        BitCopy(desc.Mission, typed->Mission);
        if (typed->HardpointSize != 0)
        {
            CacheString interned;
            interned.Value = StringAlloc(typed->Hardpoint.get(), false);
            desc.SetHardpoint(interned);
        }
        else
        {
            desc.MakeInternal();
        }
        client->SendServerSetAddItem(LOCAL_CLIENT_ID, (int)typed->AddResult, desc);
    }

    void HandleServerRequestSpaceScript(const CServerRequestSpaceScriptPacket* typed,
                                        IClient* client)
    {
        // The position and the camera mode are not in the packet. The decoder makes sure that the
        // name ends within REQUEST_SPACE_SCRIPT_NAME_SIZE bytes. An empty name counts as a
        // missing script.
        ServerRequestSpaceScriptInfo info;
        info.ObjectID = typed->ObjectID;
        info.Position = {0.0f, 0.0f, 0.0f};
        info.CameraMode = REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
        info.Name[0] = '\0';
        if (!typed->Name.empty())
        {
            unsigned int i = 0;
            do
            {
                info.Name[i] = typed->Name[i];
            } while (typed->Name[i++] != '\0');
        }
        client->SendServerRequestSpaceScript(LOCAL_CLIENT_ID, info);
    }

    void HandleServerSetMissionObjectives(const CServerSetMissionObjectivesPacket* typed,
                                          IClient* client)
    {
        // The number of records is Count; the decoder refuses anything else. Without memory for
        // the entries the packet is dropped.
        // Unflatten does not test the size of the block, so a packet with a block that is too
        // short for its FmtStr is dropped too.
        if (!RPCFlatFmtStrFits(typed->Title.Data.get(), typed->Title.Size) ||
            !RPCFlatFmtStrFits(typed->Description.Data.get(), typed->Description.Size))
        {
            return;
        }
        bool textsFit = true;
        for (const RPCServerMissionObjectiveRecord& record : typed->Objectives)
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
        info.MissionID = typed->MissionID;
        info.Entries = nullptr;
        info.Title.Unflatten(typed->Title.Data.get(), typed->Title.Size);
        info.Description.Unflatten(typed->Description.Data.get(), typed->Description.Size);
        info.MissionType = (unsigned char)typed->MissionType;
        info.Count = typed->Count;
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
                const RPCServerMissionObjectiveRecord* record = typed->ObjectiveAt(index);
                info.Entries[index].State = record->State;
                info.Entries[index].Text.Unflatten(record->Data.get(), record->Size);
            }
        }
        client->SendServerSetMissionObjectives(LOCAL_CLIENT_ID, info);
    }

    void HandleServerCreateSolar(const CServerCreateSolarPacket* typed, IClient* client)
    {
        // Unflatten does not test the size of the block. A packet whose block is too short for
        // its FmtStr is dropped.
        if (!SinglePlayer() && (!RPCFlatFmtStrFits(typed->NameA.get(), typed->NameASize) ||
                                !RPCFlatFmtStrFits(typed->NameB.get(), typed->NameBSize)))
        {
            return;
        }
        CSolarCreateInfo createInfo;
        RPCServerCreateObjectRead(&typed->Object, &createInfo);
        createInfo.Destructible = typed->Destructible != 0;
        createInfo.MarkedBy = typed->MarkedBy != 0;
        if (!SinglePlayer())
        {
            FmtStr nameA;
            FmtStr nameB;
            nameA.Unflatten(typed->NameA.get(), typed->NameASize);
            nameB.Unflatten(typed->NameB.get(), typed->NameBSize);
            Reputation::Vibe::EnsureExists(typed->Object.VibeGroupID);
            Reputation::Vibe::SetName(typed->Object.VibeGroupID, nameA, nameB, nullptr);
            Reputation::Vibe::SetAffiliation(typed->Object.VibeGroupID, typed->Affiliation, false);
            Reputation::Vibe::SetAttitudeTowardsPlayer(typed->Object.VibeGroupID, typed->Attitude);
        }
        client->SendServerCreateSolar(LOCAL_CLIENT_ID, createInfo);
    }

    void HandleServerLoadHint(const CServerLoadHintPacket* typed, IClient* client)
    {
        // Only a costume is rebuilt; any other kind is dropped, and so is a costume with more
        // than COSTUME_ACCESSORY_CAPACITY accessories.
        if (typed->Kind != LOAD_HINT_KIND_COSTUME || typed->Size > sizeof(Costume))
        {
            return;
        }
        CCostumeHint* hint = new (std::nothrow) CRPCLocalCostumeHint;
        // Out of memory.
        if (hint == nullptr)
        {
            return;
        }
        hint->UnSerialize(typed->Data.get(), typed->Size);
        if (hint->GetCost().AccessoryCount > COSTUME_ACCESSORY_CAPACITY)
        {
            delete hint;
            return;
        }
        client->SendServerLoadHint(LOCAL_CLIENT_ID, hint);
        delete hint;
    }

    void HandleServerPlayerList(const CServerPlayerListPacket* typed, IClient* client)
    {
        // Any other Kind does nothing.
        if (typed->Kind == PLAYER_LIST_KIND_CLEAR)
        {
            client->SendServerPlayerListClear(LOCAL_CLIENT_ID);
            return;
        }
        if (typed->Kind == PLAYER_LIST_KIND_ENTRY)
        {
            // Without a name the entry is dropped; the game needs one.
            if (!typed->Name.empty())
            {
                client->SendServerPlayerListAdd(LOCAL_CLIENT_ID, typed->Name.data(),
                    typed->PlayerID,
                    typed->AlreadyPresent != 0);
            }
            return;
        }
        if (typed->Kind == PLAYER_LIST_KIND_DROP)
        {
            client->SendServerPlayerListRemove(LOCAL_CLIENT_ID, typed->PlayerID);
        }
    }

    void HandleServerMiscObjUpdate(CServerMiscObjUpdatePacket* typed, IClient* client)
    {
        if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0)
        {
            client->SendServerMiscObjUpdateAffiliation(LOCAL_CLIENT_ID, typed->ObjectID,
                typed->Affiliation);
        }
        const unsigned short snapshot = typed->Flags;
        if ((snapshot & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0)
        {
            if ((snapshot & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0)
            {
                client->SendServerMiscObjUpdatePlayerGroup(LOCAL_CLIENT_ID, typed->PlayerID,
                    typed->GroupID);
            }
            else
            {
                client->SendServerMiscObjUpdateObjectGroup(LOCAL_CLIENT_ID, typed->ObjectID,
                    typed->GroupID);
            }
        }
        if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0)
        {
            client->SendServerMiscObjUpdateMission(LOCAL_CLIENT_ID, typed->MissionID,
                typed->MissionSetBy);
        }
        if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0)
        {
            client->SendServerMiscObjUpdateMotd(LOCAL_CLIENT_ID, typed->Text);
        }
        if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0)
        {
            client->SendServerMiscObjUpdateRank(LOCAL_CLIENT_ID, typed->PlayerID,
                (int)typed->Rank);
        }
        if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0)
        {
            client->SendServerMiscObjUpdateSystem(LOCAL_CLIENT_ID, typed->PlayerID,
                typed->SystemID);
        }
        if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0)
        {
            client->SendServerMiscObjUpdateFormation(LOCAL_CLIENT_ID, typed->IDs);
        }
    }


// The server's packets have no client id; the game gets LOCAL_CLIENT_ID.
void RPCHandleServerPacket(CDAPacket* packet, IClient* client)
{
    unsigned int opcode = packet->GetOpcode();

        switch (opcode)
        {
            case FLPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE):
            {
                // The id that the server gave to this client.
                client->OnConnect(static_cast<const CConnectResponsePacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LOGINRESPONSE):
            {
                client->SendServerLoginResponse(LOCAL_CLIENT_ID,
                    static_cast<const CLoginResponsePacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CHARACTERINFO):
            {
                RPCServerHandleCharacterInfo(packet, client, LOCAL_CLIENT_ID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATESHIP):
                HandleServerCreateShip(static_cast<const CServerCreateShipPacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_DAMAGEOBJECT):
            {
                const CDAPDamageSpaceObj* typed =
                    static_cast<const CDAPDamageSpaceObj*>(packet);
                DamageList local;
                local = typed->Damage;
                client->SendServerDamageObject(LOCAL_CLIENT_ID, typed->ObjectID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_DESTROYOBJECT):
            {
                const CServerDestroyObjectPacket* typed =
                    static_cast<const CServerDestroyObjectPacket*>(packet);
                ServerDestroyObjectInfo info;
                info.ObjectID = typed->ObjectID;
                info.DestroyType = typed->DestroyType;
                client->SendServerDestroyObject(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LAUNCH):
            {
                const CServerLaunchPacket* typed = static_cast<const CServerLaunchPacket*>(packet);
                ServerLaunchInfo info;
                info.ShipID = typed->ShipID;
                info.LaunchObjID = typed->LaunchObjID;
                info.LaunchPosIndex = typed->LaunchPosIndex;
                BitCopy(info.Orientation, typed->Orientation);
                BitCopy(info.Position, typed->Position);
                client->SendServerLaunch(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CHARSELECTVERIFIED):
            {
                // Field_0x04 is not in the packet and stays unset; the game does not read it.
                const CServerCharSelectVerifiedPacket* typed =
                    static_cast<const CServerCharSelectVerifiedPacket*>(packet);
                ServerCharSelectVerifiedInfo info;
                info.VibeHandle = (int)typed->RepInstance;
                BitCopy(info.ServerTime, typed->Time);
                client->SendServerCharSelectVerified(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_ACTIVATEOBJECT):
            {
                const CServerActivateObjectPacket* typed =
                    static_cast<const CServerActivateObjectPacket*>(packet);
                PayloadServerActivateObject info;
                info.ObjectID = typed->ObjectID;
                info.Activate = typed->Activate;
                info.ActivateParam = typed->ActivateParam;
                client->SendServerActivateObject(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LAND):
            {
                const CServerLandPacket* typed = static_cast<const CServerLandPacket*>(packet);
                ServerLandInfo info;
                info.ShipID = typed->First;
                info.DockID = typed->Second;
                info.BaseID = typed->Third;
                client->SendServerLand(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETSTARTROOM):
            {
                const CServerSetStartRoomPacket* typed =
                    static_cast<const CServerSetStartRoomPacket*>(packet);
                client->SendServerSetStartRoom(LOCAL_CLIENT_ID, typed->First, typed->Second);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST):
                client->SendServerGFCompleteNewsBroadcastList(LOCAL_CLIENT_ID,
                    static_cast<CServerGFCompleteNewsBroadcastListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETECHARLIST):
                client->SendServerGFCompleteCharList(LOCAL_CLIENT_ID,
                    static_cast<CServerGFCompleteCharListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST):
                client->SendServerGFCompleteMissionComputerList(LOCAL_CLIENT_ID,
                    static_cast<CServerGFCompleteMissionComputerListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST):
                client->SendServerGFCompleteScriptBehaviorList(LOCAL_CLIENT_ID,
                    static_cast<CServerGFCompleteScriptBehaviorListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST):
                client->SendServerGFCompleteAmbientScriptList(LOCAL_CLIENT_ID,
                    static_cast<CServerGFCompleteAmbientScriptListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST):
            {
                const CServerGFDestroyNewsBroadcastPacket* typed =
                    static_cast<const CServerGFDestroyNewsBroadcastPacket*>(packet);
                client->SendServerGFDestroyNewsBroadcast(LOCAL_CLIENT_ID, typed->First,
                    typed->Second);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYCHARACTER):
            {
                const CServerGFDestroyCharacterPacket* typed =
                    static_cast<const CServerGFDestroyCharacterPacket*>(packet);
                client->SendServerGFDestroyCharacter(LOCAL_CLIENT_ID, typed->First, typed->Second);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER):
            {
                const CServerGFDestroyMissionComputerPacket* typed =
                    static_cast<const CServerGFDestroyMissionComputerPacket*>(packet);
                client->SendServerGFDestroyMissionComputer(LOCAL_CLIENT_ID, typed->First,
                    typed->Second);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR):
            {
                const CServerGFDestroyScriptBehaviorPacket* typed =
                    static_cast<const CServerGFDestroyScriptBehaviorPacket*>(packet);
                client->SendServerGFDestroyScriptBehavior(LOCAL_CLIENT_ID, typed->First,
                    typed->Second);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT):
            {
                const CServerGFDestroyAmbientScriptPacket* typed =
                    static_cast<const CServerGFDestroyAmbientScriptPacket*>(packet);
                client->SendServerGFDestroyAmbientScript(LOCAL_CLIENT_ID, typed->First,
                    typed->Second);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFSCRIPTBEHAVIOR):
            {
                const CServerGFScriptBehaviorPacket* typed =
                    static_cast<const CServerGFScriptBehaviorPacket*>(packet);
                client->SendServerGFScriptBehavior(LOCAL_CLIENT_ID, typed->Data.get(), typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER):
            {
                const CServerGFUpdateMissionComputerPacket* typed =
                    static_cast<const CServerGFUpdateMissionComputerPacket*>(packet);
                client->SendServerGFUpdateMissionComputer(LOCAL_CLIENT_ID, typed->Data.get(),
                    typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATENEWSBROADCAST):
            {
                const CServerGFUpdateNewsBroadcastPacket* typed =
                    static_cast<const CServerGFUpdateNewsBroadcastPacket*>(packet);
                client->SendServerGFUpdateNewsBroadcast(LOCAL_CLIENT_ID, typed->Data.get(), typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT):
            {
                const CServerGFUpdateAmbientScriptPacket* typed =
                    static_cast<const CServerGFUpdateAmbientScriptPacket*>(packet);
                client->SendServerGFUpdateAmbientScript(LOCAL_CLIENT_ID, typed->Data.get(), typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE):
            {
                const CServerGFMissionVendorAcceptancePacket* typed =
                    static_cast<const CServerGFMissionVendorAcceptancePacket*>(packet);
                client->SendServerGFMissionVendorAcceptance(LOCAL_CLIENT_ID, typed->Data.get(),
                    typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_OUT):
            {
                const CServerSystemSwitchOutPacket* typed =
                    static_cast<const CServerSystemSwitchOutPacket*>(packet);
                ServerSystemSwitchOutInfo info;
                info.ShipID = typed->First;
                info.GateID = typed->Second;
                client->SendServerSystemSwitchOut(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_IN):
            {
                const CServerSystemSwitchInPacket* typed =
                    static_cast<const CServerSystemSwitchInPacket*>(packet);
                PayloadServerSystemSwitchIn info;
                BitCopy(info.Position, typed->Position);
                BitCopy(info.Orientation, typed->Orientation);
                info.ShipID = typed->ShipID;
                info.JumpObjTypeBits = typed->JumpObjTypeBits;
                client->SendServerSystemSwitchIn(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETSHIPARCH):
            {
                client->SendServerSetShipArch(LOCAL_CLIENT_ID,
                    static_cast<const CSetShipArchPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETEQUIPMENT):
            {
                EquipDescVector vector;
                RPCServerEquipVectorFromRecords(
                    static_cast<const CServerSetEquipmentPacket*>(packet)->Equipment, &vector);
                client->SendServerSetEquipment(LOCAL_CLIENT_ID, vector);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETCARGO):
            {
                EquipDescVector vector;
                RPCServerEquipVectorFromRecords(
                    static_cast<const CServerSetCargoPacket*>(packet)->Equipment, &vector);
                client->SendServerSetCargo(LOCAL_CLIENT_ID, vector);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATECHAR):
            {
                const CServerGFUpdateCharPacket* typed =
                    static_cast<const CServerGFUpdateCharPacket*>(packet);
                client->SendServerGFUpdateChar(LOCAL_CLIENT_ID, typed->Data.get(), typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUESTCREATESHIPRESP):
            {
                const CServerRequestCreateShipRespPacket* typed =
                    static_cast<const CServerRequestCreateShipRespPacket*>(packet);
                client->SendServerRequestCreateShipResp(LOCAL_CLIENT_ID, typed->Success != 0,
                    typed->ShipID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATELOOT):
                HandleServerCreateLoot(static_cast<const CServerCreateLootPacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_SETREPUTATION):
                HandleServerSetReputation(static_cast<const CServerSetReputationPacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_ADJUSTATTITUDE):
            {
                const CServerAdjustAttitudePacket* typed =
                    static_cast<const CServerAdjustAttitudePacket*>(packet);
                PayloadServerAdjustAttitude local;
                local.VibeHandle = typed->VibeHandle;
                local.Attitude = typed->Attitude;
                client->SendServerAdjustAttitude(LOCAL_CLIENT_ID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETGROUPFEELINGS):
                HandleServerSetGroupFeelings(static_cast<const CServerSetGroupFeelingsPacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_CREATEMINE):
            {
                const CServerCreateMinePacket* typed =
                    static_cast<const CServerCreateMinePacket*>(packet);
                ServerCreateProjectileInfo info;
                info.ObjID = typed->ObjID;
                info.ArchetypeNickname = typed->ArchetypeNickname;
                info.OwnerID = typed->OwnerID;
                info.SubObjID = typed->SubObjID;
                BitCopy(info.Position, typed->Position);
                BitCopy(info.Orientation, typed->Orientation);
                BitCopy(info.Velocity, typed->Velocity);
                BitCopy(info.AngularVelocity, typed->AngularVelocity);
                info.OwnerPlayer = typed->OwnerPlayer;
                client->SendServerCreateMine(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATECOUNTER):
            {
                const CServerCreateCounterPacket* typed =
                    static_cast<const CServerCreateCounterPacket*>(packet);
                ServerCreateProjectileInfo info;
                info.ObjID = typed->ObjID;
                info.ArchetypeNickname = typed->ArchetypeNickname;
                info.OwnerID = typed->OwnerID;
                info.SubObjID = typed->SubObjID;
                BitCopy(info.Position, typed->Position);
                BitCopy(info.Orientation, typed->Orientation);
                BitCopy(info.Velocity, typed->Velocity);
                BitCopy(info.AngularVelocity, typed->AngularVelocity);
                info.OwnerPlayer = typed->OwnerPlayer;
                client->SendServerCreateCounter(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETADDITEM):
                HandleServerSetAddItem(static_cast<const CServerSetAddItemPacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_SETREMOVEITEM):
            {
                const CServerSetRemoveItemPacket* typed =
                    static_cast<const CServerSetRemoveItemPacket*>(packet);
                client->SendServerSetRemoveItem(LOCAL_CLIENT_ID, (int)typed->Third,
                    (unsigned short)typed->First, (int)typed->Second);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETCASH):
            {
                client->SendServerSetCash(LOCAL_CLIENT_ID,
                    (int)static_cast<const CServerSetCashPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_EXPLODEASTEROIDMINE):
            {
                const CServerExplodeAsteroidMinePacket* typed =
                    static_cast<const CServerExplodeAsteroidMinePacket*>(packet);
                MineExplosion info;
                info.MineID = typed->MineID;
                BitCopy(info.Offset, typed->Position);
                client->SendServerExplodeAsteroidMine(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUESTSPACESCRIPT):
                HandleServerRequestSpaceScript(static_cast<const CServerRequestSpaceScriptPacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE):
            {
                const CServerSetMissionObjectiveStatePacket* typed =
                    static_cast<const CServerSetMissionObjectiveStatePacket*>(packet);
                ServerMissionObjectiveStateInfo info;
                info.MissionID = typed->MissionID;
                info.ObjectiveIndex = (unsigned char)typed->ObjectiveIndex;
                info.State = typed->State;
                client->SendServerSetMissionObjectiveState(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE):
            {
                const CServerReplaceMissionObjectivePacket* typed =
                    static_cast<const CServerReplaceMissionObjectivePacket*>(packet);
                // Unflatten does not test the size of the block. A packet whose block is too
                // short for its FmtStr is dropped.
                if (!RPCFlatFmtStrFits(typed->TextData.get(), typed->TextSize))
                    break;
                ServerReplaceMissionObjectiveInfo info;
                info.MissionID = typed->MissionID;
                info.ObjectiveType = 0;
                info.ObjectiveIndex = (unsigned char)typed->ObjectiveIndex;
                info.Text.Unflatten(typed->TextData.get(), typed->TextSize);
                client->SendServerReplaceMissionObjective(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVES):
                HandleServerSetMissionObjectives(static_cast<const CServerSetMissionObjectivesPacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_CREATEGUIDED):
            {
                // OwnerPlayer is not in the packet; the decoder sets it to 0.
                const CServerCreateGuidedPacket* typed =
                    static_cast<const CServerCreateGuidedPacket*>(packet);
                ServerCreateGuidedInfo info;
                info.ObjID = typed->ObjID;
                BitCopy(info.Position, typed->Position);
                BitCopy(info.Orientation, typed->Orientation);
                info.TargetID = typed->TargetID;
                info.TargetSubObjID = typed->TargetSubObjID;
                info.ArchetypeNickname = typed->ArchetypeNickname;
                info.OwnerPlayer = typed->OwnerPlayer;
                info.OwnerID = typed->OwnerID;
                info.SubObjID = typed->SubObjID;
                client->SendServerCreateGuided(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_ITEMTRACTORED):
            {
                const CServerItemTractoredPacket* typed =
                    static_cast<const CServerItemTractoredPacket*>(packet);
                PayloadServerItemTractored info;
                info.LootID = typed->LootID;
                info.ShipID = typed->ShipID;
                info.TractorEquipID = typed->TractorEquipID;
                info.UnitsTaken = typed->UnitsTaken;
                client->SendServerItemTractored(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SCANNOTIFY):
            {
                const CServerScanNotifyPacket* typed = static_cast<const CServerScanNotifyPacket*>(packet);
                client->SendServerScanNotify(LOCAL_CLIENT_ID, typed->First, typed->Second);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REPAIROBJECT):
            {
                const CServerRepairObjectPacket* typed =
                    static_cast<const CServerRepairObjectPacket*>(packet);
                ServerRepairObjectInfo info;
                info.ObjectID = typed->ObjectID;
                info.EquipID = (unsigned short)typed->EquipID;
                info.Points = (unsigned int)typed->Points;
                client->SendServerRepairObject(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE):
            {
                const CServerRemoteObjectCargoUpdatePacket* typed =
                    static_cast<const CServerRemoteObjectCargoUpdatePacket*>(packet);
                EquipDescVector vector;
                RPCServerEquipVectorFromRecords(typed->Equipment, &vector);
                client->SendServerRemoteObjectCargoUpdate(LOCAL_CLIENT_ID, typed->ObjectID, vector, typed->Flag);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETNUMKILLS):
            {
                client->SendServerSetNumKills(LOCAL_CLIENT_ID,
                    (int)static_cast<const CServerSetNumKillsPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONSUCCESSES):
            {
                client->SendServerSetMissionSuccesses(LOCAL_CLIENT_ID,
                    (int)static_cast<const CServerSetMissionSuccessesPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONFAILURES):
            {
                client->SendServerSetMissionFailures(LOCAL_CLIENT_ID,
                    (int)static_cast<CServerSetMissionFailuresPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_BURNFUSE):
            {
                const CServerBurnFusePacket* typed = static_cast<CServerBurnFusePacket*>(packet);
                ServerBurnFuseInfo info = {};
                info.SourceID = typed->SourceID;
                info.ObjectID = typed->ObjectID;
                info.FuseID = typed->FuseID;
                info.SubObjID = typed->SubObjID;
                BitCopy(info.AtT, typed->AtT);
                BitCopy(info.Lifetime, typed->Lifetime);
                info.Lit = typed->Lit;
                client->SendServerBurnFuse(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATESOLAR):
                HandleServerCreateSolar(static_cast<const CServerCreateSolarPacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_SET_STORY_CUE):
            {
                unsigned int cueID = static_cast<CServerSetStoryCuePacket*>(packet)->Value;
                client->SendServerSetStoryCue(LOCAL_CLIENT_ID, cueID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUEST_RETURNED):
            {
                const CServerRequestReturnedPacket* typed =
                    static_cast<CServerRequestReturnedPacket*>(packet);
                client->SendServerRequestReturned(LOCAL_CLIENT_ID, typed->ObjectID,
                    (int)typed->RequestType,
                    (int)(signed char)typed->Response,
                    (int)(signed char)typed->DockPort);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_MISSION_MESSAGE):
            {
                CServerSetMissionMessagePacket* typed = static_cast<CServerSetMissionMessagePacket*>(packet);
                // Unflatten does not test the size of the block. A packet whose block is too
                // short for its FmtStr is dropped.
                if (!RPCFlatFmtStrFits(typed->TextData.get(), typed->TextSize))
                    break;
                SetMissionMessageInfo info;
                info.Text.Unflatten(typed->TextData.get(), typed->TextSize);
                info.Type = typed->Type;
                client->SendServerSetMissionMessage(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MARKOBJ):
            {
                const CServerMarkObjPacket* typed = static_cast<CServerMarkObjPacket*>(packet);
                client->SendServerMarkObj(LOCAL_CLIENT_ID, typed->ObjectID, (MarkObjMode)typed->MarkType);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CFGINTERFACENOTIFICATION):
            {
                const CServerCfgInterfaceNotificationPacket* typed =
                    static_cast<CServerCfgInterfaceNotificationPacket*>(packet);
                PayloadServerCfgInterfaceNotification info = {};
                info.NotifType = typed->NotifType;
                info.Param = typed->Param;
                info.Enable = (unsigned char)(typed->Enable != 0 ? 1 : 0);
                client->SendServerCfgInterfaceNotification(LOCAL_CLIENT_ID, info);
                break;
            }
                        case FLPacketOpcode(FLPACKET_SERVER_SETCOLLISIONGROUPS):
            {
                CServerSetCollisionGroupsPacket* typed =
                    static_cast<CServerSetCollisionGroupsPacket*>(packet);
                client->SendServerSetCollisionGroups(LOCAL_CLIENT_ID, typed->Groups);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETHULLSTATUS):
            {
                client->SendServerSetHullStatus(LOCAL_CLIENT_ID,
                    static_cast<CSetHullStatusPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETGUIDEDTARGET):
            {
                const CServerSetGuidedTargetPacket* typed =
                    static_cast<CServerSetGuidedTargetPacket*>(packet);
                client->SendServerSetGuidedTarget(LOCAL_CLIENT_ID, typed->GuidedID, typed->TargetID,
                    typed->TargetSubObjID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_CAMERA):
            {
                const CServerSetCameraPacket* typed = static_cast<CServerSetCameraPacket*>(packet);
                PayloadServerSetCamera info;
                info.Position = typed->Position;
                info.Orient = typed->Orientation;
                info.Fov = typed->Fov;
                info.Aspect = typed->Aspect;
                client->SendServerSetCamera(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REVERT_CAMERA):
            {
                client->SendServerRevertCamera(LOCAL_CLIENT_ID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LOADHINT):
                HandleServerLoadHint(static_cast<const CServerLoadHintPacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_SETDIRECTIVE):
            {
                CServerSetDirectivePacket* typed = static_cast<CServerSetDirectivePacket*>(packet);
                PayloadServerSetDirective info;
                BitCopy(info, typed->Directive);
                client->SendServerSetDirective(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SENDCOMM):
            {
                CServerSendCommPacket* typed = static_cast<CServerSendCommPacket*>(packet);
                client->SendServerSendComm(LOCAL_CLIENT_ID, typed->SenderID, typed->ReceiverID,
                    typed->VoiceID, typed->Body, typed->CaptionIDs, typed->TextIDs.data(),
                    (int)typed->TextIDs.size(), typed->PermutationIDs, typed->Duration, false);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_USE_ITEM):
            {
                const CServerUseItemPacket* typed = static_cast<CServerUseItemPacket*>(packet);
                PayloadServerUseItem info;
                info.ObjectID = typed->ObjectID;
                info.EquipID = typed->EquipID;
                info.Count = typed->Count;
                client->SendServerUseItem(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST):
                HandleServerPlayerList(static_cast<const CServerPlayerListPacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_FORMATION_UPDATE):
            {
                const CServerFormationUpdatePacket* typed =
                    static_cast<CServerFormationUpdatePacket*>(packet);
                client->SendServerFormationUpdate(LOCAL_CLIENT_ID, typed->LeaderID, typed->Offset);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE):
                HandleServerMiscObjUpdate(static_cast<CServerMiscObjUpdatePacket*>(packet), client);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_OBJECTCARGOUPDATE):
            {
                const CServerObjectCargoUpdatePacket* typed =
                    static_cast<CServerObjectCargoUpdatePacket*>(packet);
                EquipDesc desc;
                desc.SetID(typed->EquipID);
                desc.SetArchID(typed->ArchID);
                desc.SetCount((int)typed->Count);
                desc.SetStatus(typed->Status);
                desc.MakeInternal();
                desc.SetEquipped(0);
                desc.Mission = (typed->Mission != 0);
                client->SendServerObjectCargoUpdate(LOCAL_CLIENT_ID, typed->ObjectID, desc);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SENDNNMESSAGE):
            {
                client->SendServerSendNNMessage(LOCAL_CLIENT_ID,
                    static_cast<CServerSendNNMessagePacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_MUSIC):
            {
                const CServerSetMusicPacket* typed = static_cast<CServerSetMusicPacket*>(packet);
                client->SendServerSetMusic(LOCAL_CLIENT_ID, typed->SpaceMusic, typed->DangerMusic,
                    typed->BattleMusic,
                    typed->OverrideMusic, typed->NoLoop != 0, typed->Fade);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CANCEL_MUSIC):
            {
                client->SendServerCancelMusic(LOCAL_CLIENT_ID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_PLAY_SOUND_EFFECT):
            {
                client->SendServerPlaySoundEffect(LOCAL_CLIENT_ID,
                    static_cast<CServerPlaySoundEffectPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY):
            {
                client->SendServerGFMissionVendorWhyEmpty(LOCAL_CLIENT_ID, (unsigned int)(
                    static_cast<CServerGFMissionVendorWhyEmptyPacket*>(packet)->Value));
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MISSIONSAVEA):
            {
                client->SendServerMissionSaveA(LOCAL_CLIENT_ID,
                    static_cast<CServerMissionSaveAPacket*>(packet)->Value);
                break;
            }
            default:
                break;
        }

}

void RPCHandlePlayerTrade(const CPlayerTradePacket* wire, IClient* client)
{
    switch (wire->Action)
    {
    case PLAYER_TRADE_INITIATE_TRADE:
        client->SendCommonPlayerTradeInitiateTrade(LOCAL_CLIENT_ID, wire->TargetPlayer);
        break;
    case PLAYER_TRADE_TERMINATE_TRADE:
        client->SendCommonPlayerTradeTerminateTrade(LOCAL_CLIENT_ID, wire->Reason);
        break;
    case PLAYER_TRADE_SET_TRADE_MONEY:
        client->SendCommonPlayerTradeSetTradeMoney(LOCAL_CLIENT_ID, wire->TargetPlayer,
            (unsigned long)wire->Money);
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP:
    {
        EquipDesc equip;
        equip.SetArchID(wire->EquipArchID);
        equip.SetCount(wire->EquipCount);
        equip.SetStatus(wire->EquipHealth);
        equip.SetID(wire->EquipID);
        client->SendCommonPlayerTradeAddTradeEquip(LOCAL_CLIENT_ID, wire->TargetPlayer, equip);
        break;
    }
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
    {
        EquipDesc equip;
        equip.SetArchID(wire->EquipArchID);
        equip.SetCount(wire->EquipCount);
        equip.SetID(wire->EquipID);
        client->SendCommonPlayerTradeDelTradeEquip(LOCAL_CLIENT_ID, wire->TargetPlayer, equip);
        break;
    }
    case PLAYER_TRADE_REQUEST_TRADE:
        client->SendCommonPlayerTradeRequestTrade(LOCAL_CLIENT_ID, wire->TargetPlayer);
        break;
    case PLAYER_TRADE_ACCEPT_TRADE:
        client->SendCommonPlayerTradeAcceptTrade(LOCAL_CLIENT_ID, wire->TargetPlayer,
            wire->Accepted != 0);
        break;
    case PLAYER_TRADE_STOP_TRADE_REQUEST:
        client->SendCommonPlayerTradeStopTradeRequest(LOCAL_CLIENT_ID, wire->TargetPlayer);
        break;
    default:
        break;
    }
}

void RPCHandleCommonPacket(CDAPacket* packet, IClient* client)
{
    unsigned int opcode = packet->GetOpcode();

    switch (opcode)
    {
    case FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT):
    {
        const CUpdateObjectPacket* wire = static_cast<const CUpdateObjectPacket*>(packet);
        CommonUpdateObjectInfo info;
        info.ObjectID = wire->ObjectID;
        info.Orientation = wire->Orientation;
        info.Position = wire->Position;
        info.Timestamp = wire->UpdateTime;
        info.Throttle = wire->Throttle;
        info.State = wire->State;
        client->SendCommonUpdateObject(LOCAL_CLIENT_ID, info);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON):
    {
        const CFireWeaponPacket* wire = static_cast<const CFireWeaponPacket*>(packet);
        FireWeaponInfo info;
        wire->GetInfo(info);
        client->SendCommonFireWeapon(LOCAL_CLIENT_ID, info);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_SETTARGET):
    {
        const CSetTargetPacket* wire = static_cast<const CSetTargetPacket*>(packet);
        SetTargetInfo info;
        wire->GetInfo(info);
        client->SendCommonSetTarget(LOCAL_CLIENT_ID, info);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_CHATMSG):
    {
        const CChatMsgPacket* wire = static_cast<const CChatMsgPacket*>(packet);
        s_GameChatClient->SendCommonChatMsg(ChatID(LOCAL_CLIENT_ID), ChatID(wire->SenderID),
            wire->DataSize,
            wire->Data.get());
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP):
    {
        const CActivateEquipPacket* wire = static_cast<const CActivateEquipPacket*>(packet);
        ActivateEquipInfo info;
        wire->GetInfo(info);
        client->SendCommonActivateEquip(LOCAL_CLIENT_ID, info);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE):
    {
        const CActivateCruisePacket* wire = static_cast<const CActivateCruisePacket*>(packet);
        ActivateCruiseInfo info;
        wire->GetInfo(info);
        client->SendCommonActivateCruise(LOCAL_CLIENT_ID, info);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE):
    {
        const CGoTradeLanePacket* wire = static_cast<const CGoTradeLanePacket*>(packet);
        GoTradelaneInfo info;
        wire->GetInfo(info);
        client->SendCommonGoTradeLane(LOCAL_CLIENT_ID, info);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE):
    {
        const CStopTradeLanePacket* wire = static_cast<const CStopTradeLanePacket*>(packet);
        client->SendCommonStopTradeLane(LOCAL_CLIENT_ID, wire->ShipID, wire->TradeLaneRing1,
            wire->TradeLaneRing2);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP):
    {
        const CSetWeaponGroupPacket* wire = static_cast<const CSetWeaponGroupPacket*>(packet);
        client->SendCommonSetWeaponGroup(LOCAL_CLIENT_ID, wire->Data, wire->DataSize);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE):
        RPCHandlePlayerTrade(static_cast<const CPlayerTradePacket*>(packet), client);
        break;
    case FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE):
    {
        const CSetVisitedStatePacket* wire = static_cast<const CSetVisitedStatePacket*>(packet);
        client->SendCommonSetVisitedState(LOCAL_CLIENT_ID, wire->Data, wire->DataSize);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO):
    {
        const CJettisonCargoPacket* wire = static_cast<const CJettisonCargoPacket*>(packet);
        JettisonCargoInfo info;
        wire->GetInfo(info);
        client->SendCommonJettisonCargo(LOCAL_CLIENT_ID, info);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS):
    {
        const CActivateThrustersPacket* wire = static_cast<const CActivateThrustersPacket*>(packet);
        ActivateThrustersInfo info;
        wire->GetInfo(info);
        client->SendCommonActivateThrusters(LOCAL_CLIENT_ID, info);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH):
    {
        const CRequestBestPathPacket* wire = static_cast<const CRequestBestPathPacket*>(packet);
        client->SendCommonRequestBestPath(LOCAL_CLIENT_ID, wire->Data, wire->DataSize);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS):
    {
        const CRequestGroupPositionsPacket* wire = static_cast<const CRequestGroupPositionsPacket*>(packet);
        client->SendCommonRequestGroupPositions(LOCAL_CLIENT_ID, wire->Data,
            wire->DataSize);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS):
    {
        const CRequestPlayerStatsPacket* wire = static_cast<const CRequestPlayerStatsPacket*>(packet);
        client->SendCommonRequestPlayerStats(LOCAL_CLIENT_ID, wire->Data, wire->DataSize);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG):
    {
        const CSetMissionLogPacket* wire = static_cast<const CSetMissionLogPacket*>(packet);
        client->SendCommonSetMissionLog(LOCAL_CLIENT_ID, wire->Data, wire->DataSize);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL):
    {
        const CRequestRankLevelPacket* wire = static_cast<const CRequestRankLevelPacket*>(packet);
        client->SendCommonRequestRankLevel(LOCAL_CLIENT_ID, wire->Data, wire->DataSize);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG):
    {
        const CPopUpDialogPacket* wire = static_cast<const CPopUpDialogPacket*>(packet);
        // Unflatten does not test the size of the block. A packet whose block is too short for
        // its FmtStr is dropped.
        if (!RPCFlatFmtStrFits(wire->TitleData.get(), wire->TitleSize) ||
            !RPCFlatFmtStrFits(wire->TextData.get(), wire->TextSize))
            break;
        FmtStr title;
        FmtStr text;
        title.Unflatten(wire->TitleData.get(), wire->TitleSize);
        text.Unflatten(wire->TextData.get(), wire->TextSize);
        client->SendCommonPopUpDialog(LOCAL_CLIENT_ID, title, text, wire->Buttons);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE):
    {
        const CSetInterfaceStatePacket* wire = static_cast<const CSetInterfaceStatePacket*>(packet);
        client->SendCommonSetInterfaceState(LOCAL_CLIENT_ID, wire->Data, wire->DataSize);
        break;
    }
    case FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS):
    {
        const CTractorObjectsPacket* wire = static_cast<const CTractorObjectsPacket*>(packet);
        TractorObjectsInfo info;
        wire->GetInfo(info);
        client->SendCommonTractorObjects(LOCAL_CLIENT_ID, info);
        break;
    }
    default:
        break;
    }
}

void RPCHandleIncomingPacket(CDAPacket* packet)
{
    IClient* client = s_GameClient;
    unsigned int channel = packet->GetChannel();

    if (channel == PACKET_CHANNEL_COMMON)
    {
        RPCHandleCommonPacket(packet, client);
    }

    if (channel == PACKET_CHANNEL_SERVER)
    {
        RPCHandleServerPacket(packet, client);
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
