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

enum class GameArchetypeID : unsigned int;  // Common/IDTypes.h
enum class StarSystemID : unsigned int;  // Common/IDTypes.h

struct SPObjCollisionInfo;
struct SPBadLandsObjCollisionInfo;
struct SPMunitionCollisionInfo;
struct SPObjUpdateInfo;
struct GFGoodBuyInfo;
struct GFGoodSellInfo;
struct PlayerData;
class CSrvGameObject;
class Vector;

namespace AntiCheat
{
// For a login and the selection of a character.
void ResetSession(unsigned int sessionID);
void OnLaunch(unsigned int sessionID, CSrvGameObject const* ship);
// Forgets the ship packages bought on the last base.
void OnBaseEnter(unsigned int sessionID);
// A sale that is not paid yet is dropped. The ship packages stay known for the save that follows.
void OnBaseExit(unsigned int sessionID);
void OnTradeLane(unsigned int sessionID, bool isInLane);
// The ship was moved by "/teleport"; the jump is not logged.
void OnAdminTeleport(unsigned int sessionID, Vector const& target);

// Only for objects of the sender, with a damage that is finite and not negative.
bool AcceptObjCollision(SPObjCollisionInfo const& info, CSrvGameObject const* target, unsigned int sessionID);
// Only for objects of the sender.
bool AcceptBadLandsCollision(SPBadLandsObjCollisionInfo const& info, CSrvGameObject const* target,
                             unsigned int sessionID);
// Only for hits of the sender's ship with a munition that it can fire, or on objects of the
// sender. Measures the rate and the range.
bool AcceptMunitionCollision(SPMunitionCollisionInfo const& info, CSrvGameObject const* victim,
                             unsigned int sessionID);
// Only for a player in space near the position, with loot and an amount that a zone there gives.
// Measures the rate.
bool AcceptMineAsteroid(StarSystemID systemID, Vector const& position, GameArchetypeID lootID,
                        GameArchetypeID secondaryLoot, unsigned int quantity, unsigned int sessionID);
// Only for the sender's ship and finite values. Measures the speed and jumps of the position.
bool AcceptObjUpdate(SPObjUpdateInfo const& info, CSrvGameObject const* obj, unsigned int sessionID);
// The base where the ship may land: the ship must be in the dock queue and inside the docking
// sphere. 0 otherwise, which is logged.
unsigned int QueuedDockBase(unsigned int baseID, unsigned int sessionID);

// Hail: logged when the ship is not that of the sender. LaunchComplete, JumpInComplete: logged
// when the object is in another system.
void ObserveHail(unsigned int shipID);
void ObserveCompletion(char const* check, unsigned int objectID);
// Logged when neither ship is that of the sender.
void ObserveCommComplete(unsigned int speakerID, unsigned int listenerID);
// Logged when the hull is repaired without a cash request.
void ObserveHullStatus(unsigned int sessionID, float oldHealth, float newHealth);
void MeasureTradeDistance(unsigned int sessionID, CSrvGameObject const* ownShip, CSrvGameObject const* partnerShip);
// Adds a line to the report of PlayerData::CheckForCheats: the surplus and what the player has
// more of than at the landing.
void ReportDetector(PlayerData const& player, char const* reason, long long surplus);
// How many of archID the ship packages bought since the landing contain.
int PackageCountThisVisit(unsigned int sessionID, GameArchetypeID archID);

// The requests of a trade on a base, in the order in which they come.
void OnGoodBuy(GFGoodBuyInfo const& info, unsigned int sessionID);
void OnGoodSell(GFGoodSellInfo const& info, unsigned int sessionID);
// false for the payment of a sale, which OnRemoveItem makes later; otherwise delta is the amount
// to use.
bool CashChange(int& delta, unsigned int sessionID);
// false when the request must be ignored. Can lower cash.
bool AcceptSetCash(int& cash, unsigned int sessionID);
// After the item was added: charges the ammo of a package.
void OnAddItem(GameArchetypeID archID, int count, unsigned int sessionID);
// Before the item is removed: pays the sale.
void OnRemoveItem(unsigned short equipID, int count, unsigned int sessionID);
} // namespace AntiCheat
