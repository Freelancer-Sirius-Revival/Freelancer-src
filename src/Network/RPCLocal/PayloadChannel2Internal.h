// The fill functions of the channel 2 packets (FLPACKET_SERVER_*). The senders are the methods of
// the local client proxy; they leave the client id out.
//
// Exists only in the decomp.

#pragma once

#include "PacketDeliveryInternal.h"
#include "PacketClassesInternal.h"
#include "RPC/IClient.h"

#include <list>
#include <string>
#include <vector>

// The packets with two dwords.
template<FLPacket ID>
inline void Fill(CLocalPacket<ID, PayloadServerDwordPair>& packet, unsigned int first,
                 unsigned int second)
{
    packet.Wire.First = first;
    packet.Wire.Second = second;
}

// The packets with one byte block. data and size are not tested.
template<FLPacket ID>
inline void Fill(CLocalPacket<ID, std::vector<unsigned char>>& packet, const unsigned char* data,
                 unsigned int size)
{
    packet.Wire.assign(data, data + size);
}

// The messages of PLAYERLIST and MISCOBJUPDATE.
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

void Fill(CDAPCharacterInfo& packet, const CharacterSet& characters);
void Fill(CServerCreateShipPacket& packet, const CShipCreateInfo& info);
void Fill(CDAPDamageSpaceObj& packet, WorldObjectID objectID, const DamageList& damage);
void Fill(CServerSetEquipmentPacket& packet, const EquipDescVector& equipment);
void Fill(CServerSetCargoPacket& packet, const EquipDescVector& cargo);
void Fill(CServerRequestCreateShipRespPacket& packet, bool success, WorldObjectID shipID);
void Fill(CServerCreateLootPacket& packet, const ServerCreateLootRequest& info);
void Fill(CServerSetReputationPacket& packet, const ServerSetReputationInfo& info);
void Fill(CServerSetGroupFeelingsPacket& packet, const ServerSetGroupFeelingsInfo& info);
void Fill(CServerSetAddItemPacket& packet, int addResult, const EquipDesc& item);
void Fill(CServerSetRemoveItemPacket& packet, int removeResult, unsigned short itemID, int count);
void Fill(CServerRequestSpaceScriptPacket& packet, const ServerRequestSpaceScriptInfo& info);
void Fill(CServerReplaceMissionObjectivePacket& packet, const ServerReplaceMissionObjectiveInfo& info);
void Fill(CServerSetMissionObjectivesPacket& packet, const ServerSetMissionObjectivesInfo& info);
void Fill(CServerRemoteObjectCargoUpdatePacket& packet, WorldObjectID objectID,
          const EquipDescVector& cargo, unsigned char flag);
void Fill(CServerCreateSolarPacket& packet, const CSolarCreateInfo& info);
void Fill(CServerRequestReturnedPacket& packet, WorldObjectID shipID, int requestType, int response,
          int extra);
void Fill(CServerSetMissionMessagePacket& packet, const SetMissionMessageInfo& message);
void Fill(CServerMarkObjPacket& packet, WorldObjectID objectID, MarkObjMode markType);
void Fill(CServerSetGuidedTargetPacket& packet, WorldObjectID guidedID, WorldObjectID targetID,
          unsigned short targetSubObjID);
void Fill(CServerLoadHintPacket& packet, CBaseHint* hint);
void Fill(CServerSendCommPacket& packet, WorldObjectID senderID, WorldObjectID receiverID,
          VoiceProfileID voiceID, const Costume& commCostume, unsigned int captionIDs,
          const VoiceLineID* textIDs, int textCount, unsigned int permutationIDs, float duration);
void Fill(CServerPlayerListPacket& packet, PlayerListAdd, const wchar_t* name, GameClientID playerID,
          bool alreadyPresent);
void Fill(CServerPlayerListPacket& packet, PlayerListRemove, GameClientID playerID);
void Fill(CServerPlayerListPacket& packet, PlayerListClear);
void Fill(CServerFormationUpdatePacket& packet, WorldObjectID leaderID, const Vector& offset);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateObjectGroup, WorldObjectID objectID,
          PlayerGroupID groupID);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMission, ContentControllerID missionID,
          GameClientID missionSetBy);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateMotd, const std::wstring& motd);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateAffiliation, WorldObjectID objectID,
          ReputationGroupID affiliation);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateRank, GameClientID playerID, int rank);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdatePlayerGroup, GameClientID playerID,
          PlayerGroupID groupID);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateSystem, GameClientID playerID,
          StarSystemID systemID);
void Fill(CServerMiscObjUpdatePacket& packet, MiscObjUpdateFormation,
          const std::vector<WorldObjectID>& memberIDs);
void Fill(CServerObjectCargoUpdatePacket& packet, WorldObjectID objectID, const EquipDesc& item);
void Fill(CServerSetMusicPacket& packet, unsigned int spaceMusic, unsigned int dangerMusic,
          unsigned int battleMusic, unsigned int overrideMusic, bool playOnce, float fade);
void Fill(CServerGFMissionVendorWhyEmptyPacket& packet, unsigned int reason);
