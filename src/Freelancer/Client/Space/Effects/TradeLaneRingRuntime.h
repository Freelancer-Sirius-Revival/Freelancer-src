// Declarations of the client trade lane ring runtime: the per-ring-side record and the entry
// points that start, stop and tick a ship on a lane.
//
// Retail: freelancer.exe, Client\Space\tradelane.cpp.

#pragma once

#include "Space/Objects/GameObj.h"
#include "X86Math/X86Math.h"

#include <cstddef>

class CClientShipGameobj; // ClientShipGameobj.h
struct GoTradelaneInfo;

// One node per ring and travel direction. Approaching ships drive the glow.
// Riders transfer to the next node on crossing the ring plane.
struct TlShipListNode
{
    TlShipListNode* Next;
    TlShipListNode* Prev;
    unsigned ShipID;
};

// Live and reusable nodes share the same list links. The watcher borrows
// the solar, while the node owns its ship ID list and active effect.
struct TradeLaneRingRuntime
{
    TradeLaneRingRuntime* LiveNext;
    TradeLaneRingRuntime* LivePrev;
    TlShipListNode* ShipListSentinel;
    int ShipListCount;
    BaseWatcher RingWatcher;         // the ring gameobj's watchable
    bool Forward;                    // next_ring when set, prev_ring otherwise
    // A disruption prevents the ring from restarting tl_ring_active.
    bool Active;
    // The glow fade block SetGlowRange / UpdateGlow run on.
    float GlowMax;                   // the larger of ActivationStart / ActivationEnd
    float GlowMin;                   // the smaller
    float GlowScale;                 // the current value; FindOrCreate sets 0
    float GlowRate;                 // the fade rate (per second)
    // The ring's tl_ring_active effect.
    EffectCompanion Companion;

private:
    void SetGlowRange(float rate, float a, float b);
    // Fade towards full intensity inside GlowMin and zero beyond GlowMax.
    float UpdateGlow(float dt, Vector const* ringPosition, Vector const* shipPosition);
    void NotifyGlowScale(float glow);

public:
    void PushShipID(unsigned shipID);
    void EraseShipNode(TlShipListNode* node);
    TlShipListNode* FindShipNode(unsigned shipID);
    CClientGameobj* GetRingGameobj() const;

    // False once the last ship has left and the glow has faded.
    bool UpdateRingGlow(CClientGameobj* nearestApproach, float dt);

    static TradeLaneRingRuntime* FindOrCreate(CClientGameobj* ringGameobj, bool forward,
                                              bool create);

    void ShipLeaveRingEffects(CClientGameobj* ship);
    void PlayTravelEffect(CClientGameobj* ship);
    void PlayLeaveEffects(CClientGameobj* ship);
    void AssignShipToRing(CClientGameobj* ship);
    // Advance riders and return the nearest ship still approaching the ring.
    CClientGameobj* UpdateShips();
    bool KeepAlive(float dt);
    // Recycling keeps the watcher and list sentinel. Shutdown releases both.
    void ResetForReuse();
    void Destruct();

private:
    void PlayEnterEffect(CClientGameobj* ship);
    // The splash ahead of the next ring, once.
    void PlaySplashEffect(CClientGameobj* ship);
    // The exit effect, once.
    void PlayExitEffects(CClientGameobj* ship, bool announce);
    // The next ring of the lane in the node's direction, or null.
    CClientGameobj* NextRingGameobj();
    void MoveShipToNextRing(CClientShipGameobj* ship, CClientGameobj* nextRing);
};

// The HpRightLane (forward) / HpLeftLane position of the ring, cached on the first call for
// the process.
void TradeLaneRingLaneHardpoint(Vector* out, CClientGameobj* ringGameobj, bool forward);

// Identity orientation, translation as the position.
void TradeLaneRingMakeTranslationXform(Transform* out, Vector const* translation);

// The two rings must be neighbours. Mid-lane entry skips the first ring's effects.
bool TradeLaneStartCommand(CClientGameobj* entranceRing, CClientGameobj* secondRing,
                           CClientGameobj* ship, bool midLane);

// Per frame: a player ship that stopped using the lane leaves its node; then every live node
// runs KeepAlive and the ones it rejects go to the free list.
void TradeLaneDetachTick(float dt);

// The ship leaves its node (exit or disrupt effect when it was riding the lane). The entry the
// stop-tradelane paths call (TradeLaneIClientStopTradelane and the CShip client's stop).
void TradeLaneShipStop(CClientGameobj* ship);

// The star system unload: live nodes to the free list with their ships detached, then
// free-list nodes destroyed (Destruct) and freed.
void TradeLaneShutdown();

// IClient GoTradelane: the player's behavior manager hears the trade lane event, then the ship
// uses the lane and TradeLaneStartCommand(ring1, ring2, ship, info->MidLane).
void TradeLaneIClientGoTradelane(GoTradelaneInfo const* info);

// IClient StopTradelane: the trade lane event (leaving) to the player's behavior manager, then
// UseTradelane(false) and TradeLaneShipStop on the ship.
void TradeLaneIClientStopTradelane(unsigned shipID, unsigned entranceID);

// After CShip::GoTradelane succeeds: TradeLaneStartCommand(ringA, ringB, ship, false).
bool TradeLaneShipGoHandler(CClientGameobj* ship, CClientGameobj* ringA,
                            CClientGameobj* ringB);

// A lane ring (de)activated for a ship: leave (activate false) or join
// the node of the ring's lane direction.
void TradeLaneRingSideCommand(CClientGameobj* ringGameobj, unsigned shipID, bool activate);

// IClient SPObjActivate: the object by objectID; a solar gets TradeLaneSolarActivate.
void TradeLaneSPObjActivate(unsigned objectID, bool activate, unsigned shipID);

// The ring's shield sends its online state. A disruption slows both sides and stops
// their active effects. Return true when the disruption count is zero, or preserve
// TradeLaneActive when the ring has no lane equipment.
bool TradeLaneSolarLaneSwitch(CClientGameobj* solarGo, bool shieldOnline);
