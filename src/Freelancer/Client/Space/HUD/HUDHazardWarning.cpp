// HUDHazardWarning: the zone hazard voice warnings the HUD camera updates, and the
// radiation-zone warning flag. Declared in HUDTargetableObjects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp.

#include "HUDTargetableObjects.h"
#include "HUDTargetBase.h"
#include "Common/Geometry.h"
#include "Common/Archetype.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/Equip.h"
#include "Common/IObjInspectImpl.h"
#include "Space/PlayerBehavior.h"
#include "HUDTargetableObjectsInternal.h"

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <limits>
#include <string>
#include <tuple>
#include <utility>

// Helpers local to this file.
namespace
{
    // Constants local to this file.
    // The distance within which a scanned jump hole is announced.
    double const JUMP_HOLE_WARNING_RANGE = 2000.0;
    // The time between two zone samples, and the radius of the sampled sphere about the ship.
    float const HAZARD_SAMPLE_SECONDS = 2.0f;
    float const HAZARD_SAMPLE_RADIUS = 25.0f;

    // The voice-line ids of the hazard announcements.
    unsigned const VOICE_ANOMALY_DETECTED = CreateID("anomaly_detected");

    unsigned const VOICE_DANGER = CreateID("danger");

    unsigned const VOICE_RADIATION_DAMAGE = CreateID("radiation_damage_detected");

    unsigned const VOICE_MINES_DETECTED = CreateID("mines_detected");

    unsigned const VOICE_VOLATILE_GASES = CreateID("volatile_gases_detected");

    unsigned const VOICE_WARNING = CreateID("warning");

    unsigned const VOICE_SENSOR_EFFICIENCY = CreateID("sensor_efficiency_reduced");

    unsigned const VOICE_INCREASED_DRAG = CreateID("increased_drag_detected");

    // Object-zone bits of the zone property flags (Universe::ZoneProperty) that the hazard
    // announcements react to.
    constexpr unsigned ZONE_PROP_MINES = 0x1000;
    constexpr unsigned ZONE_PROP_VOLATILE_GASES = 0x4000;

    HUDHazardWarning s_HUDHazardWarning = {0, 0, HAZARD_SAMPLE_SECONDS};

    bool s_HUDRadiationZoneWarning = false;
} // namespace

// Check jump holes on every update, including trade lane travel. Outside trade lanes,
// sample zone hazards every two seconds and announce at most one new hazard.
// Retail: 0x004f4f50
void HUDHazardWarning::Update(float deltaSeconds)
{
    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
    // A missing CSimple resets warnings just like a dead player.
    bool reset = player == nullptr || player->IsDead();
    if (!reset)
    {
        CSimple const* const simple = ObjectCast<CSimple>(player->GetObject(), CObject::CLASS_SIMPLE);
        reset = simple == nullptr || simple->GetRelativeHealth() == 0.0f;
    }
    if (reset)
    {
        AnomalyID = 0;
        ZoneFlags = 0;
        Timer = HAZARD_SAMPLE_SECONDS;
        s_HUDRadiationZoneWarning = false;
        return;
    }

    Vector const& shipPos = player->GetPosition();

    CShip* const ship = HUDShipOfObjRw(player);
    // A player object that is no ship ends the update with the hazard state unchanged.
    if (ship == nullptr)
        return;
    AnnounceJumpHoles(ship, shipPos);

    // Nothing more while the ship rides a trade lane (no reset either).
    if (ship->IsUsingTradelane())
        return;

    // The zone sample runs every HAZARD_SAMPLE_SECONDS. The rounded sum is stored, the
    // unrounded one compared; only an ordered >= goes on.
    double const elapsed = (double)deltaSeconds + (double)Timer;
    Timer = (float)elapsed;
    if (!(elapsed >= HAZARD_SAMPLE_SECONDS))
        return;

    // The zone mask of a HAZARD_SAMPLE_RADIUS sphere about the ship, from the client ObjDB's
    // zone database.
    Universe::ISystem const* const zones =
        static_cast<Universe::ISystem const*>(GetClientObjDB()->GetZoneDB());
    Geometry::Sphere query;
    query.center = shipPos;
    query.radius = HAZARD_SAMPLE_RADIUS;
    unsigned const newFlags = zones->GetSphereProperties(&query);

    if (newFlags != ZoneFlags)
        AnnounceZoneHazards(ship, newFlags);
    ZoneFlags = newFlags;
    Timer = 0.0f;
}

