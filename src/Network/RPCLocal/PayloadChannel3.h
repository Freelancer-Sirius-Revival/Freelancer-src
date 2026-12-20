// The fill functions of the channel-3 packets (FLPACKET_CLIENT_*). An IServerImpl sender
// allocates its packet and passes it to the Fill overload of the packet's class with its own
// arguments; the session id is not among them. A Fill returns false only when a block cannot
// be allocated (memory exhausted), and the sender then releases the packet.
//
// The functions are defined in PayloadChannel3.cpp beside the packet's Deliver.
//
// Exists only in the decomp.

#pragma once

#include "PacketClasses.h"
#include "Server/IServer.h"

#include <list>

// A packet with no payload: REQUESTCHARINFO, REQUESTCREATESHIP, REQUESTNEWCHARINFO and
// SKIP_AUTOSAVE.
template<FLPacket ID>
inline bool Fill(CLocalNoPayloadPacket<ID>& /*packet*/)
{
    return true;
}

// A packet whose payload is one dword, the sender's one value.
template<FLPacket ID>
inline bool Fill(CLocalPacket<ID, PayloadClientDword>& packet, unsigned int value)
{
    packet.Wire.Field_0x00 = value;
    return true;
}

bool Fill(CClientLoginPacket& packet, const LoginInfo& info);
bool Fill(CClientMunitionCollisionPacket& packet, const SPMunitionCollisionInfo& info);
bool Fill(CClientRequestLaunchPacket& packet, unsigned int shipID);
bool Fill(CClientRTCDonePacket& packet, unsigned int rtcID);
// SELECTCHARACTER and DESTROYCHAR.
bool Fill(CRPCCharacterIDPacket& packet, const CharacterID& charID);
bool Fill(CClientRequestBaseInfoPacket& packet, unsigned int baseID, bool full);
bool Fill(CClientRequestLocationInfoPacket& packet, unsigned int locationID, bool full);
bool Fill(CClientObjectCollisionPacket& packet, const SPObjCollisionInfo& info);
bool Fill(CClientBadlandsObjectCollisionPacket& packet, const SPBadLandsObjCollisionInfo& info);
bool Fill(CClientGFGoodSellPacket& packet, const GFGoodSellInfo& info);
bool Fill(CClientGFGoodVaporizedPacket& packet, const GFGoodVaporizedInfo& info);
bool Fill(CClientGFGoodBuyPacket& packet, const GFGoodBuyInfo& info);
bool Fill(CClientMissionResponsePacket& packet, unsigned int offerID,
          pub::Controller::MissionOfferKind offerKind, bool accepted);
bool Fill(CClientRequestAddItemPacket& packet, unsigned int archID, const char* hardpoint, int count,
          float health, bool mounted);
bool Fill(CClientRequestModifyItemPacket& packet, unsigned short equipID, const char* hardpoint,
          int count, float health, bool mounted);
bool Fill(CClientRequestRemoveItemPacket& packet, unsigned short equipID, int count);
bool Fill(CClientSaveGamePacket& packet, const CharacterID& charID, const wchar_t* description);
bool Fill(CClientMineAsteroidPacket& packet, unsigned int systemID, const Vector& position,
          unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity);
bool Fill(CClientTradeResponsePacket& packet, const unsigned char* data, int size);
bool Fill(CClientCargoScanPacket& packet, unsigned int scannerID, unsigned int targetID);
bool Fill(CClientSetManeuverPacket& packet, const SetManeuverInfo& info);
bool Fill(CClientRequestEventPacket& packet, RequestEventType eventType, unsigned int shipID, unsigned int targetID,
          unsigned int secondID, bool noTimeout);
bool Fill(CClientRequestCancelPacket& packet, RequestEventType eventType, unsigned int shipID, unsigned int targetID,
          unsigned long param4);
bool Fill(CClientCommCompletePacket& packet, unsigned int senderID, unsigned int receiverID,
          unsigned int msgID, CommResult result);
bool Fill(CClientCreateNewCharacterPacket& packet, const CreateCharacterInfo& info);
bool Fill(CClientLaunchCompletePacket& packet, unsigned int baseObjID, unsigned int shipID);
bool Fill(CClientJumpInCompletePacket& packet, unsigned int systemID, unsigned int shipID);
bool Fill(CClientHailPacket& packet, unsigned int shipID, unsigned int targetID, unsigned int systemID);
bool Fill(CClientRequestUseItemPacket& packet, const SPUseItem& info);
bool Fill(CClientRequestInvincibilityPacket& packet, unsigned int shipID, bool invincible,
          InvincibilityReason reason);
bool Fill(CClientRequestEquipmentPacket& packet, const EquipDescList& equipment);
bool Fill(CClientRequestCargoPacket& packet, const EquipDescList& cargo);
bool Fill(CClientRequestCollisionGroupsPacket& packet, const std::list<CollisionGroupDesc>& groups);
bool Fill(CClientRequestHullStatusPacket& packet, float hullStatus);
bool Fill(CClientRequestDifficultyScalePacket& packet, float scale);
