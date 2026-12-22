// The effects of ships in trade lanes and the glow of the rings.

#include "TradeLaneRingRuntime.h"
#include "Common/Solar.h"

#include "CliLauncher.h"
#include "ClientEquipFX.h"
#include "EffectTypes.h"
#include "Common/CliArch.h"
#include "Space/Objects/ClientObjDB.h"
#include "Space/Objects/ClientSolarGameobj.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Server/IServerTypes.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Space/HUD/HUDTarget.h"
#include "NeuroNet/NNArrivalText.h"
#include "ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/UtilityEquip.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
    // Metres per second. The times of the effects assume this speed, also while the ship gets
    // faster and when travel_speed of [TradeLane] differs.
    constexpr float TRADE_LANE_EFFECT_SPEED = 2500.0f;
    constexpr float TRADE_LANE_IDLE_ETA = 100.0f;
    // A slower ship has the time TRADE_LANE_IDLE_ETA.
    constexpr float TRADE_LANE_MIN_ETA_SPEED = 1.0f;
    constexpr float TRADE_LANE_NO_APPROACH_DIST = 1.0e7f;
    // A ring without ships is kept until its glow is below this.
    constexpr float TRADE_LANE_GLOW_ALIVE = 0.001f;

    // The effects that a ship has played at the current ring. Entering and leaving also prevent the
    // splash.
    enum TradeLaneOneShotFlag
    {
        TRADE_LANE_PLAYED_SPLASH = 1,
        TRADE_LANE_PLAYED_ENTER = 2,
        TRADE_LANE_PLAYED_EXIT = 4
    };

    // In use, and free to use again.
    std::list<TradeLaneRingRuntime*> s_LiveRings;
    std::list<TradeLaneRingRuntime*> s_FreeRings;

    // The hardpoints HpRightLane and HpLeftLane.
    bool s_TlHPCached = false;
    Vector s_TlHPRight = {};
    Vector s_TlHPLeft = {};

} // namespace

// Null when the ring is gone.
CClientGameobj* TradeLaneRingRuntime::GetRingGameobj() const
{
    return static_cast<CClientGameobj*>(WatchedObject(RingWatcher));
}

namespace
{
    // Null when the object is not a solar.
    CSolar* TlNarrowSolar(CClientGameobj* gameobj)
    {
        if (gameobj == nullptr)
            return nullptr;
        CObject* const obj = gameobj->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SOLAR))
            return nullptr;
        return static_cast<CSolar*>(obj);
    }

    // Null for a ring without trade lane equipment.
    // Retail: 0x005140c0
    Archetype::CCliTradeLaneArchetype* TlTradeLaneCompanion(CClientGameobj* ringGameobj)
    {
        CSolar* const solar = TlNarrowSolar(ringGameobj);
        CEquip const* const equip = solar->GetEquipManager().FindFirst(EQUIP_TYPE_TRADE_LANE);
        if (equip == nullptr)
            return nullptr;
        Archetype::CEquipmentArchetype const* const arch = equip->EquipArch();
        if (arch == nullptr)
            return nullptr;
        return static_cast<Archetype::CCliTradeLaneArchetype*>(arch->Companion);
    }

    CClientGameobj* TlPlayerGameobj()
    {
        return static_cast<CClientGameobj*>(GetPlayerObjRW());
    }

} // namespace

namespace
{
    // An effect in front of the camera of the player.
    void TlPlayerCameraOneShot(CClientGameobj* ship, IDString const* id)
    {
        float radius = 0.0f;
        Vector center = {};
        ship->GetPhysicalRadius(radius, center);
        Transform xform;
        TransformSetIdentity(xform);
        xform.translation.z = -radius;
        Vector const velocity = {0.0f, 0.0f, 0.0f};
        CLI_EFFECT_FACTORY_CAMERA_PARTICLES.CreateWorldEffectFromID(id, &xform, &velocity,
                                                                    nullptr);
    }
} // namespace

// A rate of 0 or less stops the glow from changing. FindOrCreate passes 0 (CB-205).
// Retail: 0x004fcbf0
void TradeLaneRingRuntime::SetGlowRange(float rate, float a, float b)
{
    GlowMax = b;
    GlowMin = a;
    if (a > b)
    {
        GlowMin = b;
        GlowMax = a;
    }
    if (rate > 0.0f)
        GlowRate = rate;
    else
        GlowRate = 0.0f;
}

