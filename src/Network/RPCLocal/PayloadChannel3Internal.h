// The fill functions of the channel-3 packets (FLPACKET_CLIENT_*). An IServerImpl sender
// allocates its packet and passes it to the Fill overload of the packet's class with its own
// arguments; the session id is not among them.
//
// The functions are defined in PayloadChannel3.cpp beside the packet's Deliver.
//
// Exists only in the decomp.

#pragma once

#include "PacketClassesInternal.h"
#include "Server/IServer.h"

#include <list>

// REQUESTCHARINFO, REQUESTCREATESHIP, REQUESTNEWCHARINFO and SKIP_AUTOSAVE have no payload:
// their Fill is the no-payload template of PacketClassesInternal.h.

// A packet whose payload is one dword, the sender's one value.
template<FLPacket ID>
inline void Fill(CLocalPacket<ID, PayloadClientDword>& packet, unsigned int value)
{
    packet.Wire.Field_0x00 = value;
}

void Fill(CClientLoginPacket& packet, const LoginInfo& info);
void Fill(CClientMunitionCollisionPacket& packet, const SPMunitionCollisionInfo& info);
void Fill(CClientRequestLaunchPacket& packet, unsigned int shipID);
void Fill(CClientRTCDonePacket& packet, unsigned int rtcID);
// SELECTCHARACTER and DESTROYCHAR.
void Fill(CRPCCharacterIDPacket& packet, const CharacterID& charID);
void Fill(CClientRequestBaseInfoPacket& packet, unsigned int baseID, bool full);
void Fill(CClientRequestLocationInfoPacket& packet, unsigned int locationID, bool full);
void Fill(CClientObjectCollisionPacket& packet, const SPObjCollisionInfo& info);
void Fill(CClientBadlandsObjectCollisionPacket& packet, const SPBadLandsObjCollisionInfo& info);
void Fill(CClientGFGoodSellPacket& packet, const GFGoodSellInfo& info);
void Fill(CClientGFGoodVaporizedPacket& packet, const GFGoodVaporizedInfo& info);
void Fill(CClientGFGoodBuyPacket& packet, const GFGoodBuyInfo& info);
void Fill(CClientMissionResponsePacket& packet, unsigned int offerID,
          pub::Controller::MissionOfferKind offerKind, bool accepted);
void Fill(CClientRequestAddItemPacket& packet, unsigned int archID, const char* hardpoint, int count,
          float health, bool mounted);
void Fill(CClientRequestModifyItemPacket& packet, unsigned short equipID, const char* hardpoint,
          int count, float health, bool mounted);
void Fill(CClientRequestRemoveItemPacket& packet, unsigned short equipID, int count);
void Fill(CClientSaveGamePacket& packet, const CharacterID& charID, const wchar_t* description);
void Fill(CClientMineAsteroidPacket& packet, unsigned int systemID, const Vector& position,
          unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity);
void Fill(CClientTradeResponsePacket& packet, const unsigned char* data, int size);
void Fill(CClientCargoScanPacket& packet, unsigned int scannerID, unsigned int targetID);
void Fill(CClientSetManeuverPacket& packet, const SetManeuverInfo& info);
void Fill(CClientRequestEventPacket& packet, RequestEventType eventType, unsigned int shipID, unsigned int targetID,
          unsigned int secondID, bool noTimeout);
void Fill(CClientRequestCancelPacket& packet, RequestEventType eventType, unsigned int shipID, unsigned int targetID,
          unsigned long param4);
void Fill(CClientCommCompletePacket& packet, unsigned int senderID, unsigned int receiverID,
          unsigned int msgID, CommResult result);
void Fill(CClientCreateNewCharacterPacket& packet, const CreateCharacterInfo& info);
void Fill(CClientLaunchCompletePacket& packet, unsigned int baseObjID, unsigned int shipID);
void Fill(CClientJumpInCompletePacket& packet, unsigned int systemID, unsigned int shipID);
void Fill(CClientHailPacket& packet, unsigned int shipID, unsigned int targetID, unsigned int systemID);
void Fill(CClientRequestUseItemPacket& packet, const SPUseItem& info);
void Fill(CClientRequestInvincibilityPacket& packet, unsigned int shipID, bool invincible,
          InvincibilityReason reason);
void Fill(CClientRequestEquipmentPacket& packet, const EquipDescList& equipment);
void Fill(CClientRequestCargoPacket& packet, const EquipDescList& cargo);
void Fill(CClientRequestCollisionGroupsPacket& packet, const std::list<CollisionGroupDesc>& groups);
void Fill(CClientRequestHullStatusPacket& packet, float hullStatus);
void Fill(CClientRequestDifficultyScalePacket& packet, float scale);
