// The fill functions of the channel-2 packets (FLPACKET_SERVER_*). A sender of the local client
// proxy (LocalClientProxy.cpp) allocates its packet and passes it to the Fill overload of the
// packet's class with its own arguments; the client id is not among them.
//
// The functions are defined in PayloadChannel2.cpp beside the packet's Deliver.
//
// Exists only in the decomp.

#pragma once

#include "CodecInternal.h"
#include "PacketClassesInternal.h"
#include "RPC/IClient.h"

#include <list>
#include <string>
#include <vector>

// REVERT_CAMERA and CANCEL_MUSIC have no payload: their Fill is the no-payload template of
// PacketClassesInternal.h.

// A packet whose payload is one dword, the sender's one value: the five GFCOMPLETE*LIST
// packets, SETCASH, SETNUMKILLS, SETMISSIONSUCCESSES, SETMISSIONFAILURES, SET_STORY_CUE,
// PLAY_SOUND_EFFECT and MISSIONSAVEA.
template<FLPacket ID>
inline void Fill(CLocalPacket<ID, PayloadServerDword>& packet, unsigned int value)
{
    packet.Wire.Field_0x00 = value;
}

// A packet whose payload is two dwords, the sender's two values in order: SETSTARTROOM,
// SCANNOTIFY and the five GFDESTROY* packets.
template<FLPacket ID>
inline void Fill(CLocalPacket<ID, PayloadServerDwordPair>& packet, unsigned int first,
                 unsigned int second)
{
    packet.Wire.Field_0x00 = first;
    packet.Wire.Field_0x04 = second;
}

