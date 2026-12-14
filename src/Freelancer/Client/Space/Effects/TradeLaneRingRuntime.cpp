// The client trade lane ring runtime: ships riding a lane, the ring glow and lane effects, and
// the IClient entry points that drive them.
//
// The solar activate hook is CClientGameobj::TradeLaneSolarActivate. The structures are
// declared in TradeLaneRingRuntime.h.
//
// Retail: freelancer.exe, Client\Space\tradelane.cpp.

#include "TradeLaneRingRuntime.h"
#include "Common/Solar.h"
#include "Decomp/BitCast.h"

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
#include "Common/DecompExtended.h"

#include <cmath>
#include <cstdint>
#include <cstring>

// Types and helpers local to this file.
namespace
{
    // Riders move via BeamObject. Effect timing assumes a fixed speed even
    // during acceleration or when [TradeLane] travel_speed differs.
    constexpr double TRADE_LANE_EFFECT_SPEED = 2500.0;
    constexpr float TRADE_LANE_IDLE_ETA = 100.0f;

    bool s_TradeLaneEntryTiming = true;
    const DecompExtended::Key TRADE_LANE_KEYS[] = {
        DecompExtended::Bool("Fixes", "tradelane_entry_timing", &s_TradeLaneEntryTiming, true,
                             DecompExtended::SIDE_CLIENT,
                             "Wait for the player to join a trade lane before playing the entry effect. "
                             "In the original, the sound can play while the ship is still turning toward the ring."),
    };
    DecompExtended::Registration s_TradeLaneKeysRegistration(TRADE_LANE_KEYS);

    // Effects already played for this ship. Entering and leaving also suppress a splash.
    enum TradeLaneOneShotFlag
    {
        TRADE_LANE_PLAYED_SPLASH = 1,
        TRADE_LANE_PLAYED_ENTER = 2,
        TRADE_LANE_PLAYED_EXIT = 4
    };

    // The source paths the FDUMP lines carry.
    char const TRADE_LANE_CPP[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\tradelane.cpp";
    char const ICLIENT_S_CPP[] = "E:\\FL\\Scratch\\Source\\Client\\space\\IClientS.cpp";

    // {head, tail, count} -- the live nodes and the free list.
    struct TlRingList
    {
        TradeLaneRingRuntime* Head;
        TradeLaneRingRuntime* Tail;
        int Count;

        void Insert(TradeLaneRingRuntime* node, TradeLaneRingRuntime* before);
        void Remove(TradeLaneRingRuntime* node);
    };
    TlRingList s_TlLiveRings = {nullptr, nullptr, 0};
    TlRingList s_TlFreeRings = {nullptr, nullptr, 0};

    // TradeLaneRingLaneHardpoint's cache: the HpRightLane and HpLeftLane positions, looked up
    // once. The original also registers the two vectors' (empty) destructors at exit; there is
    // nothing to register here.
    bool s_TlHPCached = false;
    Vector s_TlHPRight = {};
    Vector s_TlHPLeft = {};

    // Read by UpdateShips and never written, as in the original, so the travel effect is only
    // ever started by AssignShipToRing / TradeLaneStartCommand.
    unsigned char s_TlStartTravelOnEnter = 0;

    // This file's 3DMathEngine, acquired on first use.
    CI3DMathEngine* s_TlMath = nullptr;

    CI3DMathEngine* TlMath()
    {
        return MathEngineCached(s_TlMath);
    }

    // A new list node, next / prev as given, a null one pointing back at the node itself.
    // Retail: 0x0042a7e0
    TlShipListNode* TlNewShipListNode(TlShipListNode* next, TlShipListNode* prev)
    {
        TlShipListNode* const node = static_cast<TlShipListNode*>(operator new(sizeof(TlShipListNode)));
        node->Next = (next != nullptr) ? next : node;
        node->Prev = (prev != nullptr) ? prev : node;
        return node;
    }
} // namespace

// Appends a ship id at the list's tail.
void TradeLaneRingRuntime::PushShipID(unsigned shipID)
{
    TlShipListNode* const head = ShipListSentinel;
    TlShipListNode* const node = TlNewShipListNode(head, head->Prev);
    head->Prev = node;
    node->Prev->Next = node;
    node->ShipID = shipID;
    ++ShipListCount;
}

// Erase: unlink, free, size - 1.
// Retail: 0x00516f70
void TradeLaneRingRuntime::EraseShipNode(TlShipListNode* node)
{
    node->Prev->Next = node->Next;
    node->Next->Prev = node->Prev;
    operator delete(node);
    --ShipListCount;
}

// The find loop every leave path runs: the node holding shipID, or null.
TlShipListNode* TradeLaneRingRuntime::FindShipNode(unsigned shipID)
{
    TlShipListNode* const head = ShipListSentinel;
    for (TlShipListNode* node = head->Next; node != head; node = node->Next)
    {
        if (node->ShipID == shipID)
            return node;
    }
    return nullptr;
}

// Helpers local to this file.
namespace
{
    // Inserts node in front of before (null: at the tail).
    // Retail: 0x00404d50
    void TlRingList::Insert(TradeLaneRingRuntime* node, TradeLaneRingRuntime* before)
    {
        TradeLaneRingRuntime* prev = nullptr;
        if (before == nullptr)
        {
            prev = Tail;
            Tail = node;
        }
        else
        {
            prev = before->LivePrev;
            before->LivePrev = node;
        }
        if (prev == nullptr)
            Head = node;
        else
            prev->LiveNext = node;
        node->LiveNext = before;
        node->LivePrev = prev;
        ++Count;
    }

