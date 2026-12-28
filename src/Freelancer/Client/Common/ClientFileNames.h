// The names in the files of the client that give no warning although the checking reader does not
// ask for them. One table per kind of file, see INIReader::WarnUnknownNames.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/INIReader.h"

// For a reader that checks only the keys of its own sections: another reader of the same file warns
// about sections.
inline constexpr UnreadName KEYS_ONLY[] = {
    {READ_ELSEWHERE, EVERY_SECTION, WHOLE_SECTION},
};

// navbar.ini (WinControl.cpp).
inline constexpr UnreadName NAVBAR_NAMES[] = {
    {READ_NOWHERE, "BaseFrame", "mouse_offset"},
};

// keylist.ini (NNPreferencesKeyMap.cpp).
inline constexpr UnreadName KEY_LIST_NAMES[] = {
    {READ_NOWHERE, "Group", "name"},
};

// hud.ini (HUD.cpp).
inline constexpr UnreadName HUD_NAMES[] = {
    {READ_NOWHERE, "Receiver", "action"},
    {READ_NOWHERE, "Receiver", "delay"},
    {READ_NOWHERE, "Receiver", "object"},
    {READ_NOWHERE, "Receiver", "open"},
    {READ_NOWHERE, "Receiver", "shut"},
    {READ_NOWHERE, "Receiver", "tool_tip_id"},
    {READ_NOWHERE, "Steer", "color"},
    {READ_NOWHERE, "Steer", "size"},
};

// Fonts (LoadFonts in FontImp.cpp). AddPrivateFontFiles reads [FontFiles].
inline constexpr UnreadName FONT_NAMES[] = {
    {READ_ELSEWHERE, "FontFiles", WHOLE_SECTION},
};

// Files with [Texture] and [Shape] (ShapeDB.cpp). Mouse.cpp reads the other section of mouse.ini,
// StarSphere.cpp those of stararch.ini.
inline constexpr UnreadName SHAPE_NAMES[] = {
    {READ_ELSEWHERE, "Cursor", WHOLE_SECTION},
    {READ_ELSEWHERE, "lens_flare", WHOLE_SECTION},
    {READ_ELSEWHERE, "lens_glow", WHOLE_SECTION},
    {READ_ELSEWHERE, "spines", WHOLE_SECTION},
    {READ_ELSEWHERE, "star", WHOLE_SECTION},
    {READ_ELSEWHERE, "star_glow", WHOLE_SECTION},
};

// cameras.ini (SpaceApp.cpp).
inline constexpr UnreadName CAMERA_NAMES[] = {
    {READ_NOWHERE, "ChaseCamera", WHOLE_SECTION},
};

// Cockpits (FirstPersonCamera.cpp). The other cameras read their own sections. [RearView],
// [ThirdPerson] and [Turret] are obsolete; their readers have a warning for them.
inline constexpr UnreadName COCKPIT_NAMES[] = {
    {READ_NOWHERE, "Cockpit", "head_turn"},
    {READ_NOWHERE, "Cockpit", "int_brightness"},
    {READ_NOWHERE, "CockpitCamera", WHOLE_SECTION},

    {READ_ELSEWHERE, "RearView", WHOLE_SECTION},
    {READ_ELSEWHERE, "RearViewCamera", WHOLE_SECTION},
    {READ_ELSEWHERE, "ThirdPerson", WHOLE_SECTION},
    {READ_ELSEWHERE, "Turret", WHOLE_SECTION},
    {READ_ELSEWHERE, "TurretCamera", WHOLE_SECTION},
};

// soundcfg.ini (SoundConfig.cpp).
inline constexpr UnreadName SOUND_CONFIG_NAMES[] = {
    {READ_NOWHERE, "CFG", "default_crv_attenuation"},
    {READ_NOWHERE, "CFG", "default_crv_pitch"},
    {READ_NOWHERE, "CFG", "default_loop_style"},
    {READ_NOWHERE, "CFG", "default_reverb"},
    {READ_NOWHERE, "CFG", "master_ambient"},
    {READ_NOWHERE, "CFG", "master_interface"},
    {READ_NOWHERE, "CFG", "master_music"},
    {READ_NOWHERE, "CFG", "master_sfx"},
    {READ_NOWHERE, "CFG", "master_voice"},
    {READ_NOWHERE, "reverb", WHOLE_SECTION},
};