// 1 inside GlowMin, 0 beyond GlowMax. Changes by GlowRate per second.
// Retail: 0x004fcc40
float TradeLaneRingRuntime::UpdateGlow(float dt, Vector const* ringPosition, Vector const* shipPosition)
{
    float target = 0.0f;
    if (shipPosition != nullptr)
    {
        float const distance = Length(*ringPosition - *shipPosition);
        if (distance <= GlowMin)
            target = 1.0f;
        else if (distance < GlowMax)
            target = 1.0f - (distance - GlowMin) / (GlowMax - GlowMin);
    }

    float const step = dt * GlowRate;
    if (GlowScale < target)
        GlowScale = std::min<float>(GlowScale + step, target);
    else
        GlowScale = std::max<float>(GlowScale - step, target);
    return GlowScale;
}

// Retail: 0x00514050
void TradeLaneRingRuntime::NotifyGlowScale(float glow)
{
    CEffectBase* const effect = Companion.Effect;
    if (effect == nullptr)
        return;
    effect->SetIntensity(glow);
}

// The next ring in the direction of travel. Null at the end of the lane and when this ring is
// destroyed.
// Retail: 0x00514260
CClientGameobj* TradeLaneRingRuntime::NextRingGameobj()
{
    unsigned nextID = 0;
    if (GetRingGameobj()->TraverseRings(nextID, Forward) != 0)
        return nullptr;
    float health = 1.0f;
    GetRingGameobj()->GetStatus(health);
    if (health == 0.0f)
        return nullptr;
    return ClientObjDB_FindObject(nextID, ClientGameobjKind::SOLAR);
}

// Ends the travel effects of the ship and forgets its ring.
// Retail: 0x005139d0
void TradeLaneRingRuntime::ShipLeaveRingEffects(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    if (ship == TlPlayerGameobj())
    {
        shipGameobj->TradeLaneTunnelCompanion.StopAndClear();
        shipGameobj->ClearTradeLaneShipFlags(TRADE_LANE_FLAG_TUNNEL_FX);
    }
    EffectCompanion* const lane = &shipGameobj->TradeLaneShipCompanion;
    if (CreateEffectCompanionAlive(lane))
        ship->RemoveEffect(lane);
    shipGameobj->ResetTradeLaneFlags();
    shipGameobj->TradeLaneRing = nullptr;
}

// tl_player_enter, or tl_ship_enter for other ships and without the first. A ship that enters has
// no splash at the first ring.
// Retail: 0x005145a0
void TradeLaneRingRuntime::PlayEnterEffect(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    bool const player = ship == TlPlayerGameobj();
    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
    if ((shipGameobj->GetTradeLaneOneshotFlags() & TRADE_LANE_PLAYED_ENTER) != 0)
        return;
    shipGameobj->AddTradeLaneOneshotFlags(TRADE_LANE_PLAYED_SPLASH | TRADE_LANE_PLAYED_ENTER);
    IDString const* id = &companion->ShipEnter;
    if (player && !companion->PlayerEnter.IsEmpty())
        id = &companion->PlayerEnter;
    Transform xform;
    TransformSetIdentity(xform);
    long const index = ship->GetIndex();
    if (id->IsEmpty())
        return;
    CLI_EFFECT_FACTORY_STANDARD.CreateEffectOneShotOn(FindEffectArch(&id->ID), ship,
                                                (int)index, &xform, nullptr);
}

// The player sees a tunnel along the lane, other ships carry an effect.
// Retail: 0x00514750
void TradeLaneRingRuntime::PlayTravelEffect(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    bool const player = ship == TlPlayerGameobj();
    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
    if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_TRAVEL_FX) != 0)
        return;
    shipGameobj->AddTradeLaneShipFlags(TRADE_LANE_FLAG_TRAVEL_FX);
    if (player)
    {
        Transform const& ringXform = GetRingGameobj()->GetTransform();
        Transform xform;
        xform.rotation = ringXform.rotation;
        if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_FORWARD) == 0)
        {
            xform.rotation.e[0][2] = -xform.rotation.e[0][2];
            xform.rotation.e[1][2] = -xform.rotation.e[1][2];
            xform.rotation.e[2][2] = -xform.rotation.e[2][2];
        }
        Vector const& pos = ship->GetPosition();
        xform.translation = pos;
        CLI_EFFECT_FACTORY_TUNNEL.CreateEffectFromID(&companion->PlayerTravel,
                                                     ship, INVALID_INSTANCE_INDEX, &xform, &shipGameobj->TradeLaneTunnelCompanion);
        return;
    }
    Transform xform;
    TransformSetIdentity(xform);
    long const index = ship->GetIndex();
    CLI_EFFECT_FACTORY_STANDARD.CreateEffectFromID(&companion->ShipTravel, ship,
                                              (int)index, &xform,
                                              &shipGameobj->TradeLaneShipCompanion);
}

