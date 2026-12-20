// The server's tests of what a multiplayer client reports ([AntiCheat] of decomp_extended.ini).
//
// The IServerImpl slots call these functions before they act on a report. Every function does
// nothing in single player. Three kinds of findings are logged through FDUMP:
//   - impossible: an id or ownership test against the server's own data that a stock client
//     cannot fail. The report is ignored.
//   - measured: a rate, distance or speed more than the configured percentage over what the
//     server computes. The report is kept.
//   - observed: a report the server keeps and only records.
// A line is written for the first hit of a check in a session and for every 100th after it, and
// at most a few lines per second and session.
//
// The cash functions let the server compute the amount of a purchase and of a sale itself, hold
// a sale's payment until the sold item is removed, and cap the balance a ship purchase sets
// (docs/security.md, "Cash").

#pragma once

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
// A session logged in or selected a character: its state starts empty.
void ResetSession(unsigned int sessionID);
// The session's ship was created at launch.
void OnLaunch(unsigned int sessionID, CSrvGameObject* ship);
// The session entered a base: a new visit starts with no ship package bought.
void OnBaseEnter(unsigned int sessionID);
// The session left its base: a sale payment still held is dropped and logged. The ship
// packages of the visit stay counted for the save that follows.
void OnBaseExit(unsigned int sessionID);
// The session's ship entered (true) or left (false) a trade lane.
void OnTradeLane(unsigned int sessionID, bool isInLane);
// The server moved the session's ship to target for an admin ("/teleport"): the first position
// report near target starts the motion measure again, so the jump is not logged.
void OnAdminTeleport(unsigned int sessionID, Vector const& target);

// SPObjCollision: the damaged object must be one the sender owns; the damage finite and not
// negative. target is the object the server found for the report.
bool AcceptObjCollision(SPObjCollisionInfo const& info, CSrvGameObject* target, unsigned int sessionID);
// SPBadLandsObjCollision: the destroyed object must be one the sender owns.
bool AcceptBadLandsCollision(SPBadLandsObjCollisionInfo const& info, CSrvGameObject* target,
                             unsigned int sessionID);
// SPMunitionCollision: the sender's ship is the attacker, or the hit object is one the sender
// owns; an attacking sender ship carries a launcher of the munition. Measures hit rate and range.
bool AcceptMunitionCollision(SPMunitionCollisionInfo const& info, CSrvGameObject* victim,
                             unsigned int sessionID);
// MineAsteroid: the session is in space in that system near the position, and a lootable zone
// there drops that loot in that quantity. Measures the report rate.
bool AcceptMineAsteroid(unsigned int systemID, Vector const& position, unsigned int lootID,
                        unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID);
// SPObjUpdate: the object is the sender's ship and the values are finite. Measures speed and
// position jumps.
bool AcceptObjUpdate(SPObjUpdateInfo const& info, CSrvGameObject* obj, unsigned int sessionID);
// Dock from the network: the base of the dock queue that holds the session's ship once the ship
// is inside the docking sphere, or 0 (logged) before that.
unsigned int QueuedDockBase(unsigned int baseID, unsigned int sessionID);

// Hail, LaunchComplete, JumpInComplete: the sender (the client whose packet is being handled)
// names an object; logged when it is not the sender's ship (nor, for a few seconds, its last
// one) for a hail, or lies in another system for the completions.
void ObserveHail(unsigned int shipID);
void ObserveCompletion(char const* check, unsigned int objectID);
// CommComplete: logged when neither ship is the sender's.
void ObserveCommComplete(unsigned int speakerID, unsigned int listenerID);
// ReqHullStatus: a higher hull health with no cash request in the last seconds is logged.
void ObserveHullStatus(unsigned int sessionID, float oldHealth, float newHealth);
// AcceptTrade: the distance between the two ships, measured against the trade distance.
void MeasureTradeDistance(unsigned int sessionID, CSrvGameObject* ownShip, CSrvGameObject* partnerShip);
// PlayerData::CheckForCheats reported the player: one more line with the worth over the earned
// cash and the items the player holds more of than at base entry.
void ReportDetector(PlayerData const& player, char const* reason, long long surplus);
// PlayerData::EquipmentNotSoldOnBase: how many of archID the ship packages bought during the
// session's base visit bring together (the count in each package's AddonLow list, once per
// purchase AcceptSetCash took).
int PackageCountThisVisit(unsigned int sessionID, unsigned int archID);

// The base trade requests in their order.
void OnGoodBuy(GFGoodBuyInfo const& info, unsigned int sessionID);
void OnGoodSell(GFGoodSellInfo const& info, unsigned int sessionID);
// ReqChangeCash: false when the request is a sale's payment, which is held and paid by
// OnRemoveItem; otherwise true, with delta set to the amount the server applies.
bool CashChange(int& delta, unsigned int sessionID);
// ReqSetCash: false when the request is ignored; may lower cash to the cap of a ship purchase.
// A ship purchase it takes counts for PackageCountThisVisit.
bool AcceptSetCash(int& cash, unsigned int sessionID);
// ReqAddItem, after the item was added: charges the ammo of a package just bought.
void OnAddItem(unsigned int archID, int count, unsigned int sessionID);
// ReqRemoveItem, before the item is removed: pays the sale the cash request began.
void OnRemoveItem(unsigned short equipID, int count, unsigned int sessionID);
} // namespace AntiCheat
