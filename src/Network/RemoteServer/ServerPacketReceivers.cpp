// RemoteServer's receive side: IServerImpl::HandlePacket and its two parts, the receivers of the
// common packets (RPCHandleIncomingPacket) and of the server packets (RPCHandleServerPacket).
// Each receiver rebuilds the arguments of the call from the packet and calls the matching IClient
// method in the game.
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
#include <new>
#include <cstring>
#include <cwchar>
#include "Decomp/BitCast.h"

// Constants local to this file.
namespace
{
    // The client id of every call into the game's IClient: the local player.
    constexpr unsigned int LOCAL_CLIENT_ID = 1;
} // namespace

// Variables local to this file.
namespace
{
    IClient* s_GameClient = static_cast<IClient*>(&g_Client);
    IChatClient* s_GameChatClient = static_cast<IChatClient*>(&g_Client);
} // namespace

struct CRPCLocalCostumeHint final : public CCostumeHint
{
};

// ----- FLPACKET_SERVER_CHARACTERINFO receiver -----

// Helpers local to this file.
namespace
{
    // The body of IServerImpl::HandleCharacterInfo; `this` is never read, so the
    // FLPACKET_SERVER_CHARACTERINFO case and the exported member share it. The packet's list is
    // deep-copied into a local list; for each copy a
    // new CharacterSet::CharacterInfo is filled and appended to the set (a failed allocation
    // leaves the character out), and the copy is then freed on the spot while its node keeps the
    // dangling pointer.
    bool RPCServerHandleCharacterInfo(const CDAPacket* packet, IClient* client,
        unsigned int clientID)
    {
        const CDAPCharacterInfo* typed =
            static_cast<const CDAPCharacterInfo*>(packet);
        CharacterSet set;
        std::list<RPCServerCharacterRecord*> local;
        typed->CopyRecordsTo(local);
        for (std::list<RPCServerCharacterRecord*>::iterator it = local.begin(); it != local.end();
             ++it)
        {
            const RPCServerCharacterRecord* source = *it;
            CharacterSet::CharacterInfo* info = new (std::nothrow) CharacterSet::CharacterInfo();
            // The game reads every entry of the set; one that cannot be allocated (memory
            // exhausted) is left out.
            if (info != nullptr)
            {
                source->FillInfo(info);
                set.Characters.Append(info);
            }
            if (*it != nullptr)
            {
                delete *it;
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
// ----- end FLPACKET_SERVER_CHARACTERINFO receiver -----

// Nothing in RemoteServer calls it; the FLPACKET_SERVER_DAMAGEOBJECT case repeats its body.
// `this` is unused.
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
// ----- Relation array for FLPACKET_SERVER_SETREPUTATION and FLPACKET_SERVER_SETGROUPFEELINGS -----
// One Relation per list entry; every non-null relation is copied at a 16-bit index and then
// freed. The list keeps its (now dangling) values; only its nodes are freed later. When the
// array cannot be allocated (memory exhausted) the relations are freed and the result is null.
::Reputation::Relation* RPCServerRelationArrayFromList(
    std::list< ::Reputation::Relation*>& local)
{
    ::Reputation::Relation* array = static_cast< ::Reputation::Relation*>(::operator new(
        (unsigned int)local.size() * sizeof(::Reputation::Relation), std::nothrow));
    if (array == nullptr)
    {
        for (std::list< ::Reputation::Relation*>::iterator it = local.begin(); it != local.end(); ++it)
            ::operator delete(*it);
        return nullptr;
    }
    unsigned short at = 0;
    for (std::list< ::Reputation::Relation*>::iterator it = local.begin(); it != local.end(); ++it)
    {
        ::Reputation::Relation* relation = *it;
        if (relation == nullptr) continue;
        array[at].GroupID = relation->GroupID;
        BitCopy(array[at].Feeling, relation->Feeling);
        ++at;
        ::operator delete(relation);
    }
    return array;
}
// ----- end relation array -----


// The connect response supplies the assigned ID. Subsequent game callbacks use LOCAL_CLIENT_ID.
void RPCHandleServerPacket(unsigned int clientID, CDAPacket* packet, IClient* client)
{
    unsigned int opcode = packet->GetOpcode();

        switch (opcode)
        {
            case FLPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE):
            {
                // The only SERVER call without a client id.
                client->OnConnect(static_cast<const CConnectResponsePacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LOGINRESPONSE):
            {
                // The byte goes through a static.
                static unsigned char gLoginResponseStatic = 0;
                gLoginResponseStatic = static_cast<const CLoginResponsePacket*>(packet)->Value;
                client->SendServerLoginResponse(LOCAL_CLIENT_ID, gLoginResponseStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CHARACTERINFO):
            {
                // HandleCharacterInfo(packet, s_GameClient, LOCAL_CLIENT_ID); `this` is unused by
                // the member, so the shared body is called directly.
                RPCServerHandleCharacterInfo(packet, client, LOCAL_CLIENT_ID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATESHIP):
            {
                const CServerCreateShipPacket* typed =
                    static_cast<const CServerCreateShipPacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose name block does not
                // hold the FmtStr it starts is dropped here (the original reads on past it). A
                // block of 0 bytes is read as no name.
                if (!SinglePlayer() &&
                    ((typed->NameASize != 0 && !RPCFlatFmtStrFits(typed->NameA, typed->NameASize)) ||
                     (typed->NameBSize != 0 && !RPCFlatFmtStrFits(typed->NameB, typed->NameBSize))))
                    break;
                // A function-local static.
                static CShipCreateInfo gCreateShipInfo;
                RPCServerCreateObjectRead(&typed->Object, &gCreateShipInfo);
                gCreateShipInfo.UsingTradelane = typed->UsingTradelane;
                gCreateShipInfo.OwnerPlayer = typed->OwnerPlayer;
                gCreateShipInfo.GroupID = (unsigned int)typed->GroupID;
                gCreateShipInfo.GroupNameID = (unsigned int)typed->GroupNameID;
                gCreateShipInfo.ReputationRank = (unsigned int)typed->ReputationRank;
                BitCopy(gCreateShipInfo.Throttle, typed->Throttle);
                // x is a bit copy; y and z go through x87.
                BitCopy(gCreateShipInfo.AngularVelocity.x, typed->AngularVelocity.x);
                gCreateShipInfo.AngularVelocity.y = typed->AngularVelocity.y;
                gCreateShipInfo.AngularVelocity.z = typed->AngularVelocity.z;
                BitCopy(gCreateShipInfo.Velocity.x, typed->Velocity.x);
                gCreateShipInfo.Velocity.y = typed->Velocity.y;
                gCreateShipInfo.Velocity.z = typed->Velocity.z;
                gCreateShipInfo.MarkedBy = typed->MarkedBy;
                if (!SinglePlayer())
                {
                    // The vibe is the packet's Object.VibeGroupID.
                    FmtStr nameA;
                    FmtStr nameB;
                    nameA.Unflatten(typed->NameASize != 0 ? typed->NameA : nullptr, typed->NameASize);
                    nameB.Unflatten(typed->NameBSize != 0 ? typed->NameB : nullptr, typed->NameBSize);
                    const int& group = typed->Object.VibeGroupID;
                    Reputation::Vibe::EnsureExists(group);
                    Reputation::Vibe::SetName(group, nameA, nameB, typed->DisplayName);
                    Reputation::Vibe::SetAffiliation(group, typed->Affiliation, false);
                    Reputation::Vibe::SetAttitudeTowardsPlayer(group, typed->Attitude);
                }
                client->SendServerCreateShip(LOCAL_CLIENT_ID, gCreateShipInfo);
                gCreateShipInfo.Clear();
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_DAMAGEOBJECT):
            {
                // HandleDamageObject's body, with LOCAL_CLIENT_ID.
                const CDAPDamageSpaceObj* typed =
                    static_cast<const CDAPDamageSpaceObj*>(packet);
                DamageList local;
                local = typed->Damage;
                client->SendServerDamageObject(LOCAL_CLIENT_ID, typed->ObjectID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_DESTROYOBJECT):
            {
                // A function-local static. The byte is zero-extended into
                // the dword.
                const CServerDestroyObjectPacket* typed =
                    static_cast<const CServerDestroyObjectPacket*>(packet);
                static ServerDestroyObjectInfo gDestroyObjectStatic;
                gDestroyObjectStatic.ObjectID = typed->ObjectID;
                gDestroyObjectStatic.DestroyType = typed->DestroyType;
                client->SendServerDestroyObject(LOCAL_CLIENT_ID, gDestroyObjectStatic);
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
                // Field_0x04 stays unwritten; the game never reads it.
                // The double is a bit copy.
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
                // A static; only the Activate byte is written, so the pad
                // bytes after it stay zero.
                const CServerActivateObjectPacket* typed =
                    static_cast<const CServerActivateObjectPacket*>(packet);
                static PayloadServerActivateObject gActivateObjectStatic;
                gActivateObjectStatic.ObjectID = typed->ObjectID;
                gActivateObjectStatic.Activate = typed->Activate;
                gActivateObjectStatic.ActivateParam = typed->ActivateParam;
                client->SendServerActivateObject(LOCAL_CLIENT_ID, gActivateObjectStatic);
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
            // GF list cases: every IClient argument is read straight off the packet, client id
            // LOCAL_CLIENT_ID; the packet stays owned by the caller (its destructor frees a
            // blob's data).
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
                client->SendServerGFScriptBehavior(LOCAL_CLIENT_ID, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER):
            {
                const CServerGFUpdateMissionComputerPacket* typed =
                    static_cast<const CServerGFUpdateMissionComputerPacket*>(packet);
                client->SendServerGFUpdateMissionComputer(LOCAL_CLIENT_ID, typed->Data,
                    typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATENEWSBROADCAST):
            {
                const CServerGFUpdateNewsBroadcastPacket* typed =
                    static_cast<const CServerGFUpdateNewsBroadcastPacket*>(packet);
                client->SendServerGFUpdateNewsBroadcast(LOCAL_CLIENT_ID, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT):
            {
                const CServerGFUpdateAmbientScriptPacket* typed =
                    static_cast<const CServerGFUpdateAmbientScriptPacket*>(packet);
                client->SendServerGFUpdateAmbientScript(LOCAL_CLIENT_ID, typed->Data, typed->Size);
                break;
            }
            // ===== SERVER 0x20..0x3f =====
            case FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE):
            {
                const CServerGFMissionVendorAcceptancePacket* typed =
                    static_cast<const CServerGFMissionVendorAcceptancePacket*>(packet);
                client->SendServerGFMissionVendorAcceptance(LOCAL_CLIENT_ID, typed->Data,
                    typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_OUT):
            {
                // Both values go through a static.
                static ServerSystemSwitchOutInfo gSystemSwitchOut;
                const CServerSystemSwitchOutPacket* typed =
                    static_cast<const CServerSystemSwitchOutPacket*>(packet);
                gSystemSwitchOut.ShipID = typed->First;
                gSystemSwitchOut.GateID = typed->Second;
                client->SendServerSystemSwitchOut(LOCAL_CLIENT_ID, gSystemSwitchOut);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_IN):
            {
                // A function-local static; every value is a bit copy.
                const CServerSystemSwitchInPacket* typed =
                    static_cast<const CServerSystemSwitchInPacket*>(packet);
                static PayloadServerSystemSwitchIn gSystemSwitchInStatic;
                BitCopy(gSystemSwitchInStatic.Position, typed->Position);
                BitCopy(gSystemSwitchInStatic.Orientation, typed->Orientation);
                gSystemSwitchInStatic.ShipID = typed->ShipID;
                gSystemSwitchInStatic.JumpObjTypeBits = typed->JumpObjTypeBits;
                client->SendServerSystemSwitchIn(LOCAL_CLIENT_ID, gSystemSwitchInStatic);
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
                // The vector is built first and the handle second, so the handle is destroyed
                // first.
                EquipDescVector vector;
                RPCServerEquipHandle handle;
                static_cast<const CServerSetEquipmentPacket*>(packet)->ExtractEquipment(&handle);
                RPCServerEquipVectorFromHandle(&handle, &vector);
                client->SendServerSetEquipment(LOCAL_CLIENT_ID, vector);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETCARGO):
            {
                EquipDescVector vector;
                RPCServerEquipHandle handle;
                static_cast<const CServerSetCargoPacket*>(packet)->ExtractEquipment(&handle);
                RPCServerEquipVectorFromHandle(&handle, &vector);
                client->SendServerSetCargo(LOCAL_CLIENT_ID, vector);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATECHAR):
            {
                const CServerGFUpdateCharPacket* typed =
                    static_cast<const CServerGFUpdateCharPacket*>(packet);
                client->SendServerGFUpdateChar(LOCAL_CLIENT_ID, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUESTCREATESHIPRESP):
            {
                const CServerRequestCreateShipRespPacket* typed =
                    static_cast<const CServerRequestCreateShipRespPacket*>(packet);
                // The wire byte as the bool: the callee keeps one byte, so only values above 1
                // would differ.
                client->SendServerRequestCreateShipResp(LOCAL_CLIENT_ID, typed->Success != 0,
                    typed->ShipID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATELOOT):
            {
                // An empty list sends nothing, nor does a list whose array cannot be allocated
                // (memory exhausted). count is the low byte of the list size (the decoder reads
                // at most 255 records); each element first gets its defaults, and the records
                // are copied at a byte index. The request's pad bytes and each element's Pad47
                // start at zero.
                const CServerCreateLootPacket* typed =
                    static_cast<const CServerCreateLootPacket*>(packet);
                const std::list<RPCServerLootRecord>& loot = typed->Loot;
                if (loot.size() == 0) break;
                const unsigned char count = (unsigned char)loot.size();
                ServerCreateLootRequest request;
                request.Count = count;
                request.MarkedBy = 0;
                request.Temporary = 0;
                request.Pad0a[0] = 0;
                request.Pad0a[1] = 0;
                request.Items = nullptr;
                request.OwnerID = typed->OwnerID;
                request.Kind = typed->Kind;
                request.Pad11[0] = 0;
                request.Pad11[1] = 0;
                request.Pad11[2] = 0;
                ServerLootDesc* items = static_cast<ServerLootDesc*>(
                    ::operator new((unsigned int)count * sizeof(ServerLootDesc), std::nothrow));
                if (items == nullptr) break;
                for (unsigned int index = 0; index < count; ++index)
                {
                    ServerLootDesc& desc = items[index];
                    desc.LootID = 0;
                    desc.ContentsNickname = 0;
                    desc.ContentsHitPts = 0.0f;
                    desc.Units = 0;
                    desc.ContainerNickname = 0;
                    desc.HitPts = 0.0f;
                    desc.NameOverride = 0;
                    desc.Field_0x44 = 1;
                    desc.Temporary = 0;
                    desc.MarkedBy = 0;
                    desc.Pad47 = 0;
                }
                request.Items = items;
                unsigned char at = 0;
                for (std::list<RPCServerLootRecord>::const_iterator it = loot.begin();
                    it != loot.end(); ++it, ++at)
                {
                    const RPCServerLootRecord& record = *it;
                    ServerLootDesc& desc = items[at];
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
                    desc.MarkedBy = record.MarkedBy;
                    desc.Temporary = record.Temporary;
                }
                client->SendServerCreateLoot(LOCAL_CLIENT_ID, request);
                ::operator delete(items);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETREPUTATION):
            {
                // The packet's relations are deep-copied into a local list and flattened into an
                // array that is freed after the send. Rank, the pad bytes and the rest of
                // DisplayName start at zero.
                const CServerSetReputationPacket* typed =
                    static_cast<const CServerSetReputationPacket*>(packet);
                ServerSetReputationInfo info;
                info.Relations = nullptr;
                info.RelationCount = 0;
                info.Rank = 0;
                info.Pad_0x15[0] = 0;
                info.Pad_0x15[1] = 0;
                info.Pad_0x15[2] = 0;
                for (unsigned int index = 0; index < sizeof(info.DisplayName) / sizeof(info.DisplayName[0]); ++index)
                {
                    info.DisplayName[index] = L'\0';
                }
                std::list< ::Reputation::Relation*> local;
                info.VibeHandle = (int)typed->Target;
                info.Affiliation = typed->Affiliation;
                BitCopy(info.Attitude, typed->Attitude);
                info.NameA.Unflatten(typed->NameA.Data, typed->NameA.Size);
                info.NameB.Unflatten(typed->NameB.Data, typed->NameB.Size);
                if (typed->DisplayName != nullptr)
                {
                    std::wcscpy(info.DisplayName, typed->DisplayName);
                }
                else
                {
                    info.DisplayName[0] = L'\0';
                }
                RPCServerRelationListAppendCopy(local, typed->Relations);
                info.RelationCount = (unsigned char)local.size();
                if (local.size() > 0)
                {
                    info.Relations = RPCServerRelationArrayFromList(local);
                    // Without the array (memory exhausted) the packet is dropped.
                    if (info.Relations == nullptr)
                        break;
                }
                else
                {
                    info.Relations = nullptr;
                }
                client->SendServerSetReputation(LOCAL_CLIENT_ID, info);
                if (info.RelationCount > 0)
                {
                    ::operator delete(info.Relations);
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_ADJUSTATTITUDE):
            {
                // The float moves through x87.
                const CServerAdjustAttitudePacket* typed =
                    static_cast<const CServerAdjustAttitudePacket*>(packet);
                PayloadServerAdjustAttitude local;
                local.VibeHandle = typed->VibeHandle;
                local.Attitude = typed->Attitude;
                client->SendServerAdjustAttitude(LOCAL_CLIENT_ID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETGROUPFEELINGS):
            {
                // The name's strncpy is bounded by the wire size, not by the 16-byte field; the
                // decoder admits at most 16 bytes. The relations are deep-copied and flattened as
                // for FLPACKET_SERVER_SETREPUTATION. The array is freed after the call, as the game
                // copies the relations (IClientImpl::SendServerSetGroupFeelings). For an empty
                // list Relations is null; the pad bytes are zero.
                const CServerSetGroupFeelingsPacket* typed =
                    static_cast<const CServerSetGroupFeelingsPacket*>(packet);
                ServerSetGroupFeelingsInfo info;
                std::list< ::Reputation::Relation*> local;
                std::memset(info.Name, 0, sizeof(info.Name));
                std::strncpy(info.Name, typed->Name, typed->NameSize);
                RPCServerRelationListAppendCopy(local, typed->Relations);
                info.RelationCount = (unsigned char)local.size();
                info.Relations = nullptr;
                info.Pad_0x15[0] = 0;
                info.Pad_0x15[1] = 0;
                info.Pad_0x15[2] = 0;
                if (local.size() > 0)
                {
                    info.Relations = RPCServerRelationArrayFromList(local);
                    // Without the array (memory exhausted) the packet is dropped.
                    if (info.Relations == nullptr)
                        break;
                }
                client->SendServerSetGroupFeelings(LOCAL_CLIENT_ID, info);
                ::operator delete(info.Relations);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATEMINE):
            {
                // Pad0e starts at zero. LOCAL_CLIENT_ID goes by value.
                const CServerCreateMinePacket* typed =
                    static_cast<const CServerCreateMinePacket*>(packet);
                ServerCreateProjectileInfo info;
                info.ObjID = typed->ObjID;
                info.ArchetypeNickname = typed->ArchetypeNickname;
                info.OwnerID = typed->OwnerID;
                info.SubObjID = typed->SubObjID;
                info.Pad0e = 0;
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
                // Pad0e stays unwritten; the game never reads it. LOCAL_CLIENT_ID goes by
                // reference.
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
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerCreateCounter(localClientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETADDITEM):
            {
                // Setters in this order. The mission byte is copied into
                // EquipDesc::Mission as is, without a bool test.
                const CServerSetAddItemPacket* typed =
                    static_cast<const CServerSetAddItemPacket*>(packet);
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
                    interned.Value = StringAlloc(typed->Hardpoint, false);
                    desc.SetHardpoint(interned);
                }
                else
                {
                    desc.MakeInternal();
                }
                client->SendServerSetAddItem(LOCAL_CLIENT_ID, (int)typed->AddResult, desc);
                break;
            }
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
                // The client ID goes by reference.
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerSetCash(localClientID,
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
            {
                // The rest of the name buffer stays unwritten. A named
                // request's Name ends in 0 within REQUEST_SPACE_SCRIPT_NAME_SIZE bytes (the
                // decoder fails any other). A request without a name leaves Name null; the name
                // then starts empty, which the camera loads as a missing script.
                const CServerRequestSpaceScriptPacket* typed =
                    static_cast<const CServerRequestSpaceScriptPacket*>(packet);
                ServerRequestSpaceScriptInfo info;
                info.ObjectID = typed->ObjectID;
                info.PosXBits = typed->Position[0];
                info.PosYBits = typed->Position[1];
                info.PosZBits = typed->Position[2];
                info.CameraMode = (typed->Mode == 0) ? REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY : REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
                info.Name[0] = '\0';
                if (typed->Name != nullptr)
                {
                    unsigned int i = 0;
                    do
                    {
                        info.Name[i] = typed->Name[i];
                    } while (typed->Name[i++] != '\0');
                }
                client->SendServerRequestSpaceScript(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE):
            {
                // The pad bytes start at zero. LOCAL_CLIENT_ID goes by reference.
                const CServerSetMissionObjectiveStatePacket* typed =
                    static_cast<const CServerSetMissionObjectiveStatePacket*>(packet);
                ServerMissionObjectiveStateInfo info;
                info.MissionID = typed->MissionID;
                info.ObjectiveIndex = (unsigned char)typed->ObjectiveIndex;
                info.Pad_0x05[0] = 0;
                info.Pad_0x05[1] = 0;
                info.Pad_0x05[2] = 0;
                info.State = typed->State;
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerSetMissionObjectiveState(localClientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE):
            {
                // LOCAL_CLIENT_ID goes by reference. ObjectiveType and the pad bytes start at zero.
                const CServerReplaceMissionObjectivePacket* typed =
                    static_cast<const CServerReplaceMissionObjectivePacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose block does not hold
                // the FmtStr it starts is dropped here (the original reads on past it).
                if (!RPCFlatFmtStrFits(typed->TextData, typed->TextSize))
                    break;
                ServerReplaceMissionObjectiveInfo info;
                info.MissionID = typed->MissionID;
                info.ObjectiveType = 0;
                info.ObjectiveIndex = (unsigned char)typed->ObjectiveIndex;
                info.Pad_0x21[0] = 0;
                info.Pad_0x21[1] = 0;
                info.Pad_0x21[2] = 0;
                info.Text.Unflatten(typed->TextData, typed->TextSize);
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerReplaceMissionObjective(localClientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVES):
            {
                // The decoder links one record per Count and fails the packet on a record it
                // cannot read, so the packet's i-th record exists. Entries is null when Count is
                // 0. A Count whose
                // entry array cannot be allocated (memory exhausted, or a count far beyond any
                // mission's objectives) drops the packet.
                const CServerSetMissionObjectivesPacket* typed =
                    static_cast<const CServerSetMissionObjectivesPacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose blocks do not hold
                // the FmtStrs they start is dropped here (the original reads on past them).
                if (!RPCFlatFmtStrFits(typed->Title.Data, typed->Title.Size) ||
                    !RPCFlatFmtStrFits(typed->Description.Data, typed->Description.Size))
                    break;
                bool textsFit = true;
                for (std::list<RPCServerMissionObjectiveRecord*>::const_iterator it =
                         typed->Objectives.begin(); it != typed->Objectives.end(); ++it)
                {
                    if (*it != nullptr && !RPCFlatFmtStrFits((*it)->Data, (*it)->Size))
                        textsFit = false;
                }
                if (!textsFit)
                    break;
                ServerSetMissionObjectivesInfo info;
                info.MissionID = typed->MissionID;
                info.Entries = nullptr;
                info.Title.Unflatten(typed->Title.Data, typed->Title.Size);
                info.Description.Unflatten(typed->Description.Data, typed->Description.Size);
                info.MissionType = (unsigned char)typed->MissionType;
                info.Pad_0x3d[0] = 0;
                info.Pad_0x3d[1] = 0;
                info.Pad_0x3d[2] = 0;
                info.Count = typed->Count;
                if (info.Count != 0)
                {
                    info.Entries = new (std::nothrow) ServerMissionObjectiveEntry[info.Count];
                    if (info.Entries == nullptr) break;
                    for (unsigned int index = 0; index < info.Count; ++index)
                    {
                        const RPCServerMissionObjectiveRecord* record = typed->ObjectiveAt(index);
                        info.Entries[index].State = record->State;
                        info.Entries[index].Text.Unflatten(record->Data, record->Size);
                    }
                }
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerSetMissionObjectives(localClientID, info);
                if (info.Count != 0 && info.Entries != nullptr)
                {
                    delete[] info.Entries;
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATEGUIDED):
            {
                // Pad26 and Pad36 stay unwritten; the game never reads them. The packet's
                // OwnerPlayer never crosses the wire (the decoder zeroes it), so it is always 0.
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
                unsigned int localClientID = LOCAL_CLIENT_ID; // passed by reference
                client->SendServerCreateGuided(localClientID, info);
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
                info.Pad_0x06 = 0;
                info.Points = (unsigned int)typed->Points;
                client->SendServerRepairObject(LOCAL_CLIENT_ID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE):
            {
                // LOCAL_CLIENT_ID goes by reference.
                const CServerRemoteObjectCargoUpdatePacket* typed =
                    static_cast<const CServerRemoteObjectCargoUpdatePacket*>(packet);
                EquipDescVector vector;
                RPCServerEquipHandle handle;
                typed->ExtractEquipment(&handle);
                RPCServerEquipVectorFromHandle(&handle, &vector);
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerRemoteObjectCargoUpdate(localClientID, typed->ObjectID, vector, typed->Flag);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETNUMKILLS):
            {
                unsigned int localClientID = LOCAL_CLIENT_ID; // passed by reference
                client->SendServerSetNumKills(localClientID,
                    (int)static_cast<const CServerSetNumKillsPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONSUCCESSES):
            {
                unsigned int localClientID = LOCAL_CLIENT_ID; // passed by reference
                client->SendServerSetMissionSuccesses(localClientID,
                    (int)static_cast<const CServerSetMissionSuccessesPacket*>(packet)->Value);
                break;
            }
            // ===== end SERVER 0x20..0x3f =====
            // ===== SERVER 0x40..0x5b =====
            // Where the client id goes by reference, localClientID is a local written
            // right before the call.
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONFAILURES):
            {
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerSetMissionFailures(localClientID,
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
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerBurnFuse(localClientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATESOLAR):
            {
                // A function-local static CSolarCreateInfo filled by RPCServerCreateObjectRead.
                // Outside single player the vibe is created, named, affiliated and given its
                // attitude. Clear() empties the static after the send.
                CServerCreateSolarPacket* typed = static_cast<CServerCreateSolarPacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose name block does not
                // hold the FmtStr it starts is dropped here (the original reads on past it).
                if (!SinglePlayer() && (!RPCFlatFmtStrFits(typed->NameA, typed->NameASize) ||
                                        !RPCFlatFmtStrFits(typed->NameB, typed->NameBSize)))
                    break;
                static CSolarCreateInfo createSolarInfo;
                RPCServerCreateObjectRead(&typed->Object, &createSolarInfo);
                createSolarInfo.Destructible = typed->Destructible;
                createSolarInfo.MarkedBy = typed->MarkedBy;
                if (!SinglePlayer())
                {
                    FmtStr nameA;
                    FmtStr nameB;
                    nameA.Unflatten(typed->NameA, typed->NameASize);
                    nameB.Unflatten(typed->NameB, typed->NameBSize);
                    Reputation::Vibe::EnsureExists(typed->Object.VibeGroupID);
                    Reputation::Vibe::SetName(typed->Object.VibeGroupID, nameA, nameB, nullptr);
                    Reputation::Vibe::SetAffiliation(typed->Object.VibeGroupID, typed->Affiliation, false);
                    Reputation::Vibe::SetAttitudeTowardsPlayer(typed->Object.VibeGroupID, typed->Attitude);
                }
                client->SendServerCreateSolar(LOCAL_CLIENT_ID, createSolarInfo);
                createSolarInfo.Clear();
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_STORY_CUE):
            {
                unsigned int cueID = static_cast<CServerSetStoryCuePacket*>(packet)->Value;
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerSetStoryCue(localClientID, cueID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUEST_RETURNED):
            {
                const CServerRequestReturnedPacket* typed =
                    static_cast<CServerRequestReturnedPacket*>(packet);
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerRequestReturned(localClientID, typed->ObjectID,
                    (int)typed->RequestType,
                    (int)(signed char)typed->Response,
                    (int)(signed char)typed->DockPort);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_MISSION_MESSAGE):
            {
                CServerSetMissionMessagePacket* typed = static_cast<CServerSetMissionMessagePacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose block does not hold
                // the FmtStr it starts is dropped here (the original reads on past it).
                if (!RPCFlatFmtStrFits(typed->TextData, typed->TextSize))
                    break;
                SetMissionMessageInfo info;
                info.Text.Unflatten(typed->TextData, typed->TextSize);
                info.Type = typed->Type;
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerSetMissionMessage(localClientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MARKOBJ):
            {
                const CServerMarkObjPacket* typed = static_cast<CServerMarkObjPacket*>(packet);
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerMarkObj(localClientID, typed->ObjectID, (int)typed->MarkType);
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
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerCfgInterfaceNotification(localClientID, info);
                break;
            }
                        case FLPacketOpcode(FLPACKET_SERVER_SETCOLLISIONGROUPS):
            {
                // The packet's own list goes to the game, without a copy.
                CServerSetCollisionGroupsPacket* typed =
                    static_cast<CServerSetCollisionGroupsPacket*>(packet);
                client->SendServerSetCollisionGroups(LOCAL_CLIENT_ID, typed->Groups);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETHULLSTATUS):
            {
                // Bit copy, not an x87 load: the packet's dword goes on unchanged.
                float hullStatus;
                BitCopy(hullStatus, static_cast<CSetHullStatusPacket*>(packet)->Value);
                client->SendServerSetHullStatus(LOCAL_CLIENT_ID, hullStatus);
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
                // The quaternion goes through x87; the other floats are bit copies.
                const CServerSetCameraPacket* typed = static_cast<CServerSetCameraPacket*>(packet);
                PayloadServerSetCamera info;
                BitCopy(info.Position, typed->Position);
                info.Orient.w = typed->Orientation.w;
                info.Orient.x = typed->Orientation.x;
                info.Orient.y = typed->Orientation.y;
                info.Orient.z = typed->Orientation.z;
                BitCopy(info.Fov, typed->Fov);
                BitCopy(info.Aspect, typed->Aspect);
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerSetCamera(localClientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REVERT_CAMERA):
            {
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerRevertCamera(localClientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LOADHINT):
            {
                // Only LOAD_HINT_KIND_COSTUME builds a hint, a CRPCLocalCostumeHint, then
                // UnSerialize. Any other Kind is dropped (the original passes a null hint, which
                // the game reads through), as is a costume that names more than its
                // COSTUME_ACCESSORY_CAPACITY accessory slots.
                CServerLoadHintPacket* typed = static_cast<CServerLoadHintPacket*>(packet);
                if (typed->Kind != LOAD_HINT_KIND_COSTUME || typed->Size > sizeof(Costume))
                    break;
                CCostumeHint* hint = new (std::nothrow) CRPCLocalCostumeHint;
                // With the address space exhausted the hint is dropped like a bad packet.
                if (hint == nullptr)
                    break;
                hint->UnSerialize(typed->Data, typed->Size);
                if (hint->GetCost().AccessoryCount > COSTUME_ACCESSORY_CAPACITY)
                {
                    delete hint;
                    break;
                }
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerLoadHint(localClientID, hint);
                delete hint;
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETDIRECTIVE):
            {
                // The local is overwritten whole with the packet's Directive, padding included.
                CServerSetDirectivePacket* typed = static_cast<CServerSetDirectivePacket*>(packet);
                PayloadServerSetDirective info;
                BitCopy(info, typed->Directive);
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerSetDirective(localClientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SENDCOMM):
            {
                // The costume goes through a local copy; the count is sign-extended; the float
                // goes through x87; receiverIsOwnShip is false.
                CServerSendCommPacket* typed = static_cast<CServerSendCommPacket*>(packet);
                Costume local = typed->Body;
                float duration;
                duration = typed->Duration;
                client->SendServerSendComm(LOCAL_CLIENT_ID, typed->SenderID, typed->ReceiverID,
                    typed->VoiceID,
                    local, typed->CaptionIDs, typed->TextIDs,
                    (int)typed->TextCount, typed->PermutationIDs, duration, false);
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
            {
                // Any other Kind does nothing.
                const CServerPlayerListPacket* typed =
                    static_cast<CServerPlayerListPacket*>(packet);
                if (typed->Kind == PLAYER_LIST_KIND_CLEAR)
                {
                    client->SendServerPlayerListClear(LOCAL_CLIENT_ID);
                    break;
                }
                if (typed->Kind == PLAYER_LIST_KIND_ENTRY)
                {
                    // An entry whose wire carried no name (count 0, Name null) is skipped (the
                    // original passes it on, and the game runs wcslen on null).
                    if (typed->Name != nullptr)
                    {
                        client->SendServerPlayerListAdd(LOCAL_CLIENT_ID, typed->Name,
                            typed->PlayerID,
                            typed->AlreadyPresent != 0);
                    }
                    break;
                }
                if (typed->Kind == PLAYER_LIST_KIND_DROP)
                {
                    client->SendServerPlayerListRemove(LOCAL_CLIENT_ID, typed->PlayerID);
                    break;
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_FORMATION_UPDATE):
            {
                // The offset goes through x87.
                const CServerFormationUpdatePacket* typed =
                    static_cast<CServerFormationUpdatePacket*>(packet);
                Vector local;
                local.x = typed->Offset.x;
                local.y = typed->Offset.y;
                local.z = typed->Offset.z;
                client->SendServerFormationUpdate(LOCAL_CLIENT_ID, typed->LeaderID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE):
            {
                // Flags is re-read from the packet for every test except the
                // MISC_OBJ_UPDATE_FLAG_GROUP_ID / MISC_OBJ_UPDATE_FLAG_PLAYER_ID pair, which tests
                // one snapshot. The text and the vector go by address into the packet.
                CServerMiscObjUpdatePacket* typed = static_cast<CServerMiscObjUpdatePacket*>(packet);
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
                break;
            }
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
                unsigned int localClientID = LOCAL_CLIENT_ID;
                client->SendServerObjectCargoUpdate(localClientID, typed->ObjectID, desc);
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
                // Bit copy, not an x87 load: the packet's dword goes on unchanged.
                float fade;
                BitCopy(fade, typed->Fade);
                // The wire byte as the bool: the callee keeps one byte, so only values above 1
                // would differ.
                client->SendServerSetMusic(LOCAL_CLIENT_ID, typed->SpaceMusic, typed->DangerMusic,
                    typed->BattleMusic,
                    typed->OverrideMusic, typed->NoLoop != 0, fade);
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
            // ===== end SERVER 0x40..0x5b =====
            // Any other opcode only has its packet released, by the caller
            // (IServerImpl::HandlePacket).
            default:
                break;
        }

}

// The caller owns the packet, including the buffers passed directly to the client.
void RPCHandleIncomingPacket(unsigned int clientID, CDAPacket* packet)
{
    IClient* client = s_GameClient;

    unsigned int channel = packet->GetChannel();
    unsigned int opcode = packet->GetOpcode();

    if (channel == PACKET_CHANNEL_COMMON)
    {
        // COMMON payloads are reconstructed into real owning argument objects.
        switch (opcode)
        {
            case FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT):
            {
                const CUpdateObjectPacket* wire = static_cast<const CUpdateObjectPacket*>(packet);
                CommonUpdateObjectInfo info;
                info.ObjectID = wire->ObjectID;
                info.Orientation = wire->Orientation;
                info.Position = wire->Position;
                // Both floats go through x87.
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
                    wire->Data);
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
            {
                const CPlayerTradePacket* wire = static_cast<const CPlayerTradePacket*>(packet);
                switch (wire->Action)
                {
                    case PLAYER_TRADE_INITIATE_TRADE:
                        client->SendCommonPlayerTradeInitiateTrade(LOCAL_CLIENT_ID,
                            wire->TargetPlayer);
                        break;
                    case PLAYER_TRADE_TERMINATE_TRADE:
                        client->SendCommonPlayerTradeTerminateTrade(LOCAL_CLIENT_ID, wire->Reason);
                        break;
                    case PLAYER_TRADE_SET_TRADE_MONEY:
                        client->SendCommonPlayerTradeSetTradeMoney(LOCAL_CLIENT_ID,
                            wire->TargetPlayer,
                            (unsigned long)wire->Money);
                        break;
                    case PLAYER_TRADE_ADD_TRADE_EQUIP:
                    {
                        EquipDesc equip;
                        equip.SetArchID(wire->EquipArchID);
                        equip.SetCount(wire->EquipCount);
                        equip.SetStatus(wire->EquipHealth);
                        equip.SetID(wire->EquipID);
                        client->SendCommonPlayerTradeAddTradeEquip(LOCAL_CLIENT_ID,
                            wire->TargetPlayer, equip);
                        break;
                    }
                    case PLAYER_TRADE_DEL_TRADE_EQUIP:
                    {
                        EquipDesc equip;
                        equip.SetArchID(wire->EquipArchID);
                        equip.SetCount(wire->EquipCount);
                        equip.SetID(wire->EquipID);
                        client->SendCommonPlayerTradeDelTradeEquip(LOCAL_CLIENT_ID,
                            wire->TargetPlayer, equip);
                        break;
                    }
                    case PLAYER_TRADE_REQUEST_TRADE:
                        client->SendCommonPlayerTradeRequestTrade(LOCAL_CLIENT_ID,
                            wire->TargetPlayer);
                        break;
                    case PLAYER_TRADE_ACCEPT_TRADE:
                        // The wire byte as the bool: the callee keeps one byte, so only values
                        // above 1 would differ.
                        client->SendCommonPlayerTradeAcceptTrade(LOCAL_CLIENT_ID,
                            wire->TargetPlayer, wire->Accepted != 0);
                        break;
                    case PLAYER_TRADE_STOP_TRADE_REQUEST:
                        client->SendCommonPlayerTradeStopTradeRequest(LOCAL_CLIENT_ID,
                            wire->TargetPlayer);
                        break;
                }
                break;
            }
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
                // FmtStr::Unflatten ignores the block size; a packet whose block does not hold
                // the FmtStr it starts is dropped here (the original reads on past it).
                if (!RPCFlatFmtStrFits(wire->TitleData, wire->TitleSize) ||
                    !RPCFlatFmtStrFits(wire->TextData, wire->TextSize))
                    break;
                FmtStr title;
                FmtStr text;
                title.Unflatten(wire->TitleData, wire->TitleSize);
                text.Unflatten(wire->TextData, wire->TextSize);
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
        }
    }

    if (channel == PACKET_CHANNEL_SERVER)
    {
        RPCHandleServerPacket(clientID, packet, client);
    }
}

} // namespace

// Release the packet after dispatch, including packets with an unhandled opcode.
// Retail: 0x06bd1260
void IServerImpl::HandlePacket(CDAPacket* packet)
{
    RPCHandleIncomingPacket(LOCAL_CLIENT_ID, packet);
    packet->Release();
}