// tl_player_splash in front of the camera, or tl_ship_splash at the ring.
// Retail: 0x00514960
void TradeLaneRingRuntime::PlaySplashEffect(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    if ((shipGameobj->GetTradeLaneOneshotFlags() & TRADE_LANE_PLAYED_SPLASH) != 0)
        return;
    shipGameobj->AddTradeLaneOneshotFlags(TRADE_LANE_PLAYED_SPLASH);
    bool const player = ship == TlPlayerGameobj();
    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
    if (player && !companion->PlayerSplash.IsEmpty())
    {
        TlPlayerCameraOneShot(ship, &companion->PlayerSplash);
        return;
    }
    CClientGameobj* const ringGo = GetRingGameobj();
    Vector hpLocal;
    TradeLaneRingLaneHardpoint(&hpLocal, ringGo,
                               (shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_FORWARD) != 0);
    Transform const* const ringXform = &ringGo->GetTransform();
    Vector const hpWorld = TransformPoint(*ringXform, hpLocal);
    Transform xform;
    TransformSetIdentity(xform);
    xform.translation = hpWorld;
    Vector const velocity = {0.0f, 0.0f, 0.0f};
    IDString const* const id = &companion->ShipSplash;
    if (id->IsEmpty())
        return;
    CLI_EFFECT_FACTORY_STANDARD.CreateEffectWorldOneShotOn(FindEffectArch(&id->ID), &xform,
                                                     &velocity, nullptr);
}

// tl_player_exit in front of the camera, or tl_ship_exit at the ship. announce: the player also
// reads where the lane has ended.
// Retail: 0x00514bf0
void TradeLaneRingRuntime::PlayExitEffects(CClientGameobj* ship, bool announce)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    if ((shipGameobj->GetTradeLaneOneshotFlags() & TRADE_LANE_PLAYED_EXIT) != 0)
        return;
    shipGameobj->AddTradeLaneOneshotFlags(TRADE_LANE_PLAYED_SPLASH | TRADE_LANE_PLAYED_EXIT);
    bool const player = ship == TlPlayerGameobj();
    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
    if (player)
    {
        if (announce)
        {
            CSolar* const solar = TlNarrowSolar(GetRingGameobj());
            if (solar != nullptr)
            {
                unsigned const nameIDs = solar->GetTradelaneSpaceName();
                if (nameIDs != 0)
                    NNArrivalTextShowNamed(nameIDs);
            }
        }
        shipGameobj->TradeLaneTunnelCompanion.StopAndClear();
        shipGameobj->ClearTradeLaneShipFlags(TRADE_LANE_FLAG_TUNNEL_FX);
    }
    EffectCompanion* const lane = &shipGameobj->TradeLaneShipCompanion;
    if (CreateEffectCompanionAlive(lane))
        ship->RemoveEffect(lane);
    if (player && !companion->PlayerExit.IsEmpty())
    {
        TlPlayerCameraOneShot(ship, &companion->PlayerExit);
        return;
    }
    Transform xform;
    TransformSetIdentity(xform);
    long const index = ship->GetIndex();
    IDString const* const id = &companion->ShipExit;
    if (id->IsEmpty())
        return;
    CLI_EFFECT_FACTORY_STANDARD.CreateEffectOneShotOn(FindEffectArch(&id->ID), ship,
                                                (int)index, &xform, nullptr);
}

// The ship leaves the lane early. While the lane works this is a normal exit, otherwise
// tl_player_disrupt or tl_ship_disrupt is played.
// Retail: 0x00514f20
void TradeLaneRingRuntime::PlayLeaveEffects(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    if ((shipGameobj->GetTradeLaneOneshotFlags() & TRADE_LANE_PLAYED_EXIT) != 0)
        return;
    // The ring can be deleted before the ship leaves it.
    if (GetRingGameobj() == nullptr)
        return;
    bool const player = ship == TlPlayerGameobj();
    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
    if (player)
    {
        shipGameobj->ClearTradeLaneShipFlags(TRADE_LANE_FLAG_TUNNEL_FX);
        shipGameobj->TradeLaneTunnelCompanion.StopAndClear();
    }
    EffectCompanion* const lane = &shipGameobj->TradeLaneShipCompanion;
    if (CreateEffectCompanionAlive(lane))
        ship->RemoveEffect(lane);
    CClientSolarGameobj const* const shipRingGo =
        static_cast<CClientSolarGameobj const*>(shipGameobj->TradeLaneRing->GetRingGameobj());
    if (shipRingGo->TradeLaneActive)
    {
        PlayExitEffects(ship, false);
    }
    else if (ship == TlPlayerGameobj() &&
             !companion->PlayerDisrupt.IsEmpty())
    {
        TlPlayerCameraOneShot(ship, &companion->PlayerDisrupt);
    }
    else
    {
        Transform xform;
        TransformSetIdentity(xform);
        long const index = ship->GetIndex();
        IDString const* const id = &companion->ShipDisrupt;
        if (!id->IsEmpty())
            CLI_EFFECT_FACTORY_STANDARD.CreateEffectOneShotOn(FindEffectArch(&id->ID), ship,
                                                        (int)index, &xform, nullptr);
    }
    shipGameobj->AddTradeLaneOneshotFlags(TRADE_LANE_PLAYED_SPLASH | TRADE_LANE_PLAYED_EXIT);
}