// Voices (Voice.cpp). Content reads [mVoiceProp] (Voices.cpp).
inline constexpr UnreadName VOICE_NAMES[] = {
    {READ_ELSEWHERE, "mVoiceProp", WHOLE_SECTION},
};

// Debris (Debris.cpp). ArchetypeLoader.cpp of Common warns about the sections of the file.
inline constexpr UnreadName DEBRIS_NAMES[] = {
    {READ_NOWHERE, "Debris", "rotation_inertia"},
    {READ_ELSEWHERE, EVERY_SECTION, WHOLE_SECTION},
};

// gate_tunnel.ini (GateTunnel.cpp). near_alpha and far_alpha count only in [layer].
inline constexpr UnreadName GATE_TUNNEL_NAMES[] = {
    {READ_NOWHERE, "gate_tunnel", "fade_distance"},
    {READ_NOWHERE, "gate_tunnel", "far_alpha"},
    {READ_NOWHERE, "gate_tunnel", "near_alpha"},
    {READ_NOWHERE, "layer", "far_alpha_factor"},
    {READ_NOWHERE, "layer", "near_alpha_factor"},
};

// Nebulae (NebulaEffect.cpp).
inline constexpr UnreadName NEBULA_NAMES[] = {
    {READ_NOWHERE, "Exclusion Zones", "color"},
    {READ_NOWHERE, "Fog", "fog_enabled"},
    {READ_NOWHERE, "properties", WHOLE_SECTION},
};

// Rings of planets (PlanetRing.cpp).
inline constexpr UnreadName RING_NAMES[] = {
    {READ_NOWHERE, "Exterior", "fade_range"},
    {READ_NOWHERE, "Exterior", "inner_edge"},
    {READ_NOWHERE, "Exterior", "outer_edge"},
    {READ_NOWHERE, "Exterior", "thickness_edge"},
};

// MissionCreatedSolars.ini (MissionCreatedSolars.cpp). FindMissionCreatedNonDockableSolar reads the
// other section.
inline constexpr UnreadName MISSION_CREATED_SOLAR_NAMES[] = {
    {READ_ELSEWHERE, "MissionCreatedNonDockableSolar", WHOLE_SECTION},
};

// Asteroid fields (CliAsteroid.cpp), read twice: first for the client, then with
// ASTEROID_CUBE_NAMES for the field of Common. CliAsteroid.cpp reads the lines "zone" by themselves.
inline constexpr UnreadName ASTEROID_FIELD_NAMES[] = {
    {READ_NOWHERE, "DynamicAsteroids", "placement_offset"},
    {READ_NOWHERE, "properties", WHOLE_SECTION},

    {READ_ELSEWHERE, "Cube", WHOLE_SECTION},
    {READ_ELSEWHERE, "DynamicAsteroids", "zone"},
    {READ_ELSEWHERE, "Exclusion Zones", WHOLE_SECTION},
    {READ_ELSEWHERE, "ExclusionBand", "zone"},
    {READ_ELSEWHERE, "LootableZone", WHOLE_SECTION},
};

inline constexpr UnreadName ASTEROID_CUBE_NAMES[] = {
    {READ_NOWHERE, "Exclusion Zones", "exclude"},
    {READ_NOWHERE, "LootableZone", "asteroid_loot_commodity"},
    {READ_NOWHERE, "LootableZone", "asteroid_loot_container"},
    {READ_NOWHERE, "LootableZone", "asteroid_loot_count"},
    {READ_NOWHERE, "LootableZone", "asteroid_loot_difficulty"},
    {READ_ELSEWHERE, EVERY_SECTION, WHOLE_SECTION},
};