    // Unlinks node; its own links are left as they are.
    // Retail: 0x00404d90
    void TlRingList::Remove(TradeLaneRingRuntime* node)
    {
        if (node->LivePrev == nullptr)
            Head = node->LiveNext;
        else
            node->LivePrev->LiveNext = node->LiveNext;
        if (node->LiveNext == nullptr)
            Tail = node->LivePrev;
        else
            node->LiveNext->LivePrev = node->LivePrev;
        --Count;
    }
} // namespace

// The watched ring gameobj, or null.
CClientGameobj* TradeLaneRingRuntime::GetRingGameobj() const
{
    return static_cast<CClientGameobj*>(WatchedObject(RingWatcher));
}

// Helpers local to this file.
namespace
{
    // The CSolar narrowing every function here uses: null gameobj, null object or a class that
    // is not CLASS_SOLAR gives null.
    CSolar* TlNarrowSolar(CClientGameobj* gameobj)
    {
        if (gameobj == nullptr)
            return nullptr;
        CObject* const obj = gameobj->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SOLAR))
            return nullptr;
        return static_cast<CSolar*>(obj);
    }

    // The ring solar's TradeLane equipment (EQUIP_TYPE_TRADE_LANE) companion: the
    // CCliTradeLaneArchetype. FindFirst runs on the narrowed solar with no null test.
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

    // The player's gameobj or null.
    CClientGameobj* TlPlayerGameobj()
    {
        return static_cast<CClientGameobj*>(GetPlayerObjRW());
    }

} // namespace

// Helpers local to this file.
namespace
{

    // The camera-space player one-shot of the splash, exit and disrupt effects: identity
    // orientation at (0, 0, -radius) (GetPhysicalRadius), a zero velocity, on
    // CLI_EFFECT_FACTORY_CAMERA_PARTICLES with no companion out.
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

    // |v| through the fast inverse square root (magic 0x5f3759df): (1.5 - y*y*s*0.5) * y * s
    // with s = v.v. s stays unrounded (only its float copy feeds the bit trick) and so does the
    // result: callers that round it get a float (the distance), the speed keeps the full
    // precision, so the result is a double.
    // Retail: 0x00513fb0
    double TlVecLength(Vector const* v)
    {
        double const sqr = (double)v->x * v->x + (double)v->y * v->y +
                           (double)v->z * v->z;
        float const sqrFloat = (float)sqr;
        int bits = BitCast<int>(sqrFloat);
        int const guess = 0x5f3759df - (bits >> 1);
        float y = BitCast<float>(guess);
        double const estimate = y;
        return (1.5 - estimate * estimate * sqr * 0.5) * estimate * sqr;
    }
} // namespace

// The current glow to 1.0f.
// Retail: 0x004fcbe0
void TradeLaneRingRuntime::InitGlow()
{
    GlowScale = 1.0f;
}

// Sort the activation distances and keep only a positive fade rate. FindOrCreate passes zero.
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

// The glow moves towards its target at GlowRate per second: 0 with no ship probe or the probe
// outside GlowMax, 1 inside GlowMin, a linear ramp in between.
// Retail: 0x004fcc40
float TradeLaneRingRuntime::UpdateGlow(float dt, Vector const* ringPosition, Vector const* shipPosition)
{
    if (shipPosition == nullptr)
    {
        if (GlowScale >= 0.0f)
        {
            if (GlowScale > 0.0f)
            {
                float const next = GlowScale - dt * GlowRate;
                GlowScale = next;
                if (next < 0.0f)
                    GlowScale = 0.0f;
            }
        }
        else
        {
            float const next = dt * GlowRate + GlowScale;
            GlowScale = next;
            if (next > 0.0f)
                GlowScale = 0.0f;
        }
        return GlowScale;
    }
    float const dx = ringPosition->x - shipPosition->x;
    float const dy = ringPosition->y - shipPosition->y;
    float const dz = ringPosition->z - shipPosition->z;
    float const distSqr = dx * dx + dy * dy + dz * dz;
    // The squared radii and the ramp target keep the full precision of the original, so they
    // are doubles here.
    double const maxR = GlowMax;
    if ((double)distSqr < maxR * maxR)
    {
        double const minR = GlowMin;
        if ((double)distSqr > minR * minR)
        {
            double const dist = std::sqrt((double)distSqr);
            double const target = 1.0 - (dist - minR) / (maxR - minR);
            if (target <= GlowScale)
            {
                if (target < GlowScale)
                {
                    float const next = GlowScale - dt * GlowRate;
                    GlowScale = next;
                    if (next < target)
                        GlowScale = (float)target;
                }
            }
            else
            {
                float const next = dt * GlowRate + GlowScale;
                GlowScale = next;
                if (target < next)
                    GlowScale = (float)target;
            }
        }
        else if (GlowScale >= 1.0f)
        {
            if (GlowScale > 1.0f)
            {
                float const next = GlowScale - dt * GlowRate;
                GlowScale = next;
                if (next < 1.0f)
                    GlowScale = 1.0f;
            }
        }
        else
        {
            float const next = dt * GlowRate + GlowScale;
            GlowScale = next;
            if (next > 1.0f)
                GlowScale = 1.0f;
        }
    }
    else if (GlowScale >= 0.0f)
    {
        if (GlowScale > 0.0f)
        {
            float const next = GlowScale - dt * GlowRate;
            GlowScale = next;
            if (next < 0.0f)
                GlowScale = 0.0f;
        }
    }
    else
    {
        float const next = dt * GlowRate + GlowScale;
        GlowScale = next;
        if (next > 0.0f)
            GlowScale = 0.0f;
    }
    return GlowScale;
}