bool TradeLaneRingRuntime::RemoveShip(CClientGameobj* ship)
{
    std::list<unsigned>::iterator const it = std::find(ShipIDs.begin(), ShipIDs.end(), ship->GetID());
    if (it == ShipIDs.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__, "bad things (tm)");
        return false;
    }

    if ((static_cast<CClientShipGameobj*>(ship)->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
        PlayLeaveEffects(ship);
    ShipLeaveRingEffects(ship);
    ShipIDs.erase(it);
    return true;
}

// The travel effect continues from ring to ring.
// Retail: 0x005142e0
void TradeLaneRingRuntime::AssignShipToRing(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    TradeLaneRingRuntime* const old = shipGameobj->TradeLaneRing;
    if (old != nullptr)
    {
        if (old == this)
        {
            if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                PlayTravelEffect(ship);
            return;
        }
        old->RemoveShip(ship);
    }
    shipGameobj->TradeLaneRing = this;
    shipGameobj->ClearTradeLaneOneshotFlags(TRADE_LANE_PLAYED_SPLASH | TRADE_LANE_PLAYED_EXIT);
    if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
        PlayTravelEffect(ship);
    ShipIDs.push_back(ship->GetID());
}

// nextRing is null at the end of the lane, where the ride ends.
void TradeLaneRingRuntime::MoveShipToNextRing(CClientShipGameobj* ship, CClientGameobj* nextRing)
{
    ship->TradeLaneRing = nullptr;
    // A ring without trade lane equipment ends the lane too.
    TradeLaneRingRuntime* const newRing =
        (nextRing != nullptr) ? FindOrCreate(nextRing, Forward, true) : nullptr;
    if (newRing != nullptr)
    {
        if ((ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_TRAVEL_FX) != 0 && ship == TlPlayerGameobj())
            ship->AddTradeLaneShipFlags(TRADE_LANE_FLAG_TUNNEL_FX);
        newRing->AssignShipToRing(ship);
    }
    else if (nextRing != nullptr)
    {
        // The splash was played instead of an exit effect.
        ShipLeaveRingEffects(ship);
    }
    else
    {
        ship->ResetTradeLaneFlags();
    }
}

// A ship that has crossed the plane of the ring goes on to the next one.
// Retail: 0x005163e0
CClientGameobj* TradeLaneRingRuntime::UpdateShips()
{
    CClientGameobj* nearestApproach = nullptr;
    float nearestDist = TRADE_LANE_NO_APPROACH_DIST;
    std::list<unsigned>::iterator next = ShipIDs.begin();
    while (next != ShipIDs.end())
    {
        std::list<unsigned>::iterator const it = next++;
        CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
            ClientObjDB_FindObject(*it, ClientGameobjKind::SHIP));
        if (ship == nullptr)
        {
            ShipIDs.erase(it);
            continue;
        }
        Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
        if (ship->TradeLaneRing != this)
        {
            ShipIDs.erase(it);
            continue;
        }

        Vector const& ringPos = GetRingGameobj()->GetPosition();
        Vector const& shipPos = ship->GetPosition();
        float const dist = Length(shipPos - ringPos);

        bool const riding = (ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0;
        float const speed = riding ? TRADE_LANE_EFFECT_SPEED : Length(ship->GetVelocity());
        float secondsToRing = TRADE_LANE_IDLE_ETA;
        if (speed > TRADE_LANE_MIN_ETA_SPEED)
            secondsToRing = dist / speed;

        // The distance includes the sideways one. The player's ship can be this close while it
        // still lines up, before the ride starts.
        if (secondsToRing < companion->SecsBeforeEnter &&
            (riding || ship != TlPlayerGameobj()))
        {
            PlayEnterEffect(ship);
        }

        if (!riding)
        {
            if (dist < nearestDist)
            {
                nearestDist = dist;
                nearestApproach = ship;
            }
            continue;
        }

        CClientGameobj* const nextRing = NextRingGameobj();
        if (nextRing != nullptr)
        {
            if (secondsToRing < companion->SecsBeforeSplash)
                PlaySplashEffect(ship);
        }
        else if (secondsToRing < companion->SecsBeforeExit)
        {
            PlayExitEffects(ship, true);
        }

        // Ships behind the ring belong to the next one.
        bool positiveZ = true;
        GetRingGameobj()->GetRingSide(ship->GetTransform(), &positiveZ);
        bool const approachPositiveZ = (ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_APPROACH_POSITIVE_Z) != 0;
        if (positiveZ != approachPositiveZ)
        {
            ShipIDs.erase(it);
            MoveShipToNextRing(ship, nextRing);
        }
    }
    return nearestApproach;
}

// Only a ship that comes closer lights the ring again.
bool TradeLaneRingRuntime::UpdateRingGlow(CClientGameobj* nearestApproach, float dt)
{
    CClientGameobj* const ringGo = GetRingGameobj();
    Vector hpLocal;
    TradeLaneRingLaneHardpoint(&hpLocal, ringGo, Forward);
    Vector hpWorld = TransformPoint(ringGo->GetTransform(), hpLocal);
    Transform probe;
    TradeLaneRingMakeTranslationXform(&probe, &hpWorld);

    Vector const* probeShip = nullptr;
    if (nearestApproach != nullptr)
    {
        probeShip = &nearestApproach->GetPosition();
        if (!CreateEffectCompanionAlive(&Companion) && Active)
        {
            Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
            Transform xform;
            TradeLaneRingMakeTranslationXform(&xform, &hpLocal);
            CClientGameobj* const owner = GetRingGameobj();
            long const index = GetRingGameobj()->GetIndex();
            CLI_EFFECT_FACTORY_STANDARD.CreateEffectFromID(&companion->RingActive,
                                                      owner, (int)index, &xform, &Companion);
        }
    }

    float const glow = UpdateGlow(dt, &probe.translation, probeShip);
    if (ShipIDs.empty() && !(glow > TRADE_LANE_GLOW_ALIVE))
        return false;
    NotifyGlowScale(glow);
    return true;
}

// Retail: 0x00513b40
bool TradeLaneRingRuntime::KeepAlive(float dt)
{
    if (GetRingGameobj() == nullptr)
        return false;
    CClientGameobj* const nearestApproach = UpdateShips();
    return UpdateRingGlow(nearestApproach, dt);
}

// Retail: 0x005137c0
void TradeLaneRingRuntime::ResetForReuse()
{
    for (unsigned const shipID : ShipIDs)
    {
        CClientGameobj* const ship = ClientObjDB_FindObject(shipID, ClientGameobjKind::SHIP);
        if (ship != nullptr)
            ShipLeaveRingEffects(ship);
    }
    ShipIDs.clear();
    Companion.StopAndClear();
}

// Retail: 0x00515730
TradeLaneRingRuntime::~TradeLaneRingRuntime()
{
    ResetForReuse();
}

namespace
{
    // Tells the autopilot of the player's ship.
    void TlNotifyPlayerBehavior(BehaviorTradelaneEvent* block)
    {
        CClientGameobj* const player = TlPlayerGameobj();
        if (player == nullptr)
            return;
        CObject* const playerObj = player->GetObject();
        CEqObj* const playerEq = ObjectCast<CEqObj>(playerObj, CObject::CLASS_EQ_OBJ);
        IBehaviorManager* const behavior = playerEq->GetBehaviorInterface();
        if (behavior == nullptr)
            return;
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_TRADELANE;
        event.Data = block;
        behavior->OnEvent(&event);
    }

    // Null when the object is not a ship.
    CShip* TlNarrowShip(CClientGameobj* gameobj)
    {
        CObject* const obj = gameobj->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SHIP))
            return nullptr;
        return static_cast<CShip*>(obj);
    }
} // namespace

