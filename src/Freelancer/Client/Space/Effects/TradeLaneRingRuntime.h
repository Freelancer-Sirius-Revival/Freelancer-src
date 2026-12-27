// The effects of ships in trade lanes and the glow of the rings.

#pragma once

#include "EffectCompanion.h"
#include "Space/Objects/GameObj.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <list>

class CClientShipGameobj;
struct GoTradelaneInfo;

// One ring in one direction of travel, with the ships that approach it or ride to it. A ship that
// crosses the ring goes to the record of the next one. Does not own the ring.
struct TradeLaneRingRuntime
{
    TradeLaneRingRuntime() = default;
    ~TradeLaneRingRuntime();
    TradeLaneRingRuntime(TradeLaneRingRuntime const&) = delete;
    TradeLaneRingRuntime& operator=(TradeLaneRingRuntime const&) = delete;

    std::list<WorldObjectID> ShipIDs;  // in the order in which they came
    BaseWatcher RingWatcher;
    bool Forward = false;            // the direction of next_ring; otherwise prev_ring
    // False while a shield of the ring is offline. The ring effect does not start then.
    bool Active = false;
    float GlowMax = 0.0f;            // metres; no glow beyond this
    float GlowMin = 0.0f;            // metres; full glow within this
    float GlowScale = 0.0f;          // 0 to 1
    float GlowRate = 0.0f;           // per second
    // tl_ring_active
    OwnedEffectCompanion Companion;

private:
    void SetGlowRange(float rate, float a, float b);
    float UpdateGlow(float dt, Vector const* ringPosition, Vector const* shipPosition);
    void NotifyGlowScale(float glow);

public:
    // Plays the leave effects for a ship that rides. False, with an error in the log, when the ship
    // is not at this ring.
    bool RemoveShip(CClientGameobj* ship);
    CClientGameobj* GetRingGameobj() const;

    // False when the last ship has left and the glow is gone.
    bool UpdateRingGlow(CClientGameobj const* nearestApproach, float dt);

    static TradeLaneRingRuntime* FindOrCreate(CClientGameobj const* ringGameobj, bool forward,
                                              bool create);

    void ShipLeaveRingEffects(CClientGameobj* ship);
    void PlayTravelEffect(CClientGameobj* ship);
    void PlayLeaveEffects(CClientGameobj* ship);
    void AssignShipToRing(CClientGameobj* ship);
    // Moves on the ships that have crossed the ring. Returns the nearest ship that still approaches
    // it, or null.
    CClientGameobj* UpdateShips();
    bool KeepAlive(float dt);
    // Takes all ships off the ring and ends its effect.
    void ResetForReuse();

private:
    void PlayEnterEffect(CClientGameobj* ship);
    // In front of the next ring.
    void PlaySplashEffect(CClientGameobj* ship);
    void PlayExitEffects(CClientGameobj* ship, bool announce);
    // Null at the end of the lane.
    CClientGameobj* NextRingGameobj();
    void MoveShipToNextRing(CClientShipGameobj* ship, CClientGameobj const* nextRing);
};

// HpRightLane or HpLeftLane, in the frame of the ring. All rings share the positions of the first
// one.
void TradeLaneRingLaneHardpoint(Vector* out, CClientGameobj const* ringGameobj, bool forward);

void TradeLaneRingMakeTranslationXform(Transform* out, Vector const* translation);

// The rings must be neighbours. midLane: the ship starts at the second ring, without the effect of
// entering.
bool TradeLaneStartCommand(CClientGameobj const* entranceRing, CClientGameobj const* secondRing,
                           CClientGameobj* ship, bool midLane);

// Once per frame. Updates all rings and takes the player's ship off its ring when it no longer uses
// the lane.
void TradeLaneDetachTick(float dt);

// The ship leaves its ring.
void TradeLaneShipStop(CClientGameobj* ship);

// At the end of a star system.
void TradeLaneShutdown();

// The server lets a ship use a lane.
void TradeLaneIClientGoTradelane(GoTradelaneInfo const* info);

// The server ends the ride of a ship.
void TradeLaneIClientStopTradelane(WorldObjectID shipID, WorldObjectID entranceID);

// For a ship that has started with CShip::GoTradelane.
bool TradeLaneShipGoHandler(CClientGameobj* ship, CClientGameobj const* ringA,
                            CClientGameobj const* ringB);

// A ship comes to a ring or leaves it.
void TradeLaneRingSideCommand(CClientGameobj const* ringGameobj, WorldObjectID shipID, bool activate);

// The server switches a solar on or off for a ship.
void TradeLaneSPObjActivate(WorldObjectID objectID, bool activate, WorldObjectID shipID);

// A shield of the ring goes offline or comes back. Returns whether the lane works.
bool TradeLaneSolarLaneSwitch(CClientGameobj* solarGo, bool shieldOnline);