// The companion's particle, when there is one, gets SetIntensity with the glow.
// Retail: 0x00514050
void TradeLaneRingRuntime::NotifyGlowScale(float glow)
{
    CEffectBase* const effect = Companion.Effect;
    if (effect == nullptr)
        return;
    effect->SetIntensity(glow);
}

// The next ring of the lane in the node's direction (TraverseRings with the travel direction) while the
// current ring's health is not exactly 0.0f (NaN goes on), from the ObjDB solar bucket.
// Retail: 0x00514260
CClientGameobj* TradeLaneRingRuntime::NextRingGameobj()
{
    unsigned nextID = 0;
    if (GetRingGameobj()->TraverseRings(nextID, Forward != 0) != 0)
        return nullptr;
    float health = 1.0f;
    GetRingGameobj()->GetStatus(health);
    if (health == 0.0f)
        return nullptr;
    return ClientObjDB_FindObject(nextID, (int)ClientGameobjKind::SOLAR);
}

// The node is never read: the player's tunnel companion stopped and cleared
// (TRADE_LANE_FLAG_TUNNEL_FX dropped), a live lane companion taken off the ship's effect list,
// then flags and the node pointer zeroed.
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
    if (CreateEffectCompanionAlive(lane) != 0)
        ship->RemoveEffect(lane);
    shipGameobj->ResetTradeLaneFlags();
    shipGameobj->TradeLaneRing = nullptr;
}

// Entering suppresses the splash at the first ring. Use tl_player_enter for the player
// when it names one, else tl_ship_enter; identity at the ship's engine index,
// CLI_EFFECT_FACTORY_STANDARD, no companion out.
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

// Orient the player tunnel along the lane. Other ships carry a local travel effect.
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
                                                     ship, -1, &xform, &shipGameobj->TradeLaneTunnelCompanion);
        return;
    }
    Transform xform;
    TransformSetIdentity(xform);
    long const index = ship->GetIndex();
    CLI_EFFECT_FACTORY_STANDARD.CreateEffectFromID(&companion->ShipTravel, ship,
                                              (int)index, &xform,
                                              &shipGameobj->TradeLaneShipCompanion);
}

// Prefer a camera splash for the player. Otherwise use the lane hardpoint in world space.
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
                               (unsigned char)(shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_FORWARD));
    Transform const* const ringXform = &ringGo->GetTransform();
    Vector hpWorld;
    TlMath()->TransformXform(hpWorld, *ringXform, hpLocal);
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

// Exiting also suppresses the splash. The player: with announce, the lane's
// space name (CSolar::GetTradelaneSpaceName) through NNArrivalTextShowNamed; the tunnel
// companion stopped and cleared (TRADE_LANE_FLAG_TUNNEL_FX dropped). A live lane companion
// leaves the ship's effect list. Then tl_player_exit in camera space for the player when it
// names one, else tl_ship_exit at the ship on CLI_EFFECT_FACTORY_STANDARD.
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
    if (CreateEffectCompanionAlive(lane) != 0)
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

