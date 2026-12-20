// The fill functions of the channel-2 packets (FLPACKET_SERVER_*). A sender of the local client
// proxy (LocalClientProxy.cpp) allocates its packet and passes it to the Fill overload of the
// packet's class with its own arguments; the client id is not among them. A Fill returns false
// only when a block cannot be allocated (memory exhausted), and the sender then releases the
// packet.
//
// The functions are defined in PayloadChannel2.cpp beside the packet's Deliver.
//
// Exists only in the decomp.

#pragma once

#include "PacketClasses.h"
#include "RPC/IClient.h"

#include <list>
#include <string>
#include <vector>

// REVERT_CAMERA and CANCEL_MUSIC have no payload: their Fill is the no-payload template of
// PacketClasses.h.

// A packet whose payload is one dword, the sender's one value: the five GFCOMPLETE*LIST
// packets, SETCASH, SETNUMKILLS, SETMISSIONSUCCESSES, SETMISSIONFAILURES, SET_STORY_CUE,
// PLAY_SOUND_EFFECT and MISSIONSAVEA.
template<FLPacket ID>
inline bool Fill(CLocalPacket<ID, PayloadServerDword>& packet, unsigned int value)
{
    packet.Wire.Field_0x00 = value;
    return true;
}

// A packet whose payload is two dwords, the sender's two values in order: SETSTARTROOM,
// SCANNOTIFY and the five GFDESTROY* packets.
template<FLPacket ID>
inline bool Fill(CLocalPacket<ID, PayloadServerDwordPair>& packet, unsigned int first,
                 unsigned int second)
{
    packet.Wire.Field_0x00 = first;
    packet.Wire.Field_0x04 = second;
    return true;
}

// A blob the packet owns: a copy of size bytes at data. GFUPDATECHAR, GFSCRIPTBEHAVIOR,
// GFUPDATEMISSIONCOMPUTER, GFMISSIONVENDORACCEPTANCE, GFUPDATENEWSBROADCAST, and
// GFUPDATEAMBIENTSCRIPT with the two fields the other way round.
template<FLPacket ID, typename BlobType>
inline bool Fill(CLocalBlobPacket<ID, BlobType>& packet, const unsigned char* data, unsigned int size)
{
    packet.Wire.Buffer = RPCCopyBlock(data, size);
    if (packet.Wire.Buffer == nullptr)
    {
        return false;
    }
    packet.Wire.Size = size;
    return true;
}

// PLAYERLIST and MISCOBJUPDATE have several senders each, some with the same argument types;
// each Fill overload of these two takes its sender's tag first.
struct PlayerListAdd {};
struct PlayerListRemove {};
struct PlayerListClear {};
struct MiscObjUpdateObjectGroup {};
struct MiscObjUpdateMission {};
struct MiscObjUpdateMotd {};
struct MiscObjUpdateAffiliation {};
struct MiscObjUpdateRank {};
struct MiscObjUpdatePlayerGroup {};
struct MiscObjUpdateSystem {};
struct MiscObjUpdateFormation {};

bool Fill(CServerConnectResponsePacket& packet);
bool Fill(CServerLoginResponsePacket& packet, unsigned char status);
bool Fill(CDAPCharacterInfo& packet, const CharacterSet& characters);
bool Fill(CServerCreateShipPacket& packet, const CShipCreateInfo& info);
bool Fill(CDAPDamageSpaceObj& packet, unsigned int objectID, const DamageList& damage);
bool Fill(CServerDestroyObjectPacket& packet, const ServerDestroyObjectInfo& info);
bool Fill(CServerLaunchPacket& packet, const ServerLaunchInfo& info);
bool Fill(CServerCharSelectVerifiedPacket& packet, const ServerCharSelectVerifiedInfo& info);
bool Fill(CServerActivateObjectPacket& packet, const PayloadServerActivateObject& info);
bool Fill(CServerLandPacket& packet, const ServerLandInfo& info);
bool Fill(CServerSystemSwitchOutPacket& packet, const ServerSystemSwitchOutInfo& info);
bool Fill(CServerSystemSwitchInPacket& packet, const PayloadServerSystemSwitchIn& info);
bool Fill(CServerSetShipArchPacket& packet, unsigned int shipArchID);
bool Fill(CServerSetEquipmentPacket& packet, const EquipDescVector& equipment);
bool Fill(CServerSetCargoPacket& packet, const EquipDescVector& cargo);
bool Fill(CServerRequestCreateShipRespPacket& packet, bool success, unsigned int shipID);
bool Fill(CServerCreateLootPacket& packet, const ServerCreateLootRequest& info);
bool Fill(CServerSetReputationPacket& packet, const ServerSetReputationInfo& info);
bool Fill(CServerAdjustAttitudePacket& packet, const PayloadServerAdjustAttitude& info);
bool Fill(CServerSetGroupFeelingsPacket& packet, const ServerSetGroupFeelingsInfo& info);
bool Fill(CServerCreateMinePacket& packet, const ServerCreateProjectileInfo& info);
bool Fill(CServerCreateCounterPacket& packet, const ServerCreateProjectileInfo& info);
bool Fill(CServerSetAddItemPacket& packet, int addResult, const EquipDesc& item);
bool Fill(CServerSetRemoveItemPacket& packet, int removeResult, unsigned short itemID, int count);
bool Fill(CServerExplodeAsteroidMinePacket& packet, const MineExplosion& info);
bool Fill(CServerRequestSpaceScriptPacket& packet, const ServerRequestSpaceScriptInfo& info);
bool Fill(CServerSetMissionObjectiveStatePacket& packet, const ServerMissionObjectiveStateInfo& info);
bool Fill(CServerReplaceMissionObjectivePacket& packet, const ServerReplaceMissionObjectiveInfo& info);
bool Fill(CServerSetMissionObjectivesPacket& packet, const ServerSetMissionObjectivesInfo& info);
bool Fill(CServerCreateGuidedPacket& packet, const ServerCreateGuidedInfo& info);
bool Fill(CServerItemTractoredPacket& packet, const PayloadServerItemTractored& info);
bool Fill(CServerRepairObjectPacket& packet, const ServerRepairObjectInfo& info);
bool Fill(CServerRemoteObjectCargoUpdatePacket& packet, unsigned int objectID,
          const EquipDescVector& cargo, unsigned char flag);
