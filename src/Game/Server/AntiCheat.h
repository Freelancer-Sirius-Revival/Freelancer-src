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
// The cash functions let the server compute the amount of a purchase and of a sale itself, and
// cap the balance a ship purchase sets (see docs/network_hardening.md).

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
// The session left its base.
void OnBaseExit(unsigned int sessionID);
// The session's ship entered (true) or left (false) a trade lane.
void OnTradeLane(unsigned int sessionID, bool inLane);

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

// The base trade requests in their order.
void OnGoodBuy(GFGoodBuyInfo const& info, unsigned int sessionID);
void OnGoodSell(GFGoodSellInfo const& info, unsigned int sessionID);
// ReqChangeCash: the amount the server applies in place of delta.
int CashChange(int delta, unsigned int sessionID);
// ReqSetCash: false when the request is ignored; may lower cash to the cap of a ship purchase.
bool AcceptSetCash(int& cash, unsigned int sessionID);
// ReqAddItem, after the item was added: charges the ammo of a package just bought.
void OnAddItem(unsigned int archID, int count, unsigned int sessionID);
// ReqRemoveItem, before the item is removed: settles the sale the cash request began.
void OnRemoveItem(unsigned short equipID, int count, unsigned int sessionID);
} // namespace AntiCheat