// Leaving a lane early, unless the exit already ran. The player's tunnel
// companion stopped and cleared (TRADE_LANE_FLAG_TUNNEL_FX dropped first), a live lane
// companion off the effect list. When the ring gameobj of the ship's node has TradeLaneActive
// set (no disruption, TradeLaneSolarLaneSwitch) it is a normal exit:
// PlayExitEffects with no announcement. Otherwise the disrupt effect: tl_player_disrupt in
// camera space for the player when it names one, else tl_ship_disrupt at the ship. One-shot
// flags suppress both the splash and any further exit either way.
// Retail: 0x00514f20
void TradeLaneRingRuntime::PlayLeaveEffects(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    if ((shipGameobj->GetTradeLaneOneshotFlags() & TRADE_LANE_PLAYED_EXIT) != 0)
        return;
    // The original reads the TradeLane equipment of the node's ring through a null pointer
    // when the ring's gameobj is gone (a DESTROYOBJECT before the next detach tick recycles
    // the node); here the effect is left out, as that tick does for the ships of such a node.
    // Every caller takes the ship off the node right after.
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
    if (CreateEffectCompanionAlive(lane) != 0)
        ship->RemoveEffect(lane);
    CClientSolarGameobj const* const shipRingGo =
        static_cast<CClientSolarGameobj const*>(shipGameobj->TradeLaneRing->GetRingGameobj());
    if (shipRingGo->TradeLaneActive != 0)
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

// Helpers local to this file.
namespace
{

    void ReportShipNotOnRingList()
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", TRADE_LANE_CPP, 0x367, "bad things (tm)");
    }

} // namespace

// A new ring resets splash and exit cues. The travel effect continues between rings.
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
        TlShipListNode* const node = old->FindShipNode(ship->GetID());
        if (node == nullptr)
        {
            ReportShipNotOnRingList();
        }
        else
        {
            if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                old->PlayLeaveEffects(ship);
            old->ShipLeaveRingEffects(ship);
            old->EraseShipNode(node);
        }
    }
    shipGameobj->TradeLaneRing = this;
    shipGameobj->ClearTradeLaneOneshotFlags(TRADE_LANE_PLAYED_SPLASH | TRADE_LANE_PLAYED_EXIT);
    if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
        PlayTravelEffect(ship);
    PushShipID(ship->GetID());
}

// Approaching ships light the ring. Riders trigger splash or exit cues and change
// nodes when they cross the ring plane.
// Retail: 0x005163e0
CClientGameobj* TradeLaneRingRuntime::UpdateShips()
{
    CClientGameobj* nearestApproach = nullptr;
    float nearestDist = 1.0e7f;
    TlShipListNode* const head = ShipListSentinel;
    TlShipListNode* node = head->Next;
    while (node != head)
    {
        TlShipListNode* const next = node->Next;
        CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
            ClientObjDB_FindObject(node->ShipID, (int)ClientGameobjKind::SHIP));
        if (ship == nullptr)
        {
            EraseShipNode(node);
            node = next;
            continue;
        }
        Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
        if (ship->TradeLaneRing != this)
        {
            EraseShipNode(node);
            node = next;
            continue;
        }

        Vector const& ringPos = GetRingGameobj()->GetPosition();
        Vector const& shipPos = ship->GetPosition();
        Vector delta;
        delta.x = shipPos.x - ringPos.x;
        delta.y = shipPos.y - ringPos.y;
        delta.z = shipPos.z - ringPos.z;
        float const dist = (float)TlVecLength(&delta);

        bool const riding = (ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0;
        double speed = TRADE_LANE_EFFECT_SPEED;
        if (!riding)
        {
            Vector const velocity = ship->GetVelocity();
            Vector v = velocity;
            speed = TlVecLength(&v);
        }
        float secondsToRing = TRADE_LANE_IDLE_ETA;
        if (speed > 1.0)
            secondsToRing = (float)(dist / speed);

        // Distance over speed includes sideways motion. A nearby player can meet the
        // time threshold during alignment, before TradeLaneStartCommand starts travel.
        if (secondsToRing < companion->SecsBeforeEnter &&
            (riding || !s_TradeLaneEntryTiming || ship != TlPlayerGameobj()))
        {
            PlayEnterEffect(ship);
            if (s_TlStartTravelOnEnter != 0)
                PlayTravelEffect(ship);
        }

        if (!riding)
        {
            if (dist < nearestDist)
            {
                nearestDist = dist;
                nearestApproach = ship;
            }
            node = next;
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

        // Each ring has its own origin. Once the ship is on the other side
        // of this plane, use the next ring for timing.
        bool positiveZ = true;
        GetRingGameobj()->GetRingSide(ship->GetTransform(), &positiveZ);
        bool const approachPositiveZ = (ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_APPROACH_POSITIVE_Z) != 0;
        if (positiveZ != approachPositiveZ)
        {
            EraseShipNode(node);
            ship->TradeLaneRing = nullptr;
            // Treat a missing lane effect on the next ring as the end of the lane.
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
                // A splash played instead of an exit cue, so stop the travel effects here.
                ShipLeaveRingEffects(ship);
            }
            else
            {
                ship->ResetTradeLaneFlags();
            }
        }
        node = next;
    }
    return nearestApproach;
}

