// Loader and lookup for the [EffectType] and effect LOD ini sections.
//
// EffectTypeIndexFromName / EffectTypeInfoByIndex serve the type table; EffectTypeLODBlend turns
// a distance into a fade amount from the LOD screen-size table. The tables are declared in
// EffectTypes.h.
//
// Retail: freelancer.exe, Client\Space\EffectTypes.cpp and Client\cmn\VisEffectArch.cpp.

#include "EffectTypes.h"

#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Core/PerfOptions.h"

#include <string.h>

// Constants local to this file.
namespace
{
    char const* const EFFECT_LOD_INI_NAMES[EFFECT_LOD_TYPE_COUNT] = {
        "none",
        "lod_type_trail",
        "lod_type_weapon",
        "lod_type_small",
        "lod_type_medium",
        "lod_type_large",
        "lod_type_small_distant",
    };

    // Names matched by [EffectType] lod_type=.
    char const* const EFFECT_LOD_TYPE_NAMES[EFFECT_LOD_TYPE_COUNT] = {
        "EFT_LOD_NONE",
        "EFT_LOD_TRAIL",
        "EFT_LOD_WEAPON",
        "EFT_LOD_SMALL",
        "EFT_LOD_MEDIUM",
        "EFT_LOD_LARGE",
        "EFT_LOD_SMALL_DISTANT",
    };

