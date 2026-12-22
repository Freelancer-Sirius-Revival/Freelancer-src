// AsteroidField: one asteroid field, read from its INI section and updated each frame.
//
// PopulateAsteroids creates cubes around the observers, FlushChanges deletes the far ones. Declared
// in AsteroidSystem.h.
//
// Retail: Common.dll, Common\CAsteroidSystem.cpp.

#include "Common/AsteroidSystem.h"
#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "Common/Archetype.h"
#include "DACOM/DACOM.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"
#include "Math/X87Trig.h"

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <tuple>
#include <utility>

namespace CmnAsteroid
{
// Constants local to this file.
namespace
{
    // The default turns of a cube. The 90 degree turn is one float step below HALF_PI_FLOAT.
    constexpr float CUBE_TURN_90_DEGREES = 1.5707963f;
    constexpr float CUBE_TURN_270_DEGREES = PI_FLOAT + HALF_PI_FLOAT;

    constexpr int MIN_LOOT_DIFFICULTY = 1;
    constexpr int MAX_LOOT_DIFFICULTY = 100;

    // A cube without an observer is removed after this many seconds.
    constexpr float CUBE_FAR_SECONDS = 3.0f;

    // NearFieldFraction uses (fill distance + cube size) times this without a distance.
    constexpr float NEAR_FIELD_DEFAULT_DISTANCE_SCALE = 1.2f;

    constexpr float MIN_DIRECTION_LENGTH = 0.0001f;

    // In cube sizes: how near a neighbouring grid cube must be, and where the one cube ahead of the
    // observer is.
    constexpr double GRID_CUBE_REACH = 0.99;
    constexpr double AHEAD_CUBE_DISTANCE = 1.25;
    constexpr float AHEAD_CUBE_RANGE_SQUARED = 1000.0f * 1000.0f;

    // A negative value keeps the frequency of the field.
    constexpr float NO_ZONE_EMPTY_FREQUENCY = -1.0f;
} // namespace

// Variables local to this file.
namespace
{
    float s_NearFieldMarginScale = 1.74f;

    const DecompExtended::Key ASTEROID_FIELD_KEYS[] = {
        DecompExtended::Float("AsteroidField", "near_field_margin_scale", &s_NearFieldMarginScale,
                            1.74f, DecompExtended::SIDE_MUST_MATCH, "factor",
                            "Generate asteroid cubes around a point "
                            "within the zone radius plus (cube_size "
                            "+ fill_dist) times this factor. Larger "
                            "margins increase the work per frame.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_AsteroidFieldKeysRegistration(ASTEROID_FIELD_KEYS);
} // namespace

// Helpers local to this file.
namespace
{
    // No exclusion line came before the key, or its zone does not exist.
    void LogExclusionKeyWithoutZone(INIReader& reader)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: %s: [Exclusion Zones] %s follows no existing exclusion zone; "
              "the line is ignored\n",
              __FILE__, __LINE__, reader.GetFileName(), reader.GetNamePtr());
    }

    void LoadCubeAsteroidEntry(INIReader& reader, int archCubeSize, std::list<AsteroidCubeArchEntry>& archList)
    {
        IDString nameID;
        nameID.ID = CreateID(reader.GetValueString(0));
        Archetype::CAsteroidArchetype* const arch =
            Archetype::GetAsteroid(Archetype::GetAsteroidID(nameID));
        if (arch == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Cube] asteroid %s names no asteroid "
                  "archetype; the line is ignored\n",
                  __FILE__, __LINE__, reader.GetFileName(),
                  reader.GetValueString(0));
            return;
        }
        arch->Load();
        if (arch->Companion != nullptr)
            Archetype::CliObjLoad(arch->Companion, 0);

        // The entry releases the archetype, see AsteroidSystem.h.
        archList.push_back(AsteroidCubeArchEntry());
        AsteroidCubeArchEntry& entry = archList.back();
        entry.Arch = arch;