bool Fill(CServerBurnFusePacket& packet, const ServerBurnFuseInfo& info);
bool Fill(CServerCreateSolarPacket& packet, const CSolarCreateInfo& info);
bool Fill(CServerRequestReturnedPacket& packet, unsigned int shipID, int requestType, int response,
          int extra);
bool Fill(CServerSetMissionMessagePacket& packet, const SetMissionMessageInfo& message);
bool Fill(CServerMarkObjPacket& packet, unsigned int objectID, int markType);
bool Fill(CServerCfgInterfaceNotificationPacket& packet,
          const PayloadServerCfgInterfaceNotification& info);
bool Fill(CServerSetCollisionGroupsPacket& packet, const std::list<CollisionGroupDesc>& groups);
bool Fill(CServerSetHullStatusPacket& packet, float hullStatus);
bool Fill(CServerSetGuidedTargetPacket& packet, unsigned int guidedID, unsigned int targetID,
          unsigned short targetSubObjID);
bool Fill(CServerSetCameraPacket& packet, const PayloadServerSetCamera& info);
bool Fill(CServerLoadHintPacket& packet, CBaseHint* hint);
bool Fill(CServerSetDirectivePacket& packet, const PayloadServerSetDirective& info);
bool Fill(CServerSendCommPacket& packet, unsigned int senderID, unsigned int receiverID,
          unsigned int voiceID, const Costume& commCostume, unsigned int captionIDs,
          const unsigned int* textIDs, int textCount, unsigned int permutationIDs, float duration,
          bool receiverIsOwnShip);
bool Fill(CServerUseItemPacket& packet, const PayloadServerUseItem& info);
bool Fill(CServerPlayerListPacket& packet, PlayerListAdd, const wchar_t* name, unsigned int playerID,
          bool alreadyPresent);
bool Fill(CServerPlayerListPacket& packet, PlayerListRemove, unsigned int playerID);
bool Fill(CServerPlayerListPacket& packet, PlayerListClear);
bool Fill(CServerFormationUpdatePacket& packet, unsigned int leaderID, const Vector& offset);
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateObjectGroup, unsigned int objectID,
          unsigned int groupID);
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMission, unsigned int missionID,
          unsigned int missionSetBy);
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMotd, const std::wstring& motd);
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateAffiliation, unsigned int objectID,
          unsigned int affiliation);
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateRank, unsigned int playerID, int rank);
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdatePlayerGroup, unsigned int playerID,
          unsigned int groupID);
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateSystem, unsigned int playerID,
          unsigned int systemID);
bool Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateFormation,
          const std::vector<unsigned int>& memberIDs);
bool Fill(CServerObjectCargoUpdatePacket& packet, unsigned int objectID, const EquipDesc& item);
bool Fill(CServerSendNNMessagePacket& packet, unsigned int messageID);
bool Fill(CServerSetMusicPacket& packet, unsigned int spaceMusic, unsigned int dangerMusic,
          unsigned int battleMusic, unsigned int overrideMusic, bool flag, float fade);
bool Fill(CServerGFMissionVendorWhyEmptyPacket& packet, unsigned int reason);