    const DecompExtended::Key EFFECT_TYPE_KEYS[] = {
        DecompExtended::Float("Effects", "distance_scale", &g_EffectDistanceScale, 15.0f,
                              DecompExtended::SIDE_CLIENT, "factor",
                              "Factor on both pbubble distances of every effect type "
                              "(effects.ini): above 1 particle and beam effects such as shots, "
                              "engine trails, explosions and jump holes are drawn from farther "
                              "away. In multiplayer this gives the player effects seen from "
                              "farther away; servers that forbid it need their own check.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_EffectTypeKeysRegistration(EFFECT_TYPE_KEYS);

    // The radius a negative [EffectType] radius is replaced with.
    constexpr float NEGATIVE_RADIUS_REPLACEMENT = 1.0f;
    // Below this distance RowBlend gives full detail without asking the camera.
    constexpr double LOD_MIN_DISTANCE = 1e-05;
    // An [EffectLOD] size no section has set.
    constexpr float LOD_SIZE_UNSET = -1.0f;
} // namespace

float g_EffectDistanceScale = 15.0f;

// An initialised table, no run-time seeding; [EffectType] sections overlay it in place.
EffectTypeInfo g_EffectTypeTable[EFFECT_TYPE_COUNT] = {
        {"EFT_NONE", 0.f, 0.f, EFT_LOD_NONE, 10.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_SMALL", 1.f, 0.5f, EFT_LOD_SMALL, 10.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_MEDIUM", 1.f, 0.5f, EFT_LOD_MEDIUM, 50.f, true, true, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_LARGE", 1.f, 0.5f, EFT_LOD_LARGE, 100.f, true, true, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_DEBRIS", 0.f, 0.f, EFT_LOD_SMALL, 10.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_SHIP", 1.f, 0.5f, EFT_LOD_MEDIUM, 50.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_MISSILE", 0.f, 0.f, EFT_LOD_SMALL_DISTANT, 7.5f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_MINE", 0.f, 0.f, EFT_LOD_SMALL_DISTANT, 7.5f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_MUZZLE_FLASH", 0.f, 0.f, EFT_LOD_SMALL_DISTANT, 5.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_MUZZLE_LARGE_FLASH", 1.f, 0.5f, EFT_LOD_SMALL_DISTANT, 7.5f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_MISSILE_DRIVE", 0.5f, 0.5f, EFT_LOD_WEAPON, 100.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_PROJ", 1.f, 0.5f, EFT_LOD_WEAPON, 15.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_LARGE_PROJ", 1.f, 0.5f, EFT_LOD_LARGE, 50.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_IMPACT", 0.5f, 0.5f, EFT_LOD_SMALL_DISTANT, 7.5f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_LARGE_IMPACT", 1.f, 0.5f, EFT_LOD_MEDIUM, 20.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_COUNTER_MEASURE", 1.f, 0.5f, EFT_LOD_SMALL_DISTANT, 7.5f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_MINE", 1.f, 0.5f, EFT_LOD_MEDIUM, 20.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_HULL", 0.5f, 0.5f, EFT_LOD_SMALL_DISTANT, 7.5f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_LARGE_SHIELD", 1.f, 0.5f, EFT_LOD_LARGE, 100.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_SHIELD", 0.5f, 0.5f, EFT_LOD_SMALL, 5.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_CRUISE", 0.5f, 0.5f, EFT_LOD_SMALL_DISTANT, 7.5f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_SMOKE", 0.5f, 0.5f, EFT_LOD_MEDIUM, 20.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_LARGE_SMOKE", 0.5f, 0.5f, EFT_LOD_LARGE, 20.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_DEBRIS_TRAIL", 0.5f, 0.5f, EFT_LOD_SMALL, 5.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_ENGINE_CONTRAIL", 0.f, 0.f, EFT_LOD_SMALL, 5.f, true, true, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_ENGINE_TRAIL", 1.f, 0.5f, EFT_LOD_TRAIL, 100.f, true, true, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_ENGINE_LARGE_TRAIL", 1.f, 0.5f, EFT_LOD_TRAIL, 100.f, true, true, EFFECT_RUN_TIME_UNLIMITED, 5.f, 500.f, 2000.f},
        {"EFT_ENGINE_FIRE", 0.5f, 0.5f, EFT_LOD_SMALL_DISTANT, 7.5f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_ENGINE_LARGE_FIRE", 0.5f, 0.5f, EFT_LOD_SMALL_DISTANT, 25.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 250.f, 1000.f},
        {"EFT_ENGINE_THRUSTER", 0.f, 0.f, EFT_LOD_SMALL_DISTANT, 7.5f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_EQUIP_CLOAK", 1.f, 0.5f, EFT_LOD_SMALL, 5.f, false, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_EQUIP_LARGE_CLOAK", 1.f, 0.5f, EFT_LOD_MEDIUM, 100.f, false, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 500.f, 1500.f},
        {"EFT_EQUIP_ATTACHED", 1.f, 0.5f, EFT_LOD_LARGE, 100.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_EQUIP_ATTACHED_LARGE", 1.f, 0.5f, EFT_LOD_LARGE, 500.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 1000.f, 5000.f},
        {"EFT_EQUIP_ATTACHED_INSANELY_LARGE", 1.f, 0.5f, EFT_LOD_LARGE, 500.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 1000.f, 5000.f},
        {"EFT_MISC_DUST", 0.5f, 0.5f, EFT_LOD_NONE, 500.f, true, true, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_MOTION_DUST", 1.f, 1.f, EFT_LOD_NONE, 500.f, true, true, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_JUMP_EFFECTS", 1.f, 0.5f, EFT_LOD_NONE, 0.f, true, true, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_JUMP_GATE_EFFECTS", 1.f, 0.5f, EFT_LOD_NONE, 0.f, true, true, EFFECT_RUN_TIME_UNLIMITED, 5.f, 1000.f, 2500.f},
        {"EFT_LANE_ACTIVE", 0.5f, 0.5f, EFT_LOD_NONE, 50.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_LANE_TUBE", 1.f, 0.5f, EFT_LOD_NONE, 50.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_LANE_SHIP", 0.5f, 0.5f, EFT_LOD_MEDIUM, 50.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_LANE_SHIP_TRAVEL", 0.5f, 0.5f, EFT_LOD_MEDIUM, 50.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_CUSTOM_EFFECTS", 0.f, 0.f, EFT_LOD_LARGE, -1.f, false, false, 15.f, 5.f, 100.f, 500.f},
        {"EFT_CODE_PROJ_EFFECT", 1.f, 0.5f, EFT_LOD_WEAPON, 15.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_TRACTORBEAM", 1.f, 1.f, EFT_LOD_NONE, -1.f, true, true, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
        {"EFT_FLASHLIGHT", 1.f, 1.f, EFT_LOD_NONE, -1.f, true, false, EFFECT_RUN_TIME_UNLIMITED, 5.f, 100.f, 500.f},
    };

// Every size of every row starts unset.
EffectLODSizes g_EffectLODTable[EFFECT_LOD_TABLE_ROWS] = {
    {LOD_SIZE_UNSET, LOD_SIZE_UNSET, LOD_SIZE_UNSET}, {LOD_SIZE_UNSET, LOD_SIZE_UNSET, LOD_SIZE_UNSET},
    {LOD_SIZE_UNSET, LOD_SIZE_UNSET, LOD_SIZE_UNSET}, {LOD_SIZE_UNSET, LOD_SIZE_UNSET, LOD_SIZE_UNSET},
    {LOD_SIZE_UNSET, LOD_SIZE_UNSET, LOD_SIZE_UNSET}, {LOD_SIZE_UNSET, LOD_SIZE_UNSET, LOD_SIZE_UNSET},
    {LOD_SIZE_UNSET, LOD_SIZE_UNSET, LOD_SIZE_UNSET}, {LOD_SIZE_UNSET, LOD_SIZE_UNSET, LOD_SIZE_UNSET},
};

// Retail: 0x004fd500
int EffectTypeIndexFromName(char const* nickname)
{
    // EFFECT_TYPE_COUNT when nothing matched.
    int index = 0;
    for (; index < EFFECT_TYPE_COUNT; ++index)
    {
        if (strcmp(g_EffectTypeTable[index].Nickname, nickname) == 0)
            break;
    }
    return index;
}

// Retail: 0x004fd560
EffectTypeInfo* EffectTypeInfoByIndex(int index)
{
    // No range test.
    return &g_EffectTypeTable[index];
}

// Retail: 0x004fd570
bool EffectTypeWithinPerf(int index)
{
    // The row's Priority (no range test) against the perf level;
    // true when perf is below or equal, never when unordered.
    float const perf = GetPerfGenericEffectPerf();
    float const priority = g_EffectTypeTable[index].Priority;
    return perf < priority || perf == priority;
}

// Overlay the defaults in place. An unknown nickname leaves the last valid row selected.
// Retail: 0x004fd5a0
bool LoadEffectTypeSection(INIReader* reader)
{

    EffectTypeInfo* current = nullptr;
    bool haveValue = reader->ReadValue();
    while (haveValue)
    {
        if (reader->IsValue("nickname"))
        {
            char const* nick = reader->GetValueString();
            int index = EffectTypeIndexFromName(nick);
            if (index >= EFFECT_TYPE_COUNT)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                      "EffectTypes: unknown type");
            }
            else
            {
                current = &g_EffectTypeTable[index];
            }
        }
        else if (current != nullptr)
        {
            if (reader->IsValue("priority"))
                current->Priority = reader->GetValueFloat(0);
            else if (reader->IsValue("generic_priority"))
                current->GenericPriority = reader->GetValueFloat(0);
            else if (reader->IsValue("lod_type"))
            {
                // GetValueString() is re-read every pass.
                for (int lod = EFT_LOD_TRAIL; lod < EFFECT_LOD_TYPE_COUNT; ++lod)
                {
                    if (_stricmp(reader->GetValueString(), EFFECT_LOD_TYPE_NAMES[lod]) == 0)
                    {
                        current->LODType = (EffectLODType)lod;
                        break;
                    }
                }
            }
            else if (reader->IsValue("radius"))
            {
                // Only a strictly negative value is reported and replaced with 1.0; NaN is
                // stored as read.
                float radius = reader->GetValueFloat(0);
                if (radius < 0.0f)
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: effect type (%s) has negative radius",
                          __FILE__, __LINE__, current->Nickname);
                    radius = NEGATIVE_RADIUS_REPLACEMENT;
                }
                current->Radius = radius;
            }
            else if (reader->IsValue("visibility"))
            {
                char const* value = reader->GetValueString();
                current->VisibilityOffscreen = _stricmp(value, "EXIST_OFFSCREEN") == 0;
            }
            else if (reader->IsValue("update"))
            {
                char const* value = reader->GetValueString();
                current->UpdateOffscreen = _stricmp(value, "UPDATE_OFFSCREEN") == 0;
            }
            else if (reader->IsValue("run_time"))
                current->RunTime = reader->GetValueFloat(0);
            else if (reader->IsValue("fps"))
                current->Fps = reader->GetValueFloat(0);
            else if (reader->IsValue("pbubble"))
            {
                // Warns only when far is strictly below near.
                current->PbubbleNear = reader->GetValueFloat(0);
                current->PbubbleFar = reader->GetValueFloat(1);
                if (current->PbubbleFar < current->PbubbleNear)
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                          "pbubble ranges backwards");
                }
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: EffectType (%s) has unknown parameter (%s)",
                      __FILE__, __LINE__, current->Nickname, reader->GetFileName());
            }
        }
        haveValue = reader->ReadValue();
    }
    return current != nullptr;
}