// Retail: 0x00514010
void TradeLaneRingMakeTranslationXform(Transform* out, Vector const* translation)
{
    MatrixSetIdentity(out->rotation);
    out->translation = *translation;
}

// The first ring gives the positions for all rings.
// Retail: 0x00514110
void TradeLaneRingLaneHardpoint(Vector* out, CClientGameobj* ringGameobj, bool forward)
{
    if (!s_TlHPCached)
    {
        s_TlHPCached = true;
        long hpHandle = 0;
        HardpointInfo hpInfo = {};
        FindHardpointPS(ringGameobj->GetIndex(), "HpRightLane", hpHandle, hpInfo);
        s_TlHPRight = hpInfo.Position;
        FindHardpointPS(ringGameobj->GetIndex(), "HpLeftLane", hpHandle, hpInfo);
        s_TlHPLeft = hpInfo.Position;
    }
    if (forward)
        *out = s_TlHPRight;
    else
        *out = s_TlHPLeft;
}

// A new ring reuses a free one when there is one.
// Retail: 0x00515200
TradeLaneRingRuntime* TradeLaneRingRuntime::FindOrCreate(CClientGameobj* ringGameobj,
                                                         bool forward,
                                                         bool create)
{
    if (!TlNarrowSolar(ringGameobj)->IsLaneRing())
        return nullptr;

    for (TradeLaneRingRuntime* const liveRing : s_LiveRings)
    {
        if (liveRing->GetRingGameobj() == ringGameobj && liveRing->Forward == forward)
            return liveRing;
    }
    if (!create)
        return nullptr;

    // A ring without trade lane equipment has no effects.
    if (TlTradeLaneCompanion(ringGameobj) == nullptr)
        return nullptr;

    TradeLaneRingRuntime* ring = nullptr;
    if (s_FreeRings.empty())
    {
        ring = new TradeLaneRingRuntime;
    }
    else
    {
        ring = s_FreeRings.front();
        s_FreeRings.pop_front();
    }

    ring->Active = true;
    CWatchable const* const watchTarget = ringGameobj;
    ring->RingWatcher.Set(watchTarget);
    ring->Forward = forward;

    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(ring->GetRingGameobj());

    // Fills the positions of the hardpoints; the result is not used.
    Vector hpLocal;
    TradeLaneRingLaneHardpoint(&hpLocal, ring->GetRingGameobj(), ring->Forward);
    Vector hpWorld = TransformPoint(ring->GetRingGameobj()->GetTransform(), hpLocal);
    Transform unused;
    TradeLaneRingMakeTranslationXform(&unused, &hpWorld);

    ring->GlowScale = 0.0f;
    ring->SetGlowRange(0.0f, companion->ActivationEnd, companion->ActivationStart);

    s_LiveRings.push_front(ring);
    return ring;
}

