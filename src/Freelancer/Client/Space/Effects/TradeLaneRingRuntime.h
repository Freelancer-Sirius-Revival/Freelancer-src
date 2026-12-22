// Declarations of the client trade lane ring runtime: the per-ring-side record and the entry
// points that start, stop and tick a ship on a lane.
//
// Retail: freelancer.exe, Client\Space\tradelane.cpp.

#pragma once

#include "Space/Objects/GameObj.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <list>

class CClientShipGameobj; // ClientShipGameobj.h
struct GoTradelaneInfo;

// One record per ring and travel direction. Approaching ships drive the glow.
// Riders transfer to the next ring's record on crossing the ring plane. The watcher borrows
// the solar.
struct TradeLaneRingRuntime
{
    TradeLaneRingRuntime() = default;
    // Takes every ship off the ring and stops the ring's effect.
    ~TradeLaneRingRuntime();
    TradeLaneRingRuntime(TradeLaneRingRuntime const&) = delete;
    TradeLaneRingRuntime& operator=(TradeLaneRingRuntime const&) = delete;

    std::list<unsigned> ShipIDs;     // the ships that approach or ride, in the order they came
    BaseWatcher RingWatcher;         // the ring gameobj's watchable
    bool Forward = false;            // next_ring when set, prev_ring otherwise
    // A disruption prevents the ring from restarting tl_ring_active.
    bool Active = false;
    // The glow fade block SetGlowRange / UpdateGlow run on.
    float GlowMax = 0.0f;            // the larger of ActivationStart / ActivationEnd
    float GlowMin = 0.0f;            // the smaller
    float GlowScale = 0.0f;          // the current value
    float GlowRate = 0.0f;           // the fade rate (per second)
    // The ring's tl_ring_active effect.
    EffectCompanion Companion = {};

private:
    void SetGlowRange(float rate, float a, float b);
    // Fade towards full intensity inside GlowMin and zero beyond GlowMax.
    float UpdateGlow(float dt, Vector const* ringPosition, Vector const* shipPosition);
    void NotifyGlowScale(float glow);

public:
    // Take ship off the ring: the leave effects when it rides, then the travel effects end. A
    // ship that is not listed is reported and left as it is; false then.
    bool RemoveShip(CClientGameobj* ship);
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
    // Take every ship off the ring and stop the ring's effect.
    void ResetForReuse();

private:
    void PlayEnterEffect(CClientGameobj* ship);
    // The splash ahead of the next ring, once.
    void PlaySplashEffect(CClientGameobj* ship);
    // The exit effect, once.
    void PlayExitEffects(CClientGameobj* ship, bool announce);
    // The next ring of the lane in the record's direction, or null.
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

// Per frame: a player ship that stopped using the lane leaves its record; then every live record
// runs KeepAlive and the ones it rejects go to the free list.
void TradeLaneDetachTick(float dt);

// The ship leaves its record (exit or disrupt effect when it was riding the lane). The entry the
// stop-tradelane paths call (TradeLaneIClientStopTradelane and the CShip client's stop).
void TradeLaneShipStop(CClientGameobj* ship);

// The star system unload: every ship leaves its ring and every ring record is deleted.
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
// the record of the ring's lane direction.
void TradeLaneRingSideCommand(CClientGameobj* ringGameobj, unsigned shipID, bool activate);

// IClient SPObjActivate: the object by objectID; a solar gets TradeLaneSolarActivate.
void TradeLaneSPObjActivate(unsigned objectID, bool activate, unsigned shipID);

// The ring's shield sends its online state. A disruption slows both sides and stops
// their active effects. Return true when the disruption count is zero, or preserve
// TradeLaneActive when the ring has no lane equipment.
bool TradeLaneSolarLaneSwitch(CClientGameobj* solarGo, bool shieldOnline);