        // From -1 to 1, in halves of the cube. The third value is rounded after its clamp; client
        // and server need the same positions.
        float extentX = reader.GetValueFloat(1);
        float extentY = reader.GetValueFloat(2);
        double extentZ = reader.ValueNum(3);
        if (extentX < -1.0f)
            extentX = -1.0f;
        else if (extentX > 1.0f)
            extentX = 1.0f;
        if (extentY < -1.0f)
            extentY = -1.0f;
        else if (extentY > 1.0f)
            extentY = 1.0f;
        if (extentZ < -1.0)
            extentZ = -1.0;
        else if (extentZ > 1.0)
            extentZ = 1.0;
        double const halfCube = (double)archCubeSize * 0.5;
        entry.Extent.x = (float)(halfCube * extentX);
        entry.Extent.y = (float)(halfCube * extentY);
        entry.Extent.z = (float)(halfCube * (float)extentZ);

        Vector angles = {0.0f, 0.0f, 0.0f};
        if (reader.IsValueEmpty(4) || reader.IsValueEmpty(5) ||
            reader.IsValueEmpty(6))
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                  __FILE__, __LINE__,
                  "invalid rotation specified for an asteroid");
        }
        else
        {
            angles = reader.GetVector(4);
        }

        // The cosine is rounded, the sine is not; client and server need the same orientation.
        Matrix& entryOrient = entry.Orient;
        {
            double const r = (double)angles.x * DEGREES_TO_RADIANS_FLOAT;
            double const c = X87CosF(r);
            double const s = X87Sin(r);
            for (int col = 0; col < 3; ++col)
            {
                double const a = entryOrient.e[1][col];
                double const b = entryOrient.e[2][col];
                entryOrient.e[1][col] = (float)(c * a - s * b);
                entryOrient.e[2][col] = (float)(a * s + c * b);
            }
        }
        {
            double const r = (double)angles.y * DEGREES_TO_RADIANS_FLOAT;
            double const c = X87CosF(r);
            double const s = X87Sin(r);
            for (int col = 0; col < 3; ++col)
            {
                double const a = entryOrient.e[0][col];
                double const b = entryOrient.e[2][col];
                entryOrient.e[0][col] = (float)(c * a + s * b);
                entryOrient.e[2][col] = (float)(c * b - a * s);
            }
        }
        {
            double const r = (double)angles.z * DEGREES_TO_RADIANS_FLOAT;
            double const c = X87CosF(r);
            double const s = X87Sin(r);
            for (int col = 0; col < 3; ++col)
            {
                double const a = entryOrient.e[0][col];
                double const b = entryOrient.e[1][col];
                entryOrient.e[0][col] = (float)(c * a - s * b);
                entryOrient.e[1][col] = (float)(a * s + c * b);
            }
        }

        if (!reader.IsValueEmpty(7))
        {
            char const* flag = reader.GetValueString(7);
            if (std::strcmp(flag, "mine") == 0)
                entry.Mine = true;
            else if (std::strcmp(flag, "instant_kill") == 0)
                entry.InstantKill = true;
        }
    }

    void LoadCubeSection(INIReader& reader, int archCubeSize, AxisRotations& rotations,
                         std::list<AsteroidCubeArchEntry>& archList)
    {
        while (reader.ReadValue())
        {
            // The file has degrees.
            if (reader.IsValue("xaxis_rotation"))
            {
                for (unsigned index = 0; index < 4; ++index)
                    rotations.Angles[0][index] =
                        (float)(reader.ValueNum(index) * DEGREES_TO_RADIANS_FLOAT);
            }
            else if (reader.IsValue("yaxis_rotation"))
            {
                for (unsigned index = 0; index < 4; ++index)
                    rotations.Angles[1][index] =
                        (float)(reader.ValueNum(index) * DEGREES_TO_RADIANS_FLOAT);
            }
            else if (reader.IsValue("zaxis_rotation"))
            {
                for (unsigned index = 0; index < 4; ++index)
                    rotations.Angles[2][index] =
                        (float)(reader.ValueNum(index) * DEGREES_TO_RADIANS_FLOAT);
            }
            else if (reader.IsValue("asteroid"))
            {
                LoadCubeAsteroidEntry(reader, archCubeSize, archList);
            }
        }
    }

    void LoadExclusionZonesSection(INIReader& reader, Universe::IZone* fieldZone,
                                   Exclusion::CAsteroidExclusionZoneMgr*& exclusionMgr)
    {
        if (exclusionMgr == nullptr)
            exclusionMgr = new Exclusion::CAsteroidExclusionZoneMgr();

        // The zone of the last exclusion line, null if it does not exist.
        Exclusion::AsteroidExclusionZone* zone = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("exclusion"))
            {
                char const* name = reader.GetValueString(0);
                Universe::IZone const* found = Universe::GetZone(name);
                if (found == nullptr)
                {
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: AsteroidField linked to missing Exclusion Zone (%s) in file named (%s)",
                          __FILE__, __LINE__, name, reader.GetFileName());
                    zone = nullptr;
                }
                else
                {
                    exclusionMgr->push_back(found, fieldZone);
                    zone = exclusionMgr->back();
                }
            }
            else if (reader.IsValue("exclude_billboards"))
            {
                if (zone == nullptr)
                {
                    LogExclusionKeyWithoutZone(reader);
                    continue;
                }
                int const count = (int)reader.ValueNum(0);
                if (count > 0)
                    zone->ExcludeBillboards = 1;
            }
            else if (reader.IsValue("billboard_count"))
            {
                if (zone == nullptr)
                {
                    LogExclusionKeyWithoutZone(reader);
                    continue;
                }
                int const count = (int)reader.ValueNum(0);
                if (count > 0)
                    zone->BillboardCount = (float)count;
            }
            else if (reader.IsValue("exclude_dynamic_asteroids"))
            {
                if (zone == nullptr)
                {
                    LogExclusionKeyWithoutZone(reader);
                    continue;
                }
                // Only for spheres and ellipsoids.
                int const count = (int)reader.ValueNum(0);
                if (count > 0)
                {
                    unsigned const shape = zone->ZonePtr->GetShape();
                    if (shape == Universe::ZONE_SHAPE_SPHERE || shape == Universe::ZONE_SHAPE_ELLIPSOID)
                        zone->ExcludeDynamicAsteroids = 1;
                }
            }
            else if (reader.IsValue("empty_cube_frequency"))
            {
                if (zone == nullptr)
                {
                    LogExclusionKeyWithoutZone(reader);
                    continue;
                }
                double const freq = reader.ValueNum(0);
                if (freq >= 0.0)
                    zone->EmptyCubeFrequency = (float)freq;
            }
        }
    }

    void LoadLootableZoneSection(INIReader& reader, Universe::IZone* fieldZone,
                                 std::list<Universe::IZone*>& lootZones)
    {
        // From malloc: the zone frees it with free().
        LootableZoneEntry* const entry = static_cast<LootableZoneEntry*>(std::malloc(sizeof(LootableZoneEntry)));
        if (entry == nullptr)
            return;
        entry->AsteroidLootContainerID.ID = 0;
        entry->DynamicLootContainerID.ID = 0;
        entry->AsteroidLootCommodityID.ID = 0;
        entry->DynamicLootCommodityID.ID = 0;
        entry->AsteroidLootCountMin = 1;
        entry->AsteroidLootCountMax = 1;
        entry->DynamicLootCountMin = 1;
        entry->DynamicLootCountMax = 1;
        entry->AsteroidLootDifficulty = 100;
        entry->DynamicLootDifficulty = 1;

        bool hasDynamicLoot = false;
        Universe::IZone* namedZone = nullptr;

        while (reader.ReadValue())
        {
            if (reader.IsValue("dynamic_loot_container"))
            {
                entry->DynamicLootContainerID.ID = CreateID(reader.GetValueString(0));
                hasDynamicLoot = true;
            }
            else if (reader.IsValue("dynamic_loot_commodity"))
            {
                entry->DynamicLootCommodityID.ID = CreateID(reader.GetValueString(0));
                hasDynamicLoot = true;
            }
            else if (reader.IsValue("zone"))
            {
                namedZone = Universe::GetNonConstZone(reader.GetValueString(0));
            }
            else if (reader.IsValue("dynamic_loot_count"))
            {
                int minimum = (int)reader.ValueNum(0);
                int maximum = (int)reader.ValueNum(1);
                if (minimum < 1)
                    minimum = 1;
                if (maximum < 1)
                    maximum = 1;
                if (maximum < minimum)
                    minimum = maximum;
                entry->DynamicLootCountMin = minimum;
                entry->DynamicLootCountMax = maximum;
            }
            else if (reader.IsValue("dynamic_loot_difficulty"))
            {
                int difficulty = (int)reader.ValueNum(0);
                if (difficulty < MIN_LOOT_DIFFICULTY)
                    difficulty = MIN_LOOT_DIFFICULTY;
                else if (difficulty > MAX_LOOT_DIFFICULTY)
                    difficulty = MAX_LOOT_DIFFICULTY;
                entry->DynamicLootDifficulty = difficulty;
            }
            // The asteroid_loot keys are not read (see LootableZoneEntry).
        }

        if (!hasDynamicLoot)
        {
            std::free(entry);
            return;
        }

        if (namedZone != nullptr)
        {
            namedZone->SetLootableInfo(entry);
            lootZones.push_back(namedZone);
        }
        else if (fieldZone != nullptr)
        {
            // The field's own zone is not in lootZones.
            fieldZone->SetLootableInfo(entry);
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: loot zone information attached to asteroid field (%s) that has no zone",
                  __FILE__, __LINE__,
                  reader.GetFileName());
            std::free(entry);
        }
    }
} // namespace

