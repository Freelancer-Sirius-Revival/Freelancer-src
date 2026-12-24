// Tests of what a multiplayer client reports ([AntiCheat] of decomp_extended.ini,
// docs/security.md). They do nothing in single player.
//
// Three kinds of findings are logged: "impossible", a report that a client without changes cannot
// send and that is ignored; "measured", a rate, distance or speed above that of the server by
// more than a set percentage; "observed", which is only logged. The first hit of a test in a
// session is logged and then every 100th, with a limit of lines per second.
//
// The cash functions compute the amount of a purchase and a sale on the server, hold the payment
// of a sale until the item is removed, and limit the cash after the purchase of a ship.

#pragma once

struct SPObjCollisionInfo;
struct SPBadLandsObjCollisionInfo;
struct SPMunitionCollisionInfo;
struct SPObjUpdateInfo;
struct GFGoodBuyInfo;
struct GFGoodSellInfo;
struct PlayerData;
class CSrvGameObject;
class EquipDescList;
class Vector;

namespace AntiCheat
{
// For a login and the selection of a character.
void ResetSession(unsigned int sessionID);
void OnLaunch(unsigned int sessionID, const CSrvGameObject* ship);
// Forgets the ship packages bought on the last base.
void OnBaseEnter(unsigned int sessionID);
// A sale that is not paid yet is dropped. The ship packages stay known for the save that follows.
void OnBaseExit(unsigned int sessionID);
void OnTradeLane(unsigned int sessionID, bool isInLane);
// The ship was moved by "/teleport"; the jump is not logged.
void OnAdminTeleport(unsigned int sessionID, const Vector& target);

// Only for objects of the sender, with a damage that is finite and not negative.
bool AcceptObjCollision(const SPObjCollisionInfo& info, const CSrvGameObject* target, unsigned int sessionID);
// Only for objects of the sender.
bool AcceptBadLandsCollision(const SPBadLandsObjCollisionInfo& info, const CSrvGameObject* target,
                             unsigned int sessionID);
// Only for hits of the sender's ship with a munition that it can fire, or on objects of the
// sender. Measures the rate and the range.
bool AcceptMunitionCollision(const SPMunitionCollisionInfo& info, const CSrvGameObject* victim,
                             unsigned int sessionID);
// Only for a player in space near the position, with loot and an amount that a zone there gives.
// Measures the rate.
bool AcceptMineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID,
                        unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID);
// Only for the sender's ship and finite values. Measures the speed and jumps of the position.
bool AcceptObjUpdate(const SPObjUpdateInfo& info, const CSrvGameObject* obj, unsigned int sessionID);
// The base where the ship may land: the ship must be in the dock queue and inside the docking
// sphere. 0 otherwise, which is logged.
unsigned int QueuedDockBase(unsigned int baseID, unsigned int sessionID);

// Hail: logged when the ship is not that of the sender. LaunchComplete, JumpInComplete: logged
// when the object is in another system.
void ObserveHail(unsigned int shipID);
void ObserveCompletion(const char* check, unsigned int objectID);
// Logged when neither ship is that of the sender.
void ObserveCommComplete(unsigned int speakerID, unsigned int listenerID);
// Logged when the hull is repaired without a cash request.
void ObserveHullStatus(unsigned int sessionID, float oldHealth, float newHealth);
void MeasureTradeDistance(unsigned int sessionID, const CSrvGameObject* ownShip, const CSrvGameObject* partnerShip);
// Adds a line to the report of PlayerData::CheckForCheats: the surplus and what the player has
// more of than at the landing.
void ReportDetector(const PlayerData& player, const char* reason, long long surplus);
// How many of archID the ship packages bought since the landing contain.
int PackageCountThisVisit(unsigned int sessionID, unsigned int archID);

// The requests of a trade on a base, in the order in which they come.
// OnGoodBuy: false when the player's reputation is too low for the good. The functions below then
// refuse the other requests of the purchase, and the server sends the client its own state again.
bool OnGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID);
void OnGoodSell(const GFGoodSellInfo& info, unsigned int sessionID);
// false for the payment of a refused purchase and for that of a sale, which OnRemoveItem makes
// later; otherwise delta is the amount to use.
bool CashChange(int& delta, unsigned int sessionID);
// false when the request must be ignored. Can lower cash.
bool AcceptSetCash(int& cash, unsigned int sessionID);
// Before the item is added: false for an item of a refused purchase, and for an item that the base
// sells only at a higher reputation when no purchase of it was accepted.
bool AcceptAddItem(unsigned int archID, unsigned int sessionID);
// For a mounted item that is added: false when the ship does not take it on the hardpoint. The item
// then goes into the hold.
bool AcceptMount(unsigned int archID, const char* hardpoint, unsigned int sessionID);
// false when the player would get more of such an item. A ship package bought since the landing
// accounts for its equipment. AcceptModifyItem also refuses to mount an item on a hardpoint that
// does not take it. The equipment list comes before the ship of a purchase, so
// PlayerData::EquipmentExceedsShipSpecs checks its hardpoints.
bool AcceptModifyItem(unsigned short equipID, const char* hardpoint, int count,
                      bool mounted, unsigned int sessionID);
bool AcceptEquipment(const EquipDescList& equipment, unsigned int sessionID);
// false for the ship of a refused purchase, and for a ship that the base sells only at a higher
// reputation when its package was not bought since the landing.
bool AcceptShipArch(unsigned int shipArchID, unsigned int sessionID);
// false within a refused ship purchase. The hull status is its last request and ends it.
bool AcceptCollisionGroups(unsigned int sessionID);
bool AcceptHullStatus(unsigned int sessionID);
// After the item was added: charges the ammo of a package.
void OnAddItem(unsigned int archID, int count, unsigned int sessionID);
// Before the item is removed: pays the sale.
void OnRemoveItem(unsigned short equipID, int count, unsigned int sessionID);
} // namespace AntiCheat