// A blob the packet owns: a copy of size bytes at data. GFUPDATECHAR, GFSCRIPTBEHAVIOR,
// GFUPDATEMISSIONCOMPUTER, GFMISSIONVENDORACCEPTANCE, GFUPDATENEWSBROADCAST, and
// GFUPDATEAMBIENTSCRIPT with the two fields the other way round.
template<FLPacket ID, typename BlobType>
inline void Fill(CLocalBlobPacket<ID, BlobType>& packet, const unsigned char* data, unsigned int size)
{
    packet.Wire.Buffer = RPCCopyBlock(data, size);
    packet.Wire.Size = size;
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

void Fill(CServerConnectResponsePacket& packet);
void Fill(CServerLoginResponsePacket& packet, unsigned char status);
void Fill(CDAPCharacterInfo& packet, const CharacterSet& characters);
void Fill(CServerCreateShipPacket& packet, const CShipCreateInfo& info);
void Fill(CDAPDamageSpaceObj& packet, unsigned int objectID, const DamageList& damage);
void Fill(CServerDestroyObjectPacket& packet, const ServerDestroyObjectInfo& info);
void Fill(CServerLaunchPacket& packet, const ServerLaunchInfo& info);
void Fill(CServerCharSelectVerifiedPacket& packet, const ServerCharSelectVerifiedInfo& info);
void Fill(CServerActivateObjectPacket& packet, const PayloadServerActivateObject& info);
void Fill(CServerLandPacket& packet, const ServerLandInfo& info);
void Fill(CServerSystemSwitchOutPacket& packet, const ServerSystemSwitchOutInfo& info);
void Fill(CServerSystemSwitchInPacket& packet, const PayloadServerSystemSwitchIn& info);
void Fill(CServerSetShipArchPacket& packet, unsigned int shipArchID);
void Fill(CServerSetEquipmentPacket& packet, const EquipDescVector& equipment);
void Fill(CServerSetCargoPacket& packet, const EquipDescVector& cargo);
void Fill(CServerRequestCreateShipRespPacket& packet, bool success, unsigned int shipID);
void Fill(CServerCreateLootPacket& packet, const ServerCreateLootRequest& info);
void Fill(CServerSetReputationPacket& packet, const ServerSetReputationInfo& info);
void Fill(CServerAdjustAttitudePacket& packet, const PayloadServerAdjustAttitude& info);
void Fill(CServerSetGroupFeelingsPacket& packet, const ServerSetGroupFeelingsInfo& info);
void Fill(CServerCreateMinePacket& packet, const ServerCreateProjectileInfo& info);
void Fill(CServerCreateCounterPacket& packet, const ServerCreateProjectileInfo& info);
void Fill(CServerSetAddItemPacket& packet, int addResult, const EquipDesc& item);
void Fill(CServerSetRemoveItemPacket& packet, int removeResult, unsigned short itemID, int count);
void Fill(CServerExplodeAsteroidMinePacket& packet, const MineExplosion& info);
void Fill(CServerRequestSpaceScriptPacket& packet, const ServerRequestSpaceScriptInfo& info);
void Fill(CServerSetMissionObjectiveStatePacket& packet, const ServerMissionObjectiveStateInfo& info);
void Fill(CServerReplaceMissionObjectivePacket& packet, const ServerReplaceMissionObjectiveInfo& info);
void Fill(CServerSetMissionObjectivesPacket& packet, const ServerSetMissionObjectivesInfo& info);
void Fill(CServerCreateGuidedPacket& packet, const ServerCreateGuidedInfo& info);
void Fill(CServerItemTractoredPacket& packet, const PayloadServerItemTractored& info);
void Fill(CServerRepairObjectPacket& packet, const ServerRepairObjectInfo& info);
void Fill(CServerRemoteObjectCargoUpdatePacket& packet, unsigned int objectID,
          const EquipDescVector& cargo, unsigned char flag);
void Fill(CServerBurnFusePacket& packet, const ServerBurnFuseInfo& info);
void Fill(CServerCreateSolarPacket& packet, const CSolarCreateInfo& info);
void Fill(CServerRequestReturnedPacket& packet, unsigned int shipID, int requestType, int response,
          int extra);
void Fill(CServerSetMissionMessagePacket& packet, const SetMissionMessageInfo& message);
void Fill(CServerMarkObjPacket& packet, unsigned int objectID, MarkObjMode markType);
void Fill(CServerCfgInterfaceNotificationPacket& packet,
          const PayloadServerCfgInterfaceNotification& info);
void Fill(CServerSetCollisionGroupsPacket& packet, const std::list<CollisionGroupDesc>& groups);
void Fill(CServerSetHullStatusPacket& packet, float hullStatus);
void Fill(CServerSetGuidedTargetPacket& packet, unsigned int guidedID, unsigned int targetID,
          unsigned short targetSubObjID);
void Fill(CServerSetCameraPacket& packet, const PayloadServerSetCamera& info);
void Fill(CServerLoadHintPacket& packet, CBaseHint* hint);
void Fill(CServerSetDirectivePacket& packet, const PayloadServerSetDirective& info);
void Fill(CServerSendCommPacket& packet, unsigned int senderID, unsigned int receiverID,
          unsigned int voiceID, const Costume& commCostume, unsigned int captionIDs,
          const unsigned int* textIDs, int textCount, unsigned int permutationIDs, float duration,
          bool receiverIsOwnShip);
void Fill(CServerUseItemPacket& packet, const PayloadServerUseItem& info);
void Fill(CServerPlayerListPacket& packet, PlayerListAdd, const wchar_t* name, unsigned int playerID,
          bool alreadyPresent);
void Fill(CServerPlayerListPacket& packet, PlayerListRemove, unsigned int playerID);
void Fill(CServerPlayerListPacket& packet, PlayerListClear);
void Fill(CServerFormationUpdatePacket& packet, unsigned int leaderID, const Vector& offset);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateObjectGroup, unsigned int objectID,
          unsigned int groupID);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMission, unsigned int missionID,
          unsigned int missionSetBy);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMotd, const std::wstring& motd);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateAffiliation, unsigned int objectID,
          unsigned int affiliation);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateRank, unsigned int playerID, int rank);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdatePlayerGroup, unsigned int playerID,
          unsigned int groupID);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateSystem, unsigned int playerID,
          unsigned int systemID);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateFormation,
          const std::vector<unsigned int>& memberIDs);
void Fill(CServerObjectCargoUpdatePacket& packet, unsigned int objectID, const EquipDesc& item);
void Fill(CServerSendNNMessagePacket& packet, unsigned int messageID);
void Fill(CServerSetMusicPacket& packet, unsigned int spaceMusic, unsigned int dangerMusic,
          unsigned int battleMusic, unsigned int overrideMusic, bool flag, float fade);
void Fill(CServerGFMissionVendorWhyEmptyPacket& packet, unsigned int reason);