// A ship that starts in the middle of the lane begins at the second ring, without the effect of
// entering.
// Retail: 0x00515890
bool TradeLaneStartCommand(CClientGameobj* entranceRing, CClientGameobj* secondRing,
                           CClientGameobj* ship, bool midLane)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    unsigned nextID = 0;
    bool forward = true;
    if (entranceRing->TraverseRings(nextID, true) < 0 || nextID != secondRing->GetID())
    {
        forward = false;
        if (entranceRing->TraverseRings(nextID, false) < 0 || nextID != secondRing->GetID())
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
                  "server passed non-contigious ring information.... start tradlane command ignored");
            return false;
        }
    }

    CClientGameobj* const anchor = midLane ? secondRing : entranceRing;
    TradeLaneRingRuntime* const newRing = TradeLaneRingRuntime::FindOrCreate(anchor, forward, true);
    // A ring without trade lane equipment.
    if (newRing == nullptr)
        return false;

    TradeLaneRingRuntime* old = shipGameobj->TradeLaneRing;
    if (old != nullptr && old != newRing)
    {
        old->RemoveShip(ship);
    }

    // The side of the second ring on which the ship is now. When this changes at a later ring, the
    // ship has crossed it.
    bool approachPositiveZ = false;
    secondRing->GetRingSide(ship->GetTransform(), &approachPositiveZ);
    unsigned char flags = shipGameobj->GetTradeLaneShipFlags();
    flags &= ~(TRADE_LANE_FLAG_FORWARD | TRADE_LANE_FLAG_APPROACH_POSITIVE_Z);
    flags |= TRADE_LANE_FLAG_RIDING;
    if (newRing->Forward)
        flags |= TRADE_LANE_FLAG_FORWARD;
    if (approachPositiveZ)
        flags |= TRADE_LANE_FLAG_APPROACH_POSITIVE_Z;
    shipGameobj->SetTradeLaneShipFlags(flags);
    if (midLane)
        shipGameobj->AddTradeLaneOneshotFlags(TRADE_LANE_PLAYED_ENTER);

    TradeLaneRingRuntime* const current = shipGameobj->TradeLaneRing;
    if (current != nullptr)
    {
        if (current == newRing)
        {
            if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                newRing->PlayTravelEffect(ship);
            return true;
        }
        current->RemoveShip(ship);
    }

    shipGameobj->TradeLaneRing = newRing;
    shipGameobj->ClearTradeLaneOneshotFlags(TRADE_LANE_PLAYED_SPLASH | TRADE_LANE_PLAYED_EXIT);
    if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
        newRing->PlayTravelEffect(ship);
    newRing->ShipIDs.push_back(ship->GetID());
    return true;
}