// The first value selects the LOD row. Missing size values keep their previous settings.
// Retail: 0x0042dae0
bool LoadEffectLODSection(INIReader* reader)
{
    // The table's -1.0 defaults are set at its definition (see above).
    bool haveValue = reader->ReadValue();
    if (!haveValue || !reader->IsValue("type"))
        return false;

    char const* typeName = reader->GetValueString();
    unsigned lod = EFT_LOD_TRAIL;
    for (; lod < (unsigned)EFFECT_LOD_TYPE_COUNT; ++lod)
    {
        if (_stricmp(typeName, EFFECT_LOD_INI_NAMES[lod]) == 0)
            break;
    }
    if (lod >= (unsigned)EFFECT_LOD_TYPE_COUNT)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: invalid LOD type (%s)",
              __FILE__, __LINE__, typeName);
        return false;
    }

    EffectLODSizes* row = &g_EffectLODTable[lod];
    haveValue = reader->ReadValue();
    if (!haveValue)
        return true;
    do
    {
        if (reader->IsValue("max_lod_screen_size"))
            row->MaxLODScreenSize = reader->GetValueFloat(0);
        else if (reader->IsValue("min_lod_screen_size"))
            row->MinLODScreenSize = reader->GetValueFloat(0);
        else if (reader->IsValue("min_screen_size"))
            row->MinScreenSize = reader->GetValueFloat(0);
        haveValue = reader->ReadValue();
    } while (haveValue);
    return true;
}