// Only approaching ships can restart the ring glow. Keep an empty node
// alive while its existing effect fades.
bool TradeLaneRingRuntime::UpdateRingGlow(CClientGameobj* nearestApproach, float dt)
{
    CClientGameobj* const ringGo = GetRingGameobj();
    Vector hpLocal;
    TradeLaneRingLaneHardpoint(&hpLocal, ringGo, Forward);
    Vector hpWorld;
    HUDTransformPoint(&ringGo->GetTransform(), &hpWorld,
                      &hpLocal);
    Transform probe;
    TradeLaneRingMakeTranslationXform(&probe, &hpWorld);

    Vector const* probeShip = nullptr;
    if (nearestApproach != nullptr)
    {
        probeShip = &nearestApproach->GetPosition();
        if (CreateEffectCompanionAlive(&Companion) == 0 && Active != 0)
        {
            Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
            Vector hp;
            TradeLaneRingLaneHardpoint(&hp, GetRingGameobj(), Forward);
            Transform xform;
            TradeLaneRingMakeTranslationXform(&xform, &hp);
            CClientGameobj* const owner = GetRingGameobj();
            long const index = GetRingGameobj()->GetIndex();
            CLI_EFFECT_FACTORY_STANDARD.CreateEffectFromID(&companion->RingActive,
                                                      owner, (int)index, &xform, &Companion);
        }
    }

    float const glow = UpdateGlow(dt, &probe.translation, probeShip);
    if (ShipListCount == 0 && !((double)glow > 0.001))
        return false;
    NotifyGlowScale(glow);
    return true;
}

// Release the node when its solar disappears or its last effect fades.
// Retail: 0x00513b40
bool TradeLaneRingRuntime::KeepAlive(float dt)
{
    if (GetRingGameobj() == nullptr)
        return false;
    CClientGameobj* const nearestApproach = UpdateShips();
    return UpdateRingGlow(nearestApproach, dt);
}

// Stop the effects and empty the ship list without freeing its sentinel.
// Retail: 0x005137c0
void TradeLaneRingRuntime::ResetForReuse()
{
    if (ShipListCount != 0)
    {
        TlShipListNode* const head = ShipListSentinel;
        TlShipListNode* node = head->Next;
        while (node != head)
        {
            CClientGameobj* const ship = ClientObjDB_FindObject(node->ShipID, (int)ClientGameobjKind::SHIP);
            if (ship != nullptr)
                ShipLeaveRingEffects(ship);
            EraseShipNode(node);
            node = head->Next;
        }
    }
    Companion.StopAndClear();
}

// Shutdown also releases the watcher and the list sentinel.
// Retail: 0x00515730
void TradeLaneRingRuntime::Destruct()
{
    if (ShipListCount != 0)
    {
        TlShipListNode* const head = ShipListSentinel;
        TlShipListNode* node = head->Next;
        while (node != head)
        {
            CClientGameobj* const ship = ClientObjDB_FindObject(node->ShipID, (int)ClientGameobjKind::SHIP);
            if (ship != nullptr)
                ShipLeaveRingEffects(ship);
            EraseShipNode(node);
            node = head->Next;
        }
    }
    Companion.StopAndClear();
    Companion.Clear(); // the member's own release
    RingWatcher.Set(nullptr);
    TlShipListNode* const head = ShipListSentinel;
    TlShipListNode* node = head->Next;
    while (node != head)
    {
        TlShipListNode* const next = node->Next;
        EraseShipNode(node);
        node = next;
    }
    operator delete(head);
    ShipListSentinel = nullptr;
    ShipListCount = 0;
}

// Helpers local to this file.
namespace
{

    // The ship leaves its node: no node, nothing; not listed there, FDUMP "bad things (tm)";
    // listed, PlayLeaveEffects when riding and the exit has not run, ShipLeaveRingEffects,
    // erase.
    // Retail: 0x00515b60
    void TlShipLeaveCurrentRing(CClientGameobj* ship)
    {
        CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
        TradeLaneRingRuntime* const ring = shipGameobj->TradeLaneRing;
        if (ring == nullptr)
            return;
        TlShipListNode* const node = ring->FindShipNode(ship->GetID());
        if (node == nullptr)
        {
            ReportShipNotOnRingList();
            return;
        }
        if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0 &&
            (shipGameobj->GetTradeLaneOneshotFlags() & TRADE_LANE_PLAYED_EXIT) == 0)
            ring->PlayLeaveEffects(ship);
        ring->ShipLeaveRingEffects(ship);
        ring->EraseShipNode(node);
    }

    // The trade lane event (EVENT_TRADELANE) to the player's CEqObj behavior manager, when the
    // player has one. The player's object is narrowed to a CEqObj with no null test on the
    // result.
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

    // The CShip narrowing of the IClient handlers: null unless the object is of CLASS_SHIP.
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

// The first ring supplies the local hardpoint positions for every ring in the process.
// Retail: 0x00514110
void TradeLaneRingLaneHardpoint(Vector* out, CClientGameobj* ringGameobj, unsigned char forward)
{
    // The hardpoints are looked up once for the process, on the ring's engine index;
    // FindHardpointPS's result is not tested.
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
    if (forward != 0)
        *out = s_TlHPRight;
    else
        *out = s_TlHPLeft;
}

