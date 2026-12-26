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

namespace
{
    // Seconds between two tests, and the radius around the ship in meters.
    const float HAZARD_SAMPLE_SECONDS = 2.0f;
    const float HAZARD_SAMPLE_RADIUS = 25.0f;

    bool s_JumpHoleVoice = true;

    const DecompExtended::Key HAZARD_WARNING_KEYS[] = {
        DecompExtended::Bool("Hud", "jump_hole_voice", &s_JumpHoleVoice, true,
                           DecompExtended::SIDE_CLIENT,
                           "Ship's computer says \"Anomaly detected\" when the player discovers "
                           "a jump hole. false: no voice, as in the original."),
    };

    DecompExtended::Registration s_HazardWarningKeysRegistration(HAZARD_WARNING_KEYS);

    // Freelancer 1.1 asks for "anomaly_detected", which the voice files do not have.
    const VoiceLineID VOICE_ANOMALY_DETECTED = (VoiceLineID)CreateID("nnv_anomaly_detected");

    const VoiceLineID VOICE_DANGER = (VoiceLineID)CreateID("danger");

    const VoiceLineID VOICE_RADIATION_DAMAGE = (VoiceLineID)CreateID("radiation_damage_detected");

    const VoiceLineID VOICE_MINES_DETECTED = (VoiceLineID)CreateID("mines_detected");

    const VoiceLineID VOICE_VOLATILE_GASES = (VoiceLineID)CreateID("volatile_gases_detected");

    const VoiceLineID VOICE_WARNING = (VoiceLineID)CreateID("warning");

    const VoiceLineID VOICE_SENSOR_EFFICIENCY = (VoiceLineID)CreateID("sensor_efficiency_reduced");

    const VoiceLineID VOICE_INCREASED_DRAG = (VoiceLineID)CreateID("increased_drag_detected");

    // A danger of a zone and what the computer of the ship says about it. The first one that is new
    // is announced.
    struct ZoneHazard
    {
        unsigned Property; // Universe::ZONE_PROP_
        VoiceLineID Level;
        VoiceLineID Description;
    };
    const ZoneHazard ZONE_HAZARDS[] = {
        {Universe::ZONE_PROP_DAMAGE, VOICE_DANGER, VOICE_RADIATION_DAMAGE},
        {Universe::ZONE_PROP_MINES, VOICE_DANGER, VOICE_MINES_DETECTED},
        {Universe::ZONE_PROP_VOLATILE_GASES, VOICE_DANGER, VOICE_VOLATILE_GASES},
        {Universe::ZONE_PROP_INTERFERENCE, VOICE_WARNING, VOICE_SENSOR_EFFICIENCY},
        {Universe::ZONE_PROP_DRAG, VOICE_WARNING, VOICE_INCREASED_DRAG},
    };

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
    if ((newFlags & Universe::ZONE_PROP_DAMAGE) == 0)
        s_HUDRadiationZoneWarning = false;
    else if (outsideAtmosphere)
        s_HUDRadiationZoneWarning = true;

    const unsigned added = newFlags & ~ZoneFlags;
    for (const ZoneHazard& hazard : ZONE_HAZARDS)
    {
        if ((added & hazard.Property) == 0)
            continue;
        if (hazard.Property != Universe::ZONE_PROP_DAMAGE || outsideAtmosphere)
        {
            QueueHazardVoiceLine(hazard.Level);
            QueueHazardVoiceLine(hazard.Description);
        }
        return;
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