// Retail: 0x00515e20
void TradeLaneShipStop(CClientGameobj* ship)
{
    TradeLaneRingRuntime* const ring = static_cast<CClientShipGameobj*>(ship)->TradeLaneRing;
    if (ring != nullptr)
        ring->RemoveShip(ship);
}

bool TradeLaneShipGoHandler(CClientGameobj* ship, CClientGameobj* ringA,
                            CClientGameobj* ringB)
{
    return TradeLaneStartCommand(ringA, ringB, ship, false);
}

// Retail: 0x005135b0
void TradeLaneDetachTick(float dt)
{
    CClientShipGameobj* const player = static_cast<CClientShipGameobj*>(TlPlayerGameobj());
    if (player != nullptr)
    {
        CShip* const playerShip = TlNarrowShip(player);
        if (playerShip != nullptr && !playerShip->IsUsingTradelane() &&
            (player->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
        {
            TradeLaneRingRuntime* const ring = player->TradeLaneRing;
            if (ring != nullptr)
                ring->RemoveShip(player);
            player->TradeLaneShipCompanion.StopAndClear();
            player->TradeLaneTunnelCompanion.StopAndClear();
        }
    }

    std::list<TradeLaneRingRuntime*>::iterator it = s_LiveRings.begin();
    while (it != s_LiveRings.end())
    {
        TradeLaneRingRuntime* const ring = *it;
        if (ring->KeepAlive(dt))
        {
            ++it;
            continue;
        }
        it = s_LiveRings.erase(it);
        s_FreeRings.push_back(ring);
        ring->ResetForReuse();
    }
}

// Retail: 0x00515500
void TradeLaneShutdown()
{
    s_FreeRings.splice(s_FreeRings.begin(), s_LiveRings);
    for (TradeLaneRingRuntime* const ring : s_FreeRings)
        delete ring;
    s_FreeRings.clear();
}

// A ship that is released updates the glow of its old ring at once.
// Retail: 0x00516060
void TradeLaneRingSideCommand(CClientGameobj* ringGameobj, unsigned shipID, bool activate)
{
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
        ClientObjDB_FindObject(shipID, ClientGameobjKind::SHIP));
    if (ship == nullptr)
        return;

    if (!activate)
    {
        TradeLaneRingRuntime* const ring = ship->TradeLaneRing;
        if (ring == nullptr)
            return;
        if (!ring->RemoveShip(ship) || ring->GetRingGameobj() == nullptr)
            return;
        CClientGameobj* const nearestApproach = ring->UpdateShips();
        ring->UpdateRingGlow(nearestApproach, 0.0f);
        return;
    }

    if (ship->TradeLaneRing != nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "tradelane activate: server activating a tradelane twice for the same ship. ignoring. ");
        TradeLaneRingRuntime* const old = ship->TradeLaneRing;
        if (old->RemoveShip(ship))
            old->KeepAlive(0.0f);
    }

    bool direction = false;
    if (ringGameobj->GetLaneDirection(ship->GetTransform(), &direction) != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              " couldnt find lane direction for activation effect. ignoring. ");
        return;
    }
    TradeLaneRingRuntime* const newRing =
        TradeLaneRingRuntime::FindOrCreate(ringGameobj, direction, true);
    if (newRing != nullptr)
        newRing->AssignShipToRing(ship);
}

// Retail: 0x005484c0
void CClientGameobj::TradeLaneSolarActivate(bool activate, unsigned shipID)
{
    CObject* const obj = GetObject();
    CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
    if (solar->IsLaneRing())
        TradeLaneRingSideCommand(this, shipID, activate);
    if (!SinglePlayer())
        solar->Activate(activate, shipID);
}