// Test the minimum visible size separately so a visible effect can still have zero blend.
// Retail: 0x0042da00
bool EffectLODSizes::RowBlend(ICamera* cam, float distance, float radius, float* outBlend) const
{
    // Only a distance strictly below LOD_MIN_DISTANCE gives 1.0 straight away.
    if ((double)distance < LOD_MIN_DISTANCE)
    {
        *outBlend = 1.0f;
        return true;
    }

    // GetXScaleOverNear first (rounded to float), then GetZNear times it; the rest unrounded.
    float const xScale = (float)cam->GetXScaleOverNear();
    double const zNear = cam->GetZNear();
    double const screenSize =
        ((double)radius / distance) * (zNear * (double)xScale);

    // At or below min_screen_size (or NaN) the effect is not drawn.
    if (!(screenSize > MinScreenSize))
    {
        *outBlend = 0.0f;
        return false;
    }

    // Clamped to [0, 1].
    double blend = (screenSize - MinLODScreenSize) /
                   ((double)MaxLODScreenSize - MinLODScreenSize);
    if (blend > 1.0)
    {
        *outBlend = 1.0f;
        return true;
    }
    if (blend < 0.0)
        blend = 0.0;
    *outBlend = (float)blend;
    return true;
}

// Retail: 0x0042dcd0
bool EffectTypeLODBlend(int typeIndex, ICamera* cam, float distance, float* outBlend)
{
    // lod_type must be 1..6 (signed).
    EffectTypeInfo const* const info = EffectTypeInfoByIndex(typeIndex);
    if (info->LODType > EFT_LOD_NONE && info->LODType < EFFECT_LOD_TYPE_COUNT)
        return g_EffectLODTable[info->LODType].RowBlend(cam, distance, info->Radius,
                                                        outBlend);
    *outBlend = 1.0f;
    return true;
}