// Retail: 0x062a4660
AsteroidField::AsteroidField()
    : m_RefCount(0)
    , m_Zone(nullptr)
    , m_Changes(nullptr)
    , m_ExclusionMgr(nullptr)
    , m_SystemID(0)
    , m_CubeSize(250)
    , m_FillDist(1000)
    , m_EmptyFreq(0.0f)
{
    for (int axis = 0; axis < 3; ++axis)
    {
        m_Rotations.Angles[axis][0] = 0.0f;
        m_Rotations.Angles[axis][1] = CUBE_TURN_90_DEGREES;
        m_Rotations.Angles[axis][2] = PI_FLOAT;
        m_Rotations.Angles[axis][3] = CUBE_TURN_270_DEGREES;
    }
}

// Retail: 0x062a47a0
AsteroidField::~AsteroidField()
{
    m_Cubes.clear();
    m_LootZones.clear();
    FlushChanges();
    delete m_ExclusionMgr;
}

// Loot data goes to the named zone, else to the zone of the field.
// Retail: 0x062a4940
void AsteroidField::Load(INIReader& reader, int cubeSizeParm)
{
    m_CubeSize = cubeSizeParm;
    ArchCubeSize = cubeSizeParm;

    if (!reader.ReadHeader())
        return;

    do
    {
        if (reader.IsHeader("Cube"))
            LoadCubeSection(reader, ArchCubeSize, m_Rotations, ArchList);
        else if (reader.IsHeader("Exclusion Zones"))
            LoadExclusionZonesSection(reader, m_Zone, m_ExclusionMgr);
        else if (reader.IsHeader("LootableZone"))
            LoadLootableZoneSection(reader, m_Zone, m_LootZones);
    } while (reader.ReadHeader());
}

