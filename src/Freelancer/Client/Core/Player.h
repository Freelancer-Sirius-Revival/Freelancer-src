// The state of the player: ship, equipment, money, place, costume and the visited objects of the
// map; and the requests to the server that change it.
//
// Retail: freelancer.exe, Client
// n\Player.cpp.

#pragma once

#include "Common/Archetype.h"
#include "Server/CharacterSet.h"

#include <list>

GameArchetypeID GetPlayerShipArchetypeID();
EquipDescList& GetPlayerEquipDescList();
unsigned GetPlayerEquipRevision();
unsigned GetPlayerCollisionRevision();
// Changes an item of the equipment list. False when there is no item with this id.
bool ModifyPlayerEquip(unsigned short id, CacheString const* hardpoint, int count,
                             float health, unsigned char equipped);
// The first item of this archetype that does not belong to a mission; null for none.
EquipDesc* FindPlayerNonMissionEquip(GameArchetypeID archID);
// Also takes the item off the ship model shown on a base. False when there is no item with this id.
bool RemovePlayerEquip(unsigned short id, int count);
// Adds to an item of the same kind when the archetype allows it, and puts the item on the ship
// model shown on a base.
void AddPlayerEquip(EquipDesc const* desc);
std::list<CollisionGroupDesc>& GetPlayerCollisionGroupList();
// The costume of the comm window: four body parts and the accessories.
unsigned const* GetPlayerComCostumeParts();
int GetPlayerComCostumeAccessoryCount();
unsigned const* GetPlayerComCostumeAccessories();
VoiceProfileID GetPlayerVoiceID();
int GetPlayerRepVibe();
float GetPlayerHealthScale();
int GetPlayerRankLevel();
void SetPlayerRankLevel(int level);
// The rank level is -1 until the server answers.
void HUDMessageQueueRequestRankRefresh();
unsigned GetPlayerCredits();
StarSystemID GetPlayerStarSystemID();
UniverseBaseID GetPlayerBaseID();
BaseRoomID GetPlayerLocationID();

void SetPlayerShipArchetypeID(GameArchetypeID shipArchID);
void SyncPlayerEquipDescList(EquipDescList const& source);
void SyncPlayerCollisionGroupList(std::list<CollisionGroupDesc> const& source);
void SetPlayerBaseCostume(Costume const& source);
void SetPlayerComCostume(Costume const& source);
void SetPlayerVoiceID(VoiceProfileID voiceID);
void SetPlayerRepVibe(int vibe);
void SetPlayerHealthScale(float scale);
void SetPlayerCredits(unsigned credits, int fromCharacterSelect);
void SetPlayerStarSystemID(StarSystemID systemID);
void SetPlayerBaseID(UniverseBaseID baseID);
void SetPlayerLocationID(BaseRoomID locationID);

// Three floats and nine floats, from every frame in space.
float const* GetPlayerLastPosition();
void SetPlayerLastPosition(float const* position);
float const* GetPlayerLastOrientation();
void SetPlayerLastOrientation(float const* orientation);

// Takes the state of a character over. False for null.
bool ApplyCharacterSelectEquipFields(CharacterSet::CharacterInfo const* charInfo);

// Decomp-only: true when the client knows the base, the system and the ship of the character.
bool IsCharacterInfoPlayable(CharacterSet::CharacterInfo const* charInfo);

// Adds the characters of the server's answer to the list of the login manager.
void CharacterSelectReceiveCharacterInfo(CharacterSet const& set);

// Takes over the reputation and the clock from the server's answer.
struct ServerCharSelectVerifiedInfo;
void NotifyCharacterSelectComplete(ServerCharSelectVerifiedInfo const& response);

wchar_t* GetPlayerCharacterName();

// Decomp-only: every system, object, zone and faction counts as seen.
extern bool g_PlayerVisitAll;

// VISIT_ flags; 0 for an object that the player does not know.
unsigned char GetPlayerVisitFlags(unsigned id);
// Replaces the flags, so pass the old ones too. Does nothing when all flags are set already.
void SetPlayerVisitFlags(unsigned id, unsigned char flags, bool notifyServer);
// Does nothing for NO_AFFILIATION.
void MarkFactionMet(ReputationGroupID factionID);
void ClearPlayerVisitMap();
// Sets only these two values; the model and the collision groups stay.
void ClearPlayerShipArchAndHealth();
void SetPlayerCollisionGroupHealth(unsigned short id, float health);

// Requests to the server. The Modify and Remove functions change the client's own copy too.

bool IsPlayerDocked();
void ReqPlayerEquipment(EquipDescList const* list);
bool ReqModifyPlayerEquip(unsigned short id, CacheString const* hardpoint, int count,
                                float health, unsigned char equipped);
void ReqPlayerShipArch(GameArchetypeID archID);
void ReqPlayerHullStatus(float health);
void ReqPlayerCollisionGroups(std::list<CollisionGroupDesc> const* groups);
void ReqPlayerCash(int cash);
void ReqPlayerSpendCash(int amount);
void ReqPlayerGainCash(int amount);
// Adds one item, mounted on hardpoint.
void ReqAddPlayerItemOnHardpoint(GameArchetypeID archID, CacheString const* hardpoint, float health);
// Adds one item to the cargo hold, mounted.
void ReqAddPlayerMountedCargo(GameArchetypeID archID, float health);
// Adds count items to the cargo hold, not mounted.
void ReqAddPlayerCargo(GameArchetypeID archID, int count, float health);
bool ReqRemovePlayerEquip(unsigned short id, int count);
