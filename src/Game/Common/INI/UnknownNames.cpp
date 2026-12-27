// The sections and keys that INIReader::WarnUnknownNames does not report, and the setting for the
// warnings.
//
// Decomp-only: no retail counterpart.

#include "UnknownNamesInternal.h"

#include "Common/DecompExtended.h"
#include "DACOM/CallDacomStricmp.h"

#include <ctype.h>

#include <vector>

// Types and helpers local to this file.
namespace
{
    bool s_WarnUnknownNames = true;

    const DecompExtended::Key UNKNOWN_NAME_KEYS[] = {
        DecompExtended::Bool("Log", "warn_unknown_ini_names", &s_WarnUnknownNames, true,
                           DecompExtended::SIDE_BOTH,
                           "Warn when a file of ship, equipment, solar, asteroid or explosion "
                           "archetypes has a section or key that the game does not know, usually "
                           "a typing error of a mod. The message names the file and the line. The "
                           "original skips such lines without a message."),
    };

    DecompExtended::Registration s_UnknownNameKeysRegistration(UNKNOWN_NAME_KEYS);

    // A section with keys. No keys: the section itself. No section: the keys of every section.
    struct SectionNames
    {
        char const* Section;
        std::vector<char const*> Keys;
    };

    // Names in the files of the original game that nothing reads.
    std::vector<SectionNames> const ORIGINAL_LEFTOVERS = {
        {"AsteroidMine", {"explosion_impulse"}},
        {"Explosion", {"strength"}},
    };

    // Names that another reader of the file uses. FLServer has no client part of the archetypes
    // (CliArch.cpp), and explosions.ini also has the [Debris] sections of the client.
    std::vector<SectionNames> const READ_ELSEWHERE = {
        {"Debris", {}},

        {nullptr, {"material_library", "LODranges", "MinSpecLOD", "distance_render",
                   "envmap_material", "surface_hit_effects"}},
        {"AttachedFX", {"particles", "use_throttle"}},
        {"CounterMeasure", {"const_effect", "const_effect_delay", "one_shot_sound"}},
        {"CounterMeasureDropper", {"dry_fire_sound", "flash_particle_name", "flash_radius",
                                   "light_anim"}},
        {"DynamicAsteroid", {"particle_effect"}},
        {"Engine", {"character_loop_sound", "character_pitch_range", "character_start_sound",
                    "cruise_backfire_sound", "cruise_disrupt_effect", "cruise_disrupt_sound",
                    "cruise_loop_sound", "cruise_start_sound", "cruise_stop_sound",
                    "engine_kill_sound", "flame_effect", "inside_sound_cone",
                    "outside_cone_attenuation", "outside_sound_cone", "rumble_atten_range",
                    "rumble_pitch_range", "rumble_sound", "trail_effect", "trail_effect_player"}},
        {"Gun", {"dry_fire_sound", "flash_particle_name", "flash_radius", "light_anim",
                 "turret_sound"}},
        {"InternalFX", {"inside_sound_cone", "outside_cone_attenuation", "outside_sound_cone",
                        "use_sound"}},
        {"Light", {"avg_delay", "blink_duration", "bulb_size", "color", "flare_cone", "glow_color",
                   "glow_size", "intensity", "lightsource_cone", "min_color"}},
        {"Mine", {"const_effect", "const_effect_delay", "one_shot_sound"}},
        {"MineDropper", {"dry_fire_sound", "flash_particle_name", "flash_radius", "light_anim"}},
        {"Munition", {"const_effect", "const_effect_delay", "HP_trail_parent",
                      "munition_hit_effect", "one_shot_sound"}},
        {"RepairDroid", {"active_effect"}},
        {"ShieldGenerator", {"shield_collapse_particle", "shield_collapse_sound",
                             "shield_hit_effects", "shield_rebuilt_sound"}},
        {"Ship", {"bay_doors_close_snd", "bay_doors_open_snd", "camera_angular_acceleration",
                  "camera_angular_slerp_multiplier", "camera_horizontal_turn_angle",
                  "camera_offset", "camera_turn_look_ahead_slerp_amount",
                  "camera_vertical_turn_down_angle", "camera_vertical_turn_up_angle", "cockpit",
                  "pilot_mesh"}},
        {"Solar", {"animated_textures", "close_sound", "infocard_ids", "open_sound",
                   "shape_name"}},
        {"Thruster", {"hp_particles", "particles"}},
        {"Tractor", {"color", "operating_effect", "tractor_complete_snd"}},
        {"TradeLane", {"activation_end", "activation_start", "secs_before_enter",
                       "secs_before_exit", "secs_before_splash", "spin_accel", "spin_max",
                       "tl_player_disrupt", "tl_player_enter", "tl_player_exit",
                       "tl_player_splash", "tl_player_travel", "tl_ring_active",
                       "tl_ring_active_end", "tl_ring_active_loop", "tl_ring_active_start",
                       "tl_ring_shield", "tl_ring_tube", "tl_ship_disrupt", "tl_ship_enter",
                       "tl_ship_exit", "tl_ship_splash", "tl_ship_travel"}},
    };

    bool Contains(std::vector<SectionNames> const& sections, char const* section, char const* key)
    {
        for (SectionNames const& names : sections)
        {
            if (names.Section != nullptr && CallDacomStricmp(names.Section, section) != 0)
                continue;
            if (key == nullptr)
            {
                if (names.Keys.empty())
                    return true;
                continue;
            }
            for (char const* const name : names.Keys)
            {
                if (CallDacomStricmp(name, key) == 0)
                    return true;
            }
        }
        return false;
    }

    // A line of dashes between two parts of a file is no key.
    bool HasLetterOrDigit(char const* name)
    {
        for (char const* cursor = name; *cursor != '\0'; cursor += 1)
        {
            if (isalnum((unsigned char)*cursor))
                return true;
        }
        return false;
    }
} // namespace

bool UnknownNameWarningsEnabled()
{
    return s_WarnUnknownNames;
}

bool IsExpectedUnreadName(char const* section, char const* key)
{
    if (!HasLetterOrDigit(key != nullptr ? key : section))
        return true;
    return Contains(ORIGINAL_LEFTOVERS, section, key) || Contains(READ_ELSEWHERE, section, key);
}