// Helpers local to this file.
namespace
{
    // See NudgeTruncate in AsteroidSystem.cpp. A double, because PopulateAsteroids passes one
    // coordinate unrounded.
    inline int TruncWithEpsilon(double v)
    {
        double const nudged = (v > 0.0) ? v + (double)0.1f : v - (double)0.1f;
        return (int)(long long)nudged;
    }
} // namespace

// The id of the cube around pos.
// Retail: 0x062a3270
unsigned long AsteroidField::CreateCubeID(Vector const& pos)
{
    // The nudge of 0.1 is for positions exactly on a boundary. It does not round to the nearest
    // cube.
    int const halfSize = (int)(long long)(((double)m_CubeSize + 1.0) * 0.5);

    Vector snapped;
    snapped.x = (float)ClosestCubeCoord(TruncWithEpsilon(pos.x), m_CubeSize, halfSize);
    snapped.y = (float)ClosestCubeCoord(TruncWithEpsilon(pos.y), m_CubeSize, halfSize);
    snapped.z = (float)ClosestCubeCoord(TruncWithEpsilon(pos.z), m_CubeSize, halfSize);
    return ComputeCubeID(snapped);
}

// Retail: 0x062a5ee0
Vector AsteroidField::ClosestCubePos(Vector const& pos)
{
    int const halfSize = (int)(long long)(((double)m_CubeSize + 1.0) * 0.5);

    Vector snapped;
    snapped.x = (float)ClosestCubeCoord(TruncWithEpsilon(pos.x), m_CubeSize, halfSize);
    snapped.y = (float)ClosestCubeCoord(TruncWithEpsilon(pos.y), m_CubeSize, halfSize);
    snapped.z = (float)ClosestCubeCoord(TruncWithEpsilon(pos.z), m_CubeSize, halfSize);
    return snapped;
}