// Look up one side of the ring and reuse a free node before allocating a new one.
// Retail: 0x00515200
TradeLaneRingRuntime* TradeLaneRingRuntime::FindOrCreate(CClientGameobj* ringGameobj,
                                                         unsigned char forward,
                                                         bool create)
{
    // IsLaneRing on the narrowed solar, with no null test.
    if (!TlNarrowSolar(ringGameobj)->IsLaneRing())
        return nullptr;

    for (TradeLaneRingRuntime* node = s_TlLiveRings.Head; node != nullptr; node = node->LiveNext)
    {
        if (node->GetRingGameobj() == ringGameobj && node->Forward == forward)
            return node;
    }
    if (!create)
        return nullptr;

    // The original makes the node for any lane ring and then reads the companion of the ring's
    // TradeLane equipment with no null test; here a lane ring without that equipment gets no
    // node and the answer is as for a solar that is no lane ring.
    if (TlTradeLaneCompanion(ringGameobj) == nullptr)
        return nullptr;

    TradeLaneRingRuntime* ring = nullptr;
    if (s_TlFreeRings.Count == 0)
    {
        // A new node and its construction.
        ring = new TradeLaneRingRuntime;
        ring->LiveNext = nullptr;
        ring->LivePrev = nullptr;
        ring->ShipListSentinel = TlNewShipListNode(nullptr, nullptr);
        ring->ShipListCount = 0;
        ring->RingWatcher.Set(nullptr);
        ring->Active = 1;
        ring->InitGlow();
        ring->Companion.Init(nullptr, nullptr, nullptr, nullptr);
    }
    else
    {
        // The free list's head, unlinked inline.
        ring = s_TlFreeRings.Head;
        s_TlFreeRings.Remove(ring);
    }

    ring->Active = 1;
    // The ring gameobj's Watchable; null stays null.
    CWatchable const* const watchTarget = ringGameobj;
    ring->RingWatcher.Set(watchTarget);
    ring->Forward = forward;

    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(ring->GetRingGameobj());

    // The lane hardpoint in world space made into a transform nothing reads
    // (TradeLaneRingLaneHardpoint fills its cache as a side effect).
    Vector hpLocal;
    TradeLaneRingLaneHardpoint(&hpLocal, ring->GetRingGameobj(), ring->Forward);
    Vector hpWorld;
    HUDTransformPoint(&ring->GetRingGameobj()->GetTransform(),
                      &hpWorld, &hpLocal);
    Transform unused;
    TradeLaneRingMakeTranslationXform(&unused, &hpWorld);

    ring->GlowScale = 0.0f;
    ring->SetGlowRange(0.0f, companion->ActivationEnd, companion->ActivationStart);

    // Pushed in front of the live head.
    s_TlLiveRings.Insert(ring, s_TlLiveRings.Head);
    return ring;
}

// Instant entry starts at the second ring and suppresses the entrance cue.
// Retail: 0x00515890
bool TradeLaneStartCommand(CClientGameobj* entranceRing, CClientGameobj* secondRing,
                           CClientGameobj* ship, unsigned char midLane)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    unsigned nextID = 0;
    unsigned char forward = 1;
    if (entranceRing->TraverseRings(nextID, true) < 0 || nextID != secondRing->GetID())
    {
        forward = 0;
        if (entranceRing->TraverseRings(nextID, false) < 0 || nextID != secondRing->GetID())
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", TRADE_LANE_CPP, 0x3bc,
                  "server passed non-contigious ring information.... start tradlane command ignored");
            return false;
        }
    }

    CClientGameobj* const anchor = (midLane != 0) ? secondRing : entranceRing;
    TradeLaneRingRuntime* const newRing = TradeLaneRingRuntime::FindOrCreate(anchor, forward, true);
    // Ignore a start command for a solar without trade lane equipment.
    if (newRing == nullptr)
        return false;

    TradeLaneRingRuntime* old = shipGameobj->TradeLaneRing;
    if (old != nullptr && old != newRing)
    {
        TradeLaneRingRuntime::FindOrCreate(anchor, forward, true); // result unused
        old = shipGameobj->TradeLaneRing;
        if (old != nullptr)
        {
            TlShipListNode* const node = old->FindShipNode(ship->GetID());
            if (node == nullptr)
            {
                ReportShipNotOnRingList();
            }
            else
            {
                if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                    old->PlayLeaveEffects(ship);
                old->ShipLeaveRingEffects(ship);
                old->EraseShipNode(node);
            }
        }
    }

    // Direction picks a hardpoint. The ship's side of the second ring supplies
    // a separate reference sign for detecting crossings throughout the ride.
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
    if (midLane != 0)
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
        TlShipLeaveCurrentRing(ship);
    }

    shipGameobj->TradeLaneRing = newRing;
    shipGameobj->ClearTradeLaneOneshotFlags(TRADE_LANE_PLAYED_SPLASH | TRADE_LANE_PLAYED_EXIT);
    if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
        newRing->PlayTravelEffect(ship);
    newRing->PushShipID(ship->GetID());
    return true;
}

// Retail: 0x00515e20
void TradeLaneShipStop(CClientGameobj* ship)
{
    // The TlShipLeaveCurrentRing body again (no node: nothing; not listed: FDUMP; listed:
    // PlayLeaveEffects when riding and the exit has not run, ShipLeaveRingEffects, erase).
    TlShipLeaveCurrentRing(ship);
}

