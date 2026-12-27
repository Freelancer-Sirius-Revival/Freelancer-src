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
    float const HAZARD_SAMPLE_SECONDS = 2.0f;
    float const HAZARD_SAMPLE_RADIUS = 25.0f;

    bool s_JumpHoleVoice = true;

    const DecompExtended::Key HAZARD_WARNING_KEYS[] = {
        DecompExtended::Bool("Hud", "jump_hole_voice", &s_JumpHoleVoice, true,
                           DecompExtended::SIDE_CLIENT,
                           "The ship's computer says \"Anomaly detected\" when the player discovers "
                           "a jump hole; false is silent, as in the original."),
    };

    DecompExtended::Registration s_HazardWarningKeysRegistration(HAZARD_WARNING_KEYS);

    // Freelancer 1.1 asks for "anomaly_detected", which the voice files do not have.
    VoiceLineID const VOICE_ANOMALY_DETECTED = (VoiceLineID)CreateID("nnv_anomaly_detected");

    VoiceLineID const VOICE_DANGER = (VoiceLineID)CreateID("danger");

    VoiceLineID const VOICE_RADIATION_DAMAGE = (VoiceLineID)CreateID("radiation_damage_detected");

    VoiceLineID const VOICE_MINES_DETECTED = (VoiceLineID)CreateID("mines_detected");

    VoiceLineID const VOICE_VOLATILE_GASES = (VoiceLineID)CreateID("volatile_gases_detected");

    VoiceLineID const VOICE_WARNING = (VoiceLineID)CreateID("warning");

    VoiceLineID const VOICE_SENSOR_EFFICIENCY = (VoiceLineID)CreateID("sensor_efficiency_reduced");

    VoiceLineID const VOICE_INCREASED_DRAG = (VoiceLineID)CreateID("increased_drag_detected");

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
        CSimple const* const simple = ObjectCast<CSimple>(player->GetObject(), CObject::CLASS_SIMPLE);
        reset = simple == nullptr || simple->GetRelativeHealth() == 0.0f;
    }
    if (reset)
    {
        ZoneFlags = 0;
        Timer = HAZARD_SAMPLE_SECONDS;
        s_HUDRadiationZoneWarning = false;
        return;
    }

    Vector const& shipPos = player->GetPosition();

    CShip const* const ship = HUDShipOfObjRw(player);
    if (ship == nullptr)
        return;

    if (ship->IsUsingTradelane())
        return;

    double const elapsed = (double)deltaSeconds + Timer;
    Timer = (float)elapsed;
    if (elapsed < HAZARD_SAMPLE_SECONDS)
        return;

    // All zones that this sphere touches.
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

void AnnounceJumpHoleDiscovery()
{
    if (s_JumpHoleVoice)
        QueueHazardVoiceLine(VOICE_ANOMALY_DETECTED);
}

// Announces one new danger only. Radiation counts only outside of an atmosphere.
void HUDHazardWarning::AnnounceZoneHazards(CShip const* ship, unsigned newFlags)
{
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