// A cube is far when no observer was near it for CUBE_FAR_SECONDS.
// Retail: 0x062a52a0
void AsteroidField::Update(float dt)
{
    for (auto& [cubeID, cube] : m_Cubes)
    {
        if (cube.State == CUBE_STATE_UNKNOWN)
        {
            cube.StateTimer += dt;
            cube.State = (cube.StateTimer > CUBE_FAR_SECONDS) ? CUBE_STATE_FAR : CUBE_STATE_NEAR;
        }
    }
}

// Retail: 0x062a53a0
float AsteroidField::GetImmersion(Vector const& pos)
{
    if (m_Zone == nullptr)
        return 1.0f;
    return m_Zone->GetImmersion(pos);
}

// First with the sphere around the zone, then with its radius in the direction of pos.
// Retail: 0x062a53c0
bool AsteroidField::NearField(Vector const& pos)
{
    if (m_Zone == nullptr)
        return true;

    float const margin =
        (float)((double)(m_CubeSize + m_FillDist) * (double)s_NearFieldMarginScale);

    Vector const& center = m_Zone->GetPos();
    Vector delta;
    delta.x = pos.x - center.x;
    delta.y = pos.y - center.y;
    delta.z = pos.z - center.z;

    // Client and server must create the same cubes, so this rounding stays.
    double const reach = (double)m_Zone->GetRadius() + (double)margin;
    double const distSqWide = (double)delta.x * delta.x + (double)delta.z * delta.z +
                              (double)delta.y * delta.y;
    float const distSq = (float)distSqWide;
    if (distSqWide > reach * reach)
        return false;

    double const distWide = std::sqrt((double)distSq);
    float const dist = (float)distWide;
    double excess;
    if (distWide > (double)MIN_DIRECTION_LENGTH)
    {
        double const invDist = 1.0 / (double)dist;
        Vector dir;
        dir.x = (float)(delta.x * invDist);
        dir.y = (float)(delta.y * invDist);
        dir.z = (float)(delta.z * invDist);
        excess = (double)dist - (double)m_Zone->GetRadiusAlong(dir);
    }
    else
    {
        excess = 0.0;
    }

    return excess <= (double)margin;
}

// 1 at the surface of the zone, more inside, 0 at dist metres outside.
// Retail: 0x062a54e0
float AsteroidField::NearFieldFraction(Vector const& pos, float dist)
{
    if (m_Zone == nullptr)
        return 1.0f;

    if (!(dist > 0.0f))
        dist = (float)((double)(m_FillDist + m_CubeSize) * (double)NEAR_FIELD_DEFAULT_DISTANCE_SCALE);

    Vector const& center = m_Zone->GetPos();
    Vector delta;
    delta.x = pos.x - center.x;
    delta.y = pos.y - center.y;
    delta.z = pos.z - center.z;

    double const reach = (double)m_Zone->GetRadius() + (double)dist;
    double const distSqWide = (double)delta.x * delta.x + (double)delta.z * delta.z +
                              (double)delta.y * delta.y;
    float const distSq = (float)distSqWide;
    if (distSqWide > reach * reach)
        return 0.0f;

    double const lenWide = std::sqrt((double)distSq);
    float const len = (float)lenWide;
    double const invLen = 1.0 / lenWide;
    Vector dir;
    dir.x = (float)(delta.x * invLen);
    dir.y = (float)(delta.y * invLen);
    dir.z = (float)(delta.z * invLen);
    double const excess = (double)len - (double)m_Zone->GetRadiusAlong(dir);

    if (!(excess <= (double)dist))
        return 0.0f;
    return (float)(1.0 - excess / (double)dist);
}

// Deletes the far cubes and the list of changes.
// Retail: 0x062a5600
void AsteroidField::FlushChanges()
{
    for (std::map<unsigned long, AsteroidCube>::iterator it = m_Cubes.begin(); it != m_Cubes.end();)
    {
        if (it->second.State == CUBE_STATE_FAR)
        {
            it = m_Cubes.erase(it);
        }
        else
        {
            it->second.State = CUBE_STATE_UNKNOWN;
            ++it;
        }
    }
    delete m_Changes;
    m_Changes = nullptr;
}

