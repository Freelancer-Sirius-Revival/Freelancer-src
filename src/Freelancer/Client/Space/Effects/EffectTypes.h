// The effect types ([EffectType]) and the sizes on the screen at which effects fade ([EffectLOD]).

#pragma once

// The order of g_EffectTypeTable.
enum EffectType : int
{
    EFT_NONE = 0x0,
    EFT_EXPLOSION_SMALL = 0x1,
    EFT_EXPLOSION_MEDIUM = 0x2,
    EFT_EXPLOSION_LARGE = 0x3,
    EFT_EXPLOSION_DEBRIS = 0x4,
    EFT_EXPLOSION_SHIP = 0x5,
    EFT_EXPLOSION_MISSILE = 0x6,
    EFT_EXPLOSION_MINE = 0x7,
    EFT_MUZZLE_FLASH = 0x8,
    EFT_MUZZLE_LARGE_FLASH = 0x9,
    EFT_MISSILE_DRIVE = 0xa,
    EFT_WEAPON_PROJ = 0xb,
    EFT_WEAPON_LARGE_PROJ = 0xc,
    EFT_WEAPON_IMPACT = 0xd,
    EFT_WEAPON_LARGE_IMPACT = 0xe,
    EFT_WEAPON_COUNTER_MEASURE = 0xf,
    EFT_WEAPON_MINE = 0x10,
    EFT_DAMAGE_HULL = 0x11,
    EFT_DAMAGE_LARGE_SHIELD = 0x12,
    EFT_DAMAGE_SHIELD = 0x13,
    EFT_DAMAGE_CRUISE = 0x14,
    EFT_DAMAGE_SMOKE = 0x15,
    EFT_DAMAGE_LARGE_SMOKE = 0x16,
    EFT_DEBRIS_TRAIL = 0x17,
    EFT_ENGINE_CONTRAIL = 0x18,
    EFT_ENGINE_TRAIL = 0x19,
    EFT_ENGINE_LARGE_TRAIL = 0x1a,
    EFT_ENGINE_FIRE = 0x1b,
    EFT_ENGINE_LARGE_FIRE = 0x1c,
    EFT_ENGINE_THRUSTER = 0x1d,
    EFT_EQUIP_CLOAK = 0x1e,
    EFT_EQUIP_LARGE_CLOAK = 0x1f,
    EFT_EQUIP_ATTACHED = 0x20,
    EFT_EQUIP_ATTACHED_LARGE = 0x21,
    EFT_EQUIP_ATTACHED_INSANELY_LARGE = 0x22,
    EFT_MISC_DUST = 0x23,
    EFT_MOTION_DUST = 0x24,
    EFT_JUMP_EFFECTS = 0x25,
    EFT_JUMP_GATE_EFFECTS = 0x26,
    EFT_LANE_ACTIVE = 0x27,
    EFT_LANE_TUBE = 0x28,
    EFT_LANE_SHIP = 0x29,
    EFT_LANE_SHIP_TRAVEL = 0x2a,
    EFT_CUSTOM_EFFECTS = 0x2b,
    EFT_CODE_PROJ_EFFECT = 0x2c,
    EFT_TRACTORBEAM = 0x2d,
    EFT_FLASHLIGHT = 0x2e,
    EFT_NUMTYPES = 0x2f,
};

constexpr int EFFECT_TYPE_COUNT = EFT_NUMTYPES;

// lod_type of [EffectType] and type of [EffectLOD]. The index of the row in g_EffectLODTable.
enum EffectLODType
{
    EFT_LOD_NONE = 0,
    EFT_LOD_TRAIL,
    EFT_LOD_WEAPON,
    EFT_LOD_SMALL,
    EFT_LOD_MEDIUM,
    EFT_LOD_LARGE,
    EFT_LOD_SMALL_DISTANT
};

constexpr int EFFECT_LOD_TYPE_COUNT = EFT_LOD_SMALL_DISTANT + 1;
// Rows 0 and 7 are not used.
constexpr int EFFECT_LOD_TABLE_ROWS = 8;

struct EffectTypeInfo
{
    const char* Nickname;
    float Priority;
    float GenericPriority;
    EffectLODType LODType;    // lod_type
    float Radius;
    bool VisibilityOffscreen;
    bool UpdateOffscreen;
    float RunTime;            // run_time in seconds; negative: until it is ended
    float PbubbleNear;
    float PbubbleFar;
};

// Effects of such a type run until they are ended, and their archetypes loop.
constexpr float EFFECT_RUN_TIME_UNLIMITED = -1.0f;

struct ICamera;

struct EffectLODSizes
{
    float MaxLODScreenSize;
    float MinLODScreenSize;
    float MinScreenSize;

    // False when the effect is too small on the screen to be drawn. outBlend: 0 at MinLODScreenSize
    // to 1 at MaxLODScreenSize.
    bool RowBlend(const ICamera* cam, float distance, float radius, float* outBlend) const;
};

extern EffectTypeInfo g_EffectTypeTable[EFFECT_TYPE_COUNT];

// [Effects] distance_scale of decomp_extended.ini: a factor for the pbubble distances of particle
// and beam effects.
extern float g_EffectDistanceScale;
extern EffectLODSizes g_EffectLODTable[EFFECT_LOD_TABLE_ROWS];

// EFFECT_TYPE_COUNT for an unknown name.
int EffectTypeIndexFromName(const char* nickname);

// index must be valid.
EffectTypeInfo* EffectTypeInfoByIndex(int index);

// False when the effects option leaves out this type. index must be valid.
bool EffectTypeWithinPerf(int index);

// Reads one [EffectType] section.
bool LoadEffectTypeSection(class INIReader* reader);

// Reads one [EffectLOD] section.
bool LoadEffectLODSection(class INIReader* reader);

// EffectLODSizes::RowBlend for the type. Always true with 1 for a type without lod_type.
bool EffectTypeLODBlend(int typeIndex, const ICamera* cam, float distance, float* outBlend);
