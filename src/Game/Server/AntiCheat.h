// Tests of what a multiplayer client reports ([AntiCheat] of decomp_extended.ini,
// docs/security.md). They do nothing in single player.
//
// Three kinds of findings are logged: "impossible", a report that a client without changes cannot
// send and that is ignored or gets the value of the server; "measured", a rate, distance or speed
// above that of the server by more than a set percentage; "observed", which is only logged. The
// first hit of a test in a session is logged and then every 100th, with a limit of lines per
// second.
//
// The cash functions compute the amount of a purchase and a sale on the server, hold the payment
// of a sale until the item is removed, and limit the cash after the purchase of a ship.

#pragma once

enum class GameArchetypeID : unsigned int;  // Common/IDTypes.h
enum class UniverseBaseID : unsigned int;  // Common/IDTypes.h
enum class BaseRoomID : unsigned int;  // Common/IDTypes.h
enum class StarSystemID : unsigned int;  // Common/IDTypes.h
enum class GameClientID : unsigned int;
enum class WorldObjectID : unsigned int;  // Common/IDTypes.h

struct SPObjCollisionInfo;
struct SPBadLandsObjCollisionInfo;
struct SPMunitionCollisionInfo;
struct SPObjUpdateInfo;
struct EquipDesc;
struct GFGoodBuyInfo;
struct GFGoodSellInfo;
struct PlayerData;
class CSrvGameObject;
class EquipDescList;
class Vector;