// The field owns the list until FlushChanges.
// Retail: 0x062a5300
AsteroidMarker* AsteroidField::GetChanges()
{
    if (m_Changes != nullptr)
        return m_Changes;

    AsteroidMarker* tail = nullptr;
    for (auto& [cubeID, cube] : m_Cubes)
    {
        AsteroidMarker* cubeChanges = cube.GetChanges();
        if (cubeChanges == nullptr)
            continue;
        if (m_Changes == nullptr)
        {
            m_Changes = cubeChanges;
            tail = cubeChanges;
        }
        else
        {
            while (tail->Next != nullptr)
                tail = tail->Next;
            tail->Next = cubeChanges;
        }
    }
    return m_Changes;
}

// Retail: 0x062a6100
AsteroidCube* AsteroidField::FindCube(unsigned long cubeIDValue)
{
    std::map<unsigned long, AsteroidCube>::iterator it = m_Cubes.find(cubeIDValue);
    if (it == m_Cubes.end())
        return nullptr;
    return &it->second;
}

// Keeps or creates the cube at candidate if it is near enough.
// Retail: 0x062a5ab0
void AsteroidField::PopulateAsteroidsInternal(Vector const& pos, Vector const& candidate, float distSqThreshold)
{
    // The empty_cube_frequency of an exclusion zone replaces the one of the field.
    float freqOverride = m_EmptyFreq;
    bool notExcluded = true;
    if (m_ExclusionMgr != nullptr)
    {
        float zoneEmptyFrequency = NO_ZONE_EMPTY_FREQUENCY;
        notExcluded = !m_ExclusionMgr->IsExcluded(candidate, Exclusion::EOT_CMN_ASTEROID, &zoneEmptyFrequency);
        if (notExcluded && zoneEmptyFrequency >= 0.0f)
            freqOverride = zoneEmptyFrequency;
    }

    unsigned long const cubeIDValue = ComputeCubeID(candidate);
    if (cubeIDValue == NO_CUBE_ID)
        return;
    if (!notExcluded)
        return;

    AsteroidCube* existing = FindCube(cubeIDValue);
    if (existing != nullptr)
    {
        if (existing->State == CUBE_STATE_ACTIVE || existing->State == CUBE_STATE_NEAR)
            return;

        // Client and server must create the same cubes, so this rounding stays.
        Vector delta;
        delta.x = pos.x - candidate.x;
        delta.y = pos.y - candidate.y;
        delta.z = pos.z - candidate.z;
        double distSq = (double)delta.z * delta.z + (double)delta.y * delta.y;
        distSq += (double)delta.x * delta.x;
        if (distSq < (double)distSqThreshold)
        {
            existing->State = CUBE_STATE_NEAR;
            existing->StateTimer = 0.0f;
        }
        return;
    }

    Vector delta;
    delta.x = pos.x - candidate.x;
    delta.y = pos.y - candidate.y;
    delta.z = pos.z - candidate.z;
    double distSq = (double)delta.z * delta.z + (double)delta.y * delta.y;
    distSq += (double)delta.x * delta.x;
    if (!(distSq < (double)distSqThreshold))
        return;

    // m_Zone is set: PopulateAsteroids tests it.
    if (m_Zone->GetImmersion(candidate) == 0.0f)
        return;

    AsteroidCube& newCube = m_Cubes.emplace(std::piecewise_construct,
        std::forward_as_tuple(cubeIDValue), std::forward_as_tuple(this)).first->second;
    newCube.State = CUBE_STATE_ACTIVE;
    newCube.Size = m_CubeSize;
    newCube.SystemID = m_SystemID;
    newCube.Init(candidate, cubeIDValue, this, m_Rotations, freqOverride);
}