bool TradeLaneShipGoHandler(CClientGameobj* ship, CClientGameobj* ringA,
                            CClientGameobj* ringB)
{
    // The tail of the CShip client's go-tradelane handler.
    return TradeLaneStartCommand(ringA, ringB, ship, 0);
}

// Detach the player after leaving the lane and recycle ring nodes as their glow expires.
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
            {
                TlShipListNode* const node = ring->FindShipNode(player->GetID());
                if (node == nullptr)
                {
                    ReportShipNotOnRingList();
                }
                else
                {
                    if ((player->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                        ring->PlayLeaveEffects(player);
                    ring->ShipLeaveRingEffects(player);
                    ring->EraseShipNode(node);
                }
            }
            player->TradeLaneShipCompanion.StopAndClear();
            player->TradeLaneTunnelCompanion.StopAndClear();
        }
    }

    // Removing a node skips its successor. Removing the tail restarts at the head.
    TradeLaneRingRuntime* cursor = nullptr;
    for (;;)
    {
        TradeLaneRingRuntime* const node = (cursor == nullptr) ? s_TlLiveRings.Head : cursor->LiveNext;
        if (node == nullptr)
            break;
        if (node->KeepAlive(dt))
        {
            cursor = node;
            continue;
        }
        cursor = node->LiveNext;
        s_TlLiveRings.Remove(node);
        s_TlFreeRings.Insert(node, nullptr);
        node->ResetForReuse();
    }
}

// Recycle live rings before destroying free nodes. Both passes can skip successors.
// Retail: 0x00515500
void TradeLaneShutdown()
{
    // Both walks keep the original's cursor: after a node
    // is handled the next one looked at is the successor of the handled node's successor (the
    // head again once that successor is null), so they stop as soon as that lookup is null.
    TradeLaneRingRuntime* after = nullptr;
    for (;;)
    {
        TradeLaneRingRuntime* const node = (after == nullptr) ? s_TlLiveRings.Head : after->LiveNext;
        if (node == nullptr)
            break;
        after = node->LiveNext;
        s_TlLiveRings.Remove(node);
        s_TlFreeRings.Insert(node, nullptr);
        if (node->ShipListCount != 0)
        {
            TlShipListNode* const head = node->ShipListSentinel;
            TlShipListNode* entry = head->Next;
            while (entry != head)
            {
                CClientGameobj* const ship = ClientObjDB_FindObject(entry->ShipID, (int)ClientGameobjKind::SHIP);
                if (ship != nullptr)
                    node->ShipLeaveRingEffects(ship);
                node->EraseShipNode(entry);
                entry = head->Next;
            }
        }
        node->Companion.StopAndClear();
    }

    TradeLaneRingRuntime* freeAfter = nullptr;
    for (;;)
    {
        TradeLaneRingRuntime* const node =
            (freeAfter == nullptr) ? s_TlFreeRings.Head : freeAfter->LiveNext;
        if (node == nullptr)
            break;
        freeAfter = node->LiveNext;
        s_TlFreeRings.Remove(node);
        node->Destruct();
        delete node;
    }
}

