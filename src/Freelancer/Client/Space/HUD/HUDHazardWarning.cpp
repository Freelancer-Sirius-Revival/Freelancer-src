// Voice warnings when the player's ship enters a dangerous zone, and the radiation warning of the
// HUD.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp.

#include "HUDTargetableObjects.h"
#include "HUDTargetBase.h"
#include "Common/Geometry.h"
#include "Common/Archetype.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/DecompExtended.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/Equip.h"
#include "Common/IObjInspectImpl.h"
#include "Space/PlayerBehavior.h"
#include "HUDTargetableObjectsInternal.h"

#include <algorithm>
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
#include <vector>

// Helpers local to this file.
namespace
{
    // Constants local to this file.
    // Seconds between two tests, and the radius around the ship in meters.
    const float HAZARD_SAMPLE_SECONDS = 2.0f;
    const float HAZARD_SAMPLE_RADIUS = 25.0f;

    bool s_JumpHoleVoice = true;

    const DecompExtended::Key HAZARD_WARNING_KEYS[] = {
        DecompExtended::Bool("Hud", "jump_hole_voice", &s_JumpHoleVoice, true,
                           DecompExtended::SIDE_CLIENT,
                           "The ship's computer says \"Anomaly detected\" when the player discovers "
                           "a jump hole; false is silent, as in the original."),
    };

    DecompExtended::Registration s_HazardWarningKeysRegistration(HAZARD_WARNING_KEYS);

    // Freelancer 1.1 asks for "anomaly_detected", which the voice files do not have.
    const unsigned VOICE_ANOMALY_DETECTED = CreateID("nnv_anomaly_detected");

    const unsigned VOICE_DANGER = CreateID("danger");

    const unsigned VOICE_RADIATION_DAMAGE = CreateID("radiation_damage_detected");

    const unsigned VOICE_MINES_DETECTED = CreateID("mines_detected");

    const unsigned VOICE_VOLATILE_GASES = CreateID("volatile_gases_detected");

    const unsigned VOICE_WARNING = CreateID("warning");

    const unsigned VOICE_SENSOR_EFFICIENCY = CreateID("sensor_efficiency_reduced");

    const unsigned VOICE_INCREASED_DRAG = CreateID("increased_drag_detected");

    HUDHazardWarning s_HUDHazardWarning = {0, HAZARD_SAMPLE_SECONDS};

    bool s_HUDRadiationZoneWarning = false;
} // namespace

// Not in a trade lane. A dead ship starts again without warnings.
// Retail: 0x004f4f50
void HUDHazardWarning::Update(float deltaSeconds)
{
    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
    bool reset = player == nullptr || player->IsDead();
    if (!reset)
    {
        const CSimple* const simple = ObjectCast<CSimple>(player->GetObject(), CObject::CLASS_SIMPLE);
        reset = simple == nullptr || simple->GetRelativeHealth() == 0.0f;
    }
    if (reset)
    {
        ZoneFlags = 0;
        Timer = HAZARD_SAMPLE_SECONDS;
        s_HUDRadiationZoneWarning = false;
        return;
    }

    const Vector& shipPos = player->GetPosition();

    const CShip* const ship = HUDShipOfObjRw(player);
    if (ship == nullptr)
        return;

    if (ship->IsUsingTradelane())
        return;

    const double elapsed = (double)deltaSeconds + Timer;
    Timer = (float)elapsed;
    if (elapsed < HAZARD_SAMPLE_SECONDS)
        return;

    // All zones that this sphere touches.
    const Universe::ISystem* const zones =
        static_cast<const Universe::ISystem*>(GetClientObjDB()->GetZoneDB());
    Geometry::Sphere query;
    query.center = shipPos;
    query.radius = HAZARD_SAMPLE_RADIUS;
    const unsigned newFlags = zones->GetSphereProperties(&query);

    if (newFlags != ZoneFlags)
        AnnounceZoneHazards(ship, newFlags);
    ZoneFlags = newFlags;
    Timer = 0.0f;
}

void AnnounceJumpHoleDiscovery()
{
    if (s_JumpHoleVoice)
        QueueHazardVoiceLine(VOICE_ANOMALY_DETECTED);
}

// Announces one new danger only. Radiation counts only outside of an atmosphere.
void HUDHazardWarning::AnnounceZoneHazards(const CShip* ship, unsigned newFlags)
{
    const bool outsideAtmosphere = ship->GetAtmosphereSolar() == nullptr;
    const unsigned radiation = newFlags & Universe::ZONE_PROP_DAMAGE;
    if (radiation != 0)
    {
        if (outsideAtmosphere)
            s_HUDRadiationZoneWarning = true;
    }
    else
    {
        s_HUDRadiationZoneWarning = false;
    }

    if (radiation != 0 && (ZoneFlags & Universe::ZONE_PROP_DAMAGE) == 0)
    {
        if (outsideAtmosphere)
        {
            QueueHazardVoiceLine(VOICE_DANGER);
            QueueHazardVoiceLine(VOICE_RADIATION_DAMAGE);
        }
    }
    else if ((newFlags & Universe::ZONE_PROP_MINES) != 0 && (ZoneFlags & Universe::ZONE_PROP_MINES) == 0)
    {
        QueueHazardVoiceLine(VOICE_DANGER);
        QueueHazardVoiceLine(VOICE_MINES_DETECTED);
    }
    else if ((newFlags & Universe::ZONE_PROP_VOLATILE_GASES) != 0 &&
             (ZoneFlags & Universe::ZONE_PROP_VOLATILE_GASES) == 0)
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