namespace
{
    // The light equipment of the ring.
    void SetLaneRingLights(CClientGameobj* solarGo, bool on)
    {
        CEqObj* const eqObj = solarGo->GetEqObject();
        if (eqObj == nullptr)
            return;
        EquipManager& equipment = eqObj->GetEquipManager();
        EquipTraverser walk(EQUIP_TYPE_LIGHT);
        for (CEquip* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
        {
            CELightEquip* const light = CELightEquip::Cast(equip);
            if (light != nullptr)
                light->Activate(on);
        }
    }
} // namespace

// Retail: 0x00516910
bool TradeLaneSolarLaneSwitch(CClientGameobj* solarGo, bool shieldOnline)
{
    CClientEquip* wrapper = nullptr;
    for (CClientEquip* const candidate : static_cast<CClientEquippedObj*>(solarGo)->EquipFX)
    {
        if (CETradeLaneEquip::Cast(candidate->GetEquip()) != nullptr)
        {
            wrapper = candidate;
            break;
        }
    }

    // Without trade lane equipment nothing changes.
    if (wrapper == nullptr)
        return static_cast<CClientSolarGameobj*>(solarGo)->TradeLaneActive;

    CliTradeLaneEquipFXStepDisruptionCount(wrapper, shieldOnline);

    // The lights are off while a shield is offline, and on again afterwards (CB-140).
    SetLaneRingLights(solarGo, CliTradeLaneEquipFXDisruptionCount(wrapper) == 0);

    // Both directions, when ships use them.
    bool const laneActive = CliTradeLaneEquipFXDisruptionCount(wrapper) == 0;
    bool const directions[2] = {true, false};
    for (int index = 0; index < 2; ++index)
    {
        TradeLaneRingRuntime* const ring = TradeLaneRingRuntime::FindOrCreate(solarGo, directions[index], false);
        if (ring == nullptr)
            continue;
        ring->Active = laneActive;
        if (laneActive)
            continue;
        if (CreateEffectCompanionAlive(&ring->Companion))
            ring->Companion.StopAndClear();
    }
    return laneActive;
}

// Retail: 0x0053d940
void TradeLaneSPObjActivate(unsigned objectID, bool activate, unsigned shipID)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, ClientGameobjKind::NONE);
    if (go == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "SPObjActivate failed... probably jump-gate in old system closing?\n");
        return;
    }
    if (go->GetManagerKind() == ClientGameobjKind::SOLAR)
    {
        go->TradeLaneSolarActivate(activate, shipID);
        return;
    }
    if (go->GetManagerKind() == ClientGameobjKind::SHIP)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Combat mode no longer supported! (Ignorable)");
    }
}

void TradeLaneIClientGoTradelane(GoTradelaneInfo const* info)
{
    // For the autopilot.
    BehaviorTradelaneEvent block;
    block.EnteringLane = 1;
    block.ExitRequested = 0;
    block.MidLane = (unsigned char)info->MidLane;
    block.SpawnOffset = 0.0f;
    block.Field_0x08 = 0;
    block.ShipID = info->ObjectID;
    block.EntranceID = info->TradelaneRing1;
    block.ExitID = info->TradelaneRing2;
    TlNotifyPlayerBehavior(&block);

    CClientGameobj* const ship = ClientObjDB_FindObject(info->ObjectID, ClientGameobjKind::SHIP);
    if (ship != nullptr)
    {
        CShip* const shipObj = TlNarrowShip(ship);
        if (shipObj != nullptr)
            shipObj->UseTradelane(true);
    }
    CClientGameobj* const ring1 = ClientObjDB_FindObject(info->TradelaneRing1, ClientGameobjKind::SOLAR);
    CClientGameobj* const ring2 = ClientObjDB_FindObject(info->TradelaneRing2, ClientGameobjKind::SOLAR);
    if (ship != nullptr && ring1 != nullptr && ring2 != nullptr)
        TradeLaneStartCommand(ring1, ring2, ship, info->MidLane);
}

void TradeLaneIClientStopTradelane(unsigned shipID, unsigned entranceID)
{
    // For the autopilot.
    BehaviorTradelaneEvent block;
    block.EnteringLane = 0;
    block.ExitRequested = 0;
    block.MidLane = 0;
    block.SpawnOffset = 0.0f;
    block.Field_0x08 = 0;
    block.ShipID = shipID;
    block.EntranceID = entranceID;
    block.ExitID = 0;
    TlNotifyPlayerBehavior(&block);

    CClientGameobj* const ship = ClientObjDB_FindObject(shipID, ClientGameobjKind::SHIP);
    if (ship == nullptr)
        return;
    CShip* const shipObj = TlNarrowShip(ship);
    if (shipObj != nullptr)
        shipObj->UseTradelane(false);
    TradeLaneShipStop(ship);
}