// Assign the ship by direction on activation. On release, refresh the old ring without advancing time.
// Retail: 0x00516060
void TradeLaneRingSideCommand(CClientGameobj* ringGameobj, unsigned shipID, bool activate)
{
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
        ClientObjDB_FindObject(shipID, (int)ClientGameobjKind::SHIP));
    if (ship == nullptr)
        return;

    if (!activate)
    {
        TradeLaneRingRuntime* const ring = ship->TradeLaneRing;
        if (ring == nullptr)
            return;
        TlShipListNode* const node = ring->FindShipNode(ship->GetID());
        if (node == nullptr)
        {
            ReportShipNotOnRingList();
            return;
        }
        if ((ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
            ring->PlayLeaveEffects(ship);
        ring->ShipLeaveRingEffects(ship);
        ring->EraseShipNode(node);
        if (ring->GetRingGameobj() == nullptr)
            return;
        CClientGameobj* const nearestApproach = ring->UpdateShips();
        ring->UpdateRingGlow(nearestApproach, 0.0f);
        return;
    }

    if (ship->TradeLaneRing != nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", TRADE_LANE_CPP, 0x424,
              "tradelane activate: server activating a tradelane twice for the same ship. ignoring. ");
        TradeLaneRingRuntime* const old = ship->TradeLaneRing;
        if (old != nullptr)
        {
            TlShipListNode* const node = old->FindShipNode(ship->GetID());
            if (node == nullptr)
            {
                ReportShipNotOnRingList();
            }
            else
            {
                if ((ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                    old->PlayLeaveEffects(ship);
                old->ShipLeaveRingEffects(ship);
                old->EraseShipNode(node);
                old->KeepAlive(0.0f); // the answer is not used
            }
        }
    }

    bool direction = false;
    if (ringGameobj->GetLaneDirection(ship->GetTransform(), &direction) != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", TRADE_LANE_CPP, 0x42d,
              " couldnt find lane direction for activation effect. ignoring. ");
        return;
    }
    TradeLaneRingRuntime* const newRing =
        TradeLaneRingRuntime::FindOrCreate(ringGameobj, (unsigned char)(direction ? 1u : 0u),
                                           true);
    if (newRing != nullptr)
        newRing->AssignShipToRing(ship);
}

// Retail: 0x005484c0
void CClientGameobj::TradeLaneSolarActivate(bool activate, unsigned shipID)
{
    // The object is narrowed with a null test only on the pointer; IsLaneRing then reads the
    // solar with no test.
    CObject* const obj = GetObject();
    CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
    if (solar->IsLaneRing())
        TradeLaneRingSideCommand(this, shipID, activate);
    if (!SinglePlayer())
        solar->Activate(activate, shipID);
}

// Helpers local to this file.
namespace
{
    // Switches every light of a lane ring (its CELightEquip) on or off.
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

// Called when the ring's shield goes offline (the lane is disrupted) or back online.
// Retail: 0x00516910
unsigned char TradeLaneSolarLaneSwitch(CClientGameobj* solarGo, unsigned char shieldOnline)
{
    // The first equip-FX wrapper (the EquipFX list) whose equipment is a CETradeLaneEquip.
    EquipFXListNode* const head =
        static_cast<EquipFXListNode*>(static_cast<CClientEquippedObj*>(solarGo)->EquipFX.Head);
    CClientEquip* wrapper = nullptr;
    for (EquipFXListNode* node = head->Next; node != head; node = node->Next)
    {
        if (CETradeLaneEquip::Cast(node->Wrapper->GetEquip()) != nullptr)
        {
            wrapper = node->Wrapper;
            break;
        }
    }

    // The original reads the disruption count through the null wrapper of a ring without TradeLane
    // equipment; here the lane and its count are left as they are and the ring's current flag
    // is returned.
    if (wrapper == nullptr)
        return static_cast<CClientSolarGameobj*>(solarGo)->TradeLaneActive;

    // CEShield sends its online flag with SHIELD_ONLINE_STATE_CHANGED.
    CliTradeLaneEquipFXStepDisruptionCount(wrapper, shieldOnline != 0);

    // Switch the ring's lights off while the lane is disrupted and on again when restored
    // (CB-140; retail calls ClearEffects(EFT_LANE_TUBE) which removes the lights permanently).
    SetLaneRingLights(solarGo, CliTradeLaneEquipFXDisruptionCount(wrapper) == 0);

    // Check existing forward and reverse nodes without creating either.
    unsigned char const laneActive = (CliTradeLaneEquipFXDisruptionCount(wrapper) == 0) ? 1u : 0u;
    unsigned char const directions[2] = {1, 0};
    for (int index = 0; index < 2; ++index)
    {
        TradeLaneRingRuntime* const ring = TradeLaneRingRuntime::FindOrCreate(solarGo, directions[index], false);
        if (ring == nullptr)
            continue;
        ring->Active = laneActive;
        if (laneActive != 0)
            continue;
        if (CreateEffectCompanionAlive(&ring->Companion) != 0)
            ring->Companion.StopAndClear();
    }
    return laneActive;
}

// Retail: 0x0053d940
void TradeLaneSPObjActivate(unsigned objectID, bool activate, unsigned shipID)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, 0);
    if (go == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", ICLIENT_S_CPP, 0x5f0,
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
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", ICLIENT_S_CPP, 0x5e8,
              "Combat mode no longer supported! (Ignorable)");
    }
}

void TradeLaneIClientGoTradelane(GoTradelaneInfo const* info)
{
    // IClient GoTradelane.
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

    CClientGameobj* const ship = ClientObjDB_FindObject(info->ObjectID, (int)ClientGameobjKind::SHIP);
    if (ship != nullptr)
    {
        CShip* const shipObj = TlNarrowShip(ship);
        if (shipObj != nullptr)
            shipObj->UseTradelane(true);
    }
    CClientGameobj* const ring1 = ClientObjDB_FindObject(info->TradelaneRing1, (int)ClientGameobjKind::SOLAR);
    CClientGameobj* const ring2 = ClientObjDB_FindObject(info->TradelaneRing2, (int)ClientGameobjKind::SOLAR);
    if (ship != nullptr && ring1 != nullptr && ring2 != nullptr)
        TradeLaneStartCommand(ring1, ring2, ship, (unsigned char)info->MidLane);
}

void TradeLaneIClientStopTradelane(unsigned shipID, unsigned entranceID)
{
    // IClient StopTradelane.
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

    CClientGameobj* const ship = ClientObjDB_FindObject(shipID, (int)ClientGameobjKind::SHIP);
    if (ship == nullptr)
        return;
    CShip* const shipObj = TlNarrowShip(ship);
    if (shipObj != nullptr)
        shipObj->UseTradelane(false);
    TradeLaneShipStop(ship);
}