// Announce a jump hole within JUMP_HOLE_WARNING_RANGE when its scanned ID changes.
void HUDHazardWarning::AnnounceJumpHoles(CShip* ship, Vector const& shipPos)
{
    bool anomalyInRange = false;
    CEScanner const* const scanner = static_cast<CEScanner const*>(
        ship->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner != nullptr)
    {
        for (int index = 0; index < scanner->Scans.GetCount(); ++index)
        {
            CWatchable const* const watched = scanner->Scans.GetEntries()[index].Target();
            if (watched == nullptr)
                continue;
            IObjRW* const candidate =
                ObjRwFromWatchable(watched);
            if (candidate == nullptr)
                continue;
            unsigned type = 0;
            if (candidate->GetType(type) != 0 || type != OBJ_JUMP_HOLE)
                continue;
            Vector const& pos = candidate->GetPosition();
            // The differences are rounded to float; the squares are summed z, y, x in double.
            float const dx = pos.x - shipPos.x;
            float const dy = pos.y - shipPos.y;
            float const dz = pos.z - shipPos.z;
            double const lengthSq = (double)dz * dz + (double)dy * dy +
                                    (double)dx * dx;
            if (!(lengthSq < JUMP_HOLE_WARNING_RANGE * JUMP_HOLE_WARNING_RANGE))
                continue;
            anomalyInRange = true;
            unsigned const id = candidate->GetID();
            if (AnomalyID != id)
            {
                AnomalyID = id;
                QueueHazardVoiceLine(VOICE_ANOMALY_DETECTED);
            }
        }
    }
    if (!anomalyInRange)
        AnomalyID = 0;
}

// Announce one hazard that newFlags has and ZoneFlags has not, the first match, and switch the
// radiation warning.
void HUDHazardWarning::AnnounceZoneHazards(CShip const* ship, unsigned newFlags)
{
    // Radiation is only reported outside an atmosphere.
    bool const outsideAtmosphere = ship->GetAtmosphereSolar() == nullptr;
    unsigned const radiation = newFlags & Universe::ZONE_PROP_DAMAGE;
    if (radiation != 0)
    {
        if (outsideAtmosphere)
            s_HUDRadiationZoneWarning = true;
    }
    else
    {
        s_HUDRadiationZoneWarning = false;
    }

    // One announcement per newly entered hazard, first match wins.
    if (radiation != 0 && (ZoneFlags & Universe::ZONE_PROP_DAMAGE) == 0)
    {
        if (outsideAtmosphere)
        {
            QueueHazardVoiceLine(VOICE_DANGER);
            QueueHazardVoiceLine(VOICE_RADIATION_DAMAGE);
        }
    }
    else if ((newFlags & ZONE_PROP_MINES) != 0 && (ZoneFlags & ZONE_PROP_MINES) == 0)
    {
        QueueHazardVoiceLine(VOICE_DANGER);
        QueueHazardVoiceLine(VOICE_MINES_DETECTED);
    }
    else if ((newFlags & ZONE_PROP_VOLATILE_GASES) != 0 &&
             (ZoneFlags & ZONE_PROP_VOLATILE_GASES) == 0)
    {
        QueueHazardVoiceLine(VOICE_DANGER);
        QueueHazardVoiceLine(VOICE_VOLATILE_GASES);
    }
    else if ((newFlags & Universe::ZONE_PROP_INTERFERENCE) != 0 && (ZoneFlags & Universe::ZONE_PROP_INTERFERENCE) == 0)
    {
        QueueHazardVoiceLine(VOICE_WARNING);
        QueueHazardVoiceLine(VOICE_SENSOR_EFFICIENCY);
    }
    else if ((newFlags & Universe::ZONE_PROP_DRAG) != 0 && (ZoneFlags & Universe::ZONE_PROP_DRAG) == 0)
    {
        QueueHazardVoiceLine(VOICE_WARNING);
        QueueHazardVoiceLine(VOICE_INCREASED_DRAG);
    }
}

// Retail: 0x004f5330
void UpdateHUDHazardWarning(float deltaSeconds)
{
    s_HUDHazardWarning.Update(deltaSeconds);
}

// Retail: 0x004f5340
bool IsHUDRadiationZoneWarningOn()
{
    return s_HUDRadiationZoneWarning;
}