// The eight cubes around pos and one more ahead.
// Retail: 0x062a5710
void AsteroidField::PopulateAsteroids(Vector const& pos, Vector const& dir)
{
    // dir is where the observer looks. A field whose zone does not exist has no cubes.
    if (m_Zone == nullptr)
        return;

    Vector const grid = ClosestCubePos(pos);
    double const scaledSize = (double)m_CubeSize * GRID_CUBE_REACH;
    float const distSqThresholdGrid = (float)(scaledSize * scaledSize);

    int const offsetX = (pos.x > grid.x) ? m_CubeSize : -m_CubeSize;
    int const offsetY = (pos.y > grid.y) ? m_CubeSize : -m_CubeSize;
    int const offsetZ = (pos.z > grid.z) ? m_CubeSize : -m_CubeSize;

    for (int cz = 0; cz < 2; ++cz)
    {
        for (int cy = 0; cy < 2; ++cy)
        {
            for (int cx = 0; cx < 2; ++cx)
            {
                Vector candidate;
                candidate.x = (cx != 0) ? (float)((double)offsetX + grid.x) : grid.x;
                candidate.y = (cy != 0) ? (float)((double)offsetY + grid.y) : grid.y;
                candidate.z = (cz != 0) ? (float)((double)offsetZ + grid.z) : grid.z;
                PopulateAsteroidsInternal(pos, candidate, distSqThresholdGrid);
            }
        }
    }

    // The rounding differs per axis; client and server must create the same cube.
    double const c = (double)m_CubeSize;
    float const aheadX = (float)(c * dir.x * AHEAD_CUBE_DISTANCE + pos.x);
    float const scaledY = (float)(c * dir.y);
    double const aheadYWide = (double)scaledY * AHEAD_CUBE_DISTANCE + pos.y;
    float const scaledZ = (float)(c * dir.z);
    float const scaledZ125 = (float)((double)scaledZ * AHEAD_CUBE_DISTANCE);
    float const aheadZ = (float)((double)scaledZ125 + pos.z);

    int const snapX = TruncWithEpsilon(aheadX);
    int const snapY = TruncWithEpsilon(aheadYWide);
    int const snapZ = TruncWithEpsilon(aheadZ);
    int const halfSize = (int)(long long)((c + 1.0) * 0.5);
    Vector candidate;
    candidate.x = (float)ClosestCubeCoord(snapX, m_CubeSize, halfSize);
    candidate.y = (float)ClosestCubeCoord(snapY, m_CubeSize, halfSize);
    candidate.z = (float)ClosestCubeCoord(snapZ, m_CubeSize, halfSize);

    PopulateAsteroidsInternal(pos, candidate, AHEAD_CUBE_RANGE_SQUARED);
}

// Retail: 0x062a33b0
int AsteroidField::GetCubeSize()
{
    return m_CubeSize;
}

// Retail: 0x062a33e0
void AsteroidField::SetSystem(unsigned systemIDValue)
{
    m_SystemID = systemIDValue;
}

// Retail: 0x0629d990
AxisRotations& AsteroidField::GetAxisRotations()
{
    return m_Rotations;
}

// Retail: 0x063275a0
Exclusion::CAsteroidExclusionZoneMgr* AsteroidField::GetExclusionMgr()
{
    return m_ExclusionMgr;
}

// The first loot zone around pos, else the zone of the field.
// Retail: 0x062a5e80
Universe::IZone const* AsteroidField::GetLootableZone(Vector const& pos) const
{
    for (Universe::IZone* zone : m_LootZones)
    {
        if (zone->GetImmersion(pos) != 0.0f)
            return zone;
    }

    if (m_Zone != nullptr && m_Zone->GetLootableInfo() != nullptr)
        return m_Zone;
    return nullptr;
}

// Retail: 0x062a33a0
void AsteroidField::SetCubeSize(int size)
{
    m_CubeSize = size;
    ArchCubeSize = size;
}

// Retail: 0x062a33c0
void AsteroidField::SetFillDist(int dist)
{
    m_FillDist = dist;
}

// Retail: 0x062a33d0
void AsteroidField::SetEmptyFreq(float freq)
{
    m_EmptyFreq = freq;
}

// Retail: 0x0633bae0
void AsteroidField::SetZone(Universe::IZone const* zone)
{
    m_Zone = const_cast<Universe::IZone*>(zone);
}

// Retail: 0x062a5e40
int AsteroidField::AddRef()
{
    return ++m_RefCount;
}

// Retail: 0x062a5e50
int AsteroidField::Release()
{
    int newCount = --m_RefCount;
    if (newCount == 0)
        delete this;
    return newCount;
}

}