namespace AntiCheat
{
// For a login and the selection of a character.
void ResetSession(GameClientID sessionID);
void OnLaunch(GameClientID sessionID, const CSrvGameObject* ship);
// The player enters baseID next: his ship has landed there, or the character was saved there.
void ExpectBase(GameClientID sessionID, UniverseBaseID baseID);
// A script behavior sent to the client can take the player to this room.
void OnRoomSent(GameClientID sessionID, BaseRoomID roomID);
// The base for a report that the player enters baseID: the one from ExpectBase, or after a base
// exit the base left or one with a room from OnRoomSent. 0 refuses the report. baseID in single
// player and for a report that BaseEnter ignores.
UniverseBaseID BaseToEnter(UniverseBaseID baseID, GameClientID sessionID);
// The base that a player who launches has not left yet, 0 for none.
UniverseBaseID BaseToLeave(GameClientID sessionID);
// Forgets the expected base and the ship packages bought on the last base.
void OnBaseEnter(GameClientID sessionID);
// A sale that is not paid yet is dropped. The ship packages stay known for the save that follows.
void OnBaseExit(GameClientID sessionID);
void OnTradeLane(GameClientID sessionID, bool isInLane);
// The server has moved the ship, for example to another system. Positions far from target are ignored
// until the client reports one near it; the jump is not logged.
void OnServerMove(GameClientID sessionID, const Vector& target);

// Only for objects of the sender, with a damage that is finite and not negative.
bool AcceptObjCollision(const SPObjCollisionInfo& info, const CSrvGameObject* target, GameClientID sessionID);
// Only for objects of the sender.
bool AcceptBadLandsCollision(const SPBadLandsObjCollisionInfo& info, const CSrvGameObject* target,
                             GameClientID sessionID);
// Only for hits of the sender's ship with a munition that it can fire, or on objects of the
// sender. Measures the rate and the range.
bool AcceptMunitionCollision(const SPMunitionCollisionInfo& info, const CSrvGameObject* victim,
                             GameClientID sessionID);
// Only for a player in space near the position, with loot and an amount that a zone there gives.
// Measures the rate.
bool AcceptMineAsteroid(StarSystemID systemID, const Vector& position, GameArchetypeID lootID,
                        GameArchetypeID secondaryLoot, unsigned int quantity, GameClientID sessionID);
// Only for the sender's ship and finite values. Measures the speed and jumps of the position.
bool AcceptObjUpdate(const SPObjUpdateInfo& info, const CSrvGameObject* obj, GameClientID sessionID);
// The base where the ship may land: the ship must be in the dock queue and inside the docking
// sphere. 0 otherwise, which is logged.
UniverseBaseID QueuedDockBase(UniverseBaseID baseID, GameClientID sessionID);

// Only for the request of the sender and for a request to the sender. Another one is not logged:
// the answer to a request can arrive after the request has ended.
bool AcceptStopTradeRequest(GameClientID sessionID);
// An item for the offer of the sender or back from it. Only for a count above 0.
bool AcceptTradeItem(const EquipDesc& item, GameClientID sessionID);
// Logged when an offered item is reported with more health than knownHealth, that of the server.
void ObserveTradeHealth(GameClientID sessionID, const EquipDesc& item, float knownHealth);

// Only for the ship of the sender.
bool AcceptHail(WorldObjectID shipID);
// The end of a launch or of an arrival after a jump: only for the ship of the sender, and only
// once. baseObjID and systemID become the values of the server. A client also reports the other
// ships of its system; these reports are ignored, and only one about another system is logged.
bool AcceptLaunchComplete(WorldObjectID& baseObjID, WorldObjectID objectID);
bool AcceptJumpInComplete(StarSystemID& systemID, WorldObjectID objectID);
// The server starts a camera scene on the client.
void OnCameraScene(GameClientID sessionID);
// The ship becomes invincible for a camera scene: only when the server has started one since the
// selection of the character.
bool AcceptCameraScene(GameClientID sessionID);
// Logged when neither ship is that of the sender.
void ObserveCommComplete(WorldObjectID speakerID, WorldObjectID listenerID);
// Logged when the hull is repaired without a cash request.
void ObserveHullStatus(GameClientID sessionID, float oldHealth, float newHealth);
void MeasureTradeDistance(GameClientID sessionID, const CSrvGameObject* ownShip, const CSrvGameObject* partnerShip);
// Adds a line to the report of PlayerData::CheckForCheats: the surplus and what the player has
// more of than at the landing.
void ReportDetector(const PlayerData& player, const char* reason, long long surplus);
// How many of archID the ship packages bought since the landing contain.
int PackageCountThisVisit(GameClientID sessionID, GameArchetypeID archID);

// The requests of a trade on a base, in the order in which they come.
// OnGoodBuy: false when the player's reputation is too low for the good. The functions below then
// refuse the other requests of the purchase, and the server sends the client its own state again.
bool OnGoodBuy(const GFGoodBuyInfo& info, GameClientID sessionID);
void OnGoodSell(const GFGoodSellInfo& info, GameClientID sessionID);
// false for the payment of a refused purchase and for that of a sale, which AcceptRemoveItem
// makes later; otherwise delta is the amount to use.
bool CashChange(int& delta, GameClientID sessionID);
// false when the request must be ignored. Can lower cash.
bool AcceptSetCash(int& cash, GameClientID sessionID);
// Before the item is added: false for an item of a refused purchase, and for an item that the base
// sells only at a higher reputation when no purchase of it was accepted.
bool AcceptAddItem(GameArchetypeID archID, GameClientID sessionID);
// For a mounted item that is added: false when the ship does not take it on the hardpoint. The item
// then goes into the hold.
bool AcceptMount(GameArchetypeID archID, const char* hardpoint, GameClientID sessionID);
// false when the player would get more of such an item. A ship package bought since the landing
// accounts for its equipment. AcceptModifyItem also refuses to mount an item on a hardpoint that
// does not take it. The equipment list comes before the ship of a purchase, so
// PlayerData::EquipmentExceedsShipSpecs checks its hardpoints.
bool AcceptModifyItem(unsigned short equipID, const char* hardpoint, int count,
                      bool mounted, GameClientID sessionID);
bool AcceptEquipment(const EquipDescList& equipment, GameClientID sessionID);
// false for the ship of a refused purchase, and for a ship that the base sells only at a higher
// reputation when its package was not bought since the landing.
bool AcceptShipArch(GameArchetypeID shipArchID, GameClientID sessionID);
// false within a refused ship purchase. The hull status is its last request and ends it.
bool AcceptCollisionGroups(GameClientID sessionID);
bool AcceptHullStatus(GameClientID sessionID);
// After the item was added: charges the ammo of a package.
void OnAddItem(GameArchetypeID archID, int count, GameClientID sessionID);
// Before the item is removed: pays the sale. false when the removal does not fit the announced sale:
// it is not paid and must be ignored.
bool AcceptRemoveItem(unsigned short equipID, int count, GameClientID sessionID);
} // namespace AntiCheat
