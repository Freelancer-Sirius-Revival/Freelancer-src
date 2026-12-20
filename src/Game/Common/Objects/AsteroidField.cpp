// AsteroidField: one asteroid field, read from its INI section and updated each frame.
//
// Load parses the field; PopulateAsteroids creates its cubes around the observers and
// FlushChanges frees the far ones. Declared in AsteroidSystem.h (namespace CmnAsteroid).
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
#include "Math/X87Trig.h"        // x87 sine and cosine for Load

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
    // The default turns of a cube about each axis, 0, 90, 180 and 270 degrees. The 90 degree
    // turn is one float step below HALF_PI_FLOAT.
    constexpr float CUBE_TURN_90_DEGREES = 1.5707963f;
    constexpr float CUBE_TURN_270_DEGREES = PI_FLOAT + HALF_PI_FLOAT;

    // The bounds of a lootable zone's dynamic_loot_difficulty.
    constexpr int MIN_LOOT_DIFFICULTY = 1;
    constexpr int MAX_LOOT_DIFFICULTY = 100;

    // A cube no observer visits turns far (and is removed) after this many seconds.
    constexpr float CUBE_FAR_SECONDS = 3.0f;

    // NearFieldFraction's distance when it is given none: (fill distance + cube size) times
    // this.
    constexpr float NEAR_FIELD_DEFAULT_DISTANCE_SCALE = 1.2f;

    // Below this distance from the zone centre NearField takes no direction.
    constexpr float MIN_DIRECTION_LENGTH = 0.0001f;

    // PopulateAsteroids fills a neighbouring grid cube closer than this many cube sizes, and
    // the cube this many cube sizes ahead along the observer's heading when it is closer than
    // AHEAD_CUBE_RANGE_SQUARED.
    constexpr double GRID_CUBE_REACH = 0.99;
    constexpr double AHEAD_CUBE_DISTANCE = 1.25;
    constexpr float AHEAD_CUBE_RANGE_SQUARED = 1000.0f * 1000.0f;

    // The exclusion zone's empty cube frequency before IsExcluded reports one; a negative value
    // keeps the field's own.
    constexpr float NO_ZONE_EMPTY_FREQUENCY = -1.0f;
} // namespace

// Variables local to this file.
namespace
{
    // Flags that start true and are never written; they gate PopulateAsteroids' grid and
    // look-ahead candidates. s_AsteroidObserverScan is in AsteroidSystem.cpp.
    bool s_AsteroidGridSearch = true;
    bool s_AsteroidAheadSearch = true;

    // NearField widens the zone's radius by (cube size + fill distance) times this.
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

    // Logs a key of [Exclusion Zones] that has no zone to apply to: no exclusion line came
    // before it in the section, or the zone of that line does not exist.
    void LogExclusionKeyWithoutZone(INIReader& reader)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: %s: [Exclusion Zones] %s follows no existing exclusion zone; "
              "the line is ignored\n",
              __FILE__, __LINE__, reader.GetFileName(), reader.GetNamePtr());
    }
} // namespace

// ============================================================================
// AsteroidField implementation
// ============================================================================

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
    // m_SystemID starts at zero (CreateField sets it).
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
    // In this order; then the member destructors.
    m_Cubes.clear();
    m_LootZones.clear();
    FlushChanges();
    delete m_ExclusionMgr;
}

// Load the cube layout and exclusions. Loot data passes to the named zone or the field zone.
// Retail: 0x062a4940
void AsteroidField::Load(INIReader& reader, int cubeSizeParm)
{
    // The second parameter is the cube size (same stores as SetCubeSize).
    m_CubeSize = cubeSizeParm;
    ArchCubeSize = cubeSizeParm;

    if (!reader.ReadHeader())
        return;

    do
    {
        if (reader.IsHeader("Cube"))
        {
            while (reader.ReadValue())
            {
                // The unrounded value times DEGREES_TO_RADIANS_FLOAT, one rounding to float.
                if (reader.IsValue("xaxis_rotation"))
                {
                    for (unsigned index = 0; index < 4; ++index)
                        m_Rotations.Angles[0][index] =
                            (float)(reader.ValueNum(index) * DEGREES_TO_RADIANS_FLOAT);
                }
                else if (reader.IsValue("yaxis_rotation"))
                {
                    for (unsigned index = 0; index < 4; ++index)
                        m_Rotations.Angles[1][index] =
                            (float)(reader.ValueNum(index) * DEGREES_TO_RADIANS_FLOAT);
                }
                else if (reader.IsValue("zaxis_rotation"))
                {
                    for (unsigned index = 0; index < 4; ++index)
                        m_Rotations.Angles[2][index] =
                            (float)(reader.ValueNum(index) * DEGREES_TO_RADIANS_FLOAT);
                }
                else if (reader.IsValue("asteroid"))
                {
                    // A line whose asteroid archetype does not exist is left out.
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
                        continue;
                    }
                    arch->Load();
                    if (arch->Companion != nullptr)
                        Archetype::CliObjLoad(arch->Companion, 0);

                    // See the entry's comment in AsteroidSystem.h for the release that
                    // balances arch->Load().
                    ArchList.push_back(AsteroidCubeArchEntry());
                    AsteroidCubeArchEntry& entry = ArchList.back();
                    entry.Arch = arch;

                    // Values 1 and 2 are rounded to float, value 3 stays unrounded until
                    // after its clamp to [-1, 1] (unordered keeps the value). Times
                    // ArchCubeSize * 0.5 in double, one rounding.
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
                    double const halfCube = (double)ArchCubeSize * 0.5;
                    entry.Extent.x = (float)(halfCube * extentX);
                    entry.Extent.y = (float)(halfCube * extentY);
                    entry.Extent.z = (float)(halfCube * (float)extentZ);

                    // They are read in the order 5, 4, 6.
                    float angleX = 0.0f;
                    float angleY = 0.0f;
                    float angleZ = 0.0f;
                    if (reader.IsValueEmpty(4) || reader.IsValueEmpty(5) ||
                        reader.IsValueEmpty(6))
                    {
                        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                              __FILE__, __LINE__,
                              "invalid rotation specified for an asteroid");
                    }
                    else
                    {
                        angleY = reader.GetValueFloat(5);
                        angleX = reader.GetValueFloat(4);
                        angleZ = reader.GetValueFloat(6);
                    }

                    // Identity, then three row rotations. cos is rounded to float, sin
                    // and r stay unrounded.
                    Matrix& entryOrient = entry.Orient;
                    for (int row = 0; row < 3; ++row)
                        for (int col = 0; col < 3; ++col)
                            entryOrient.e[row][col] = (row == col) ? 1.0f : 0.0f;
                    {
                        // Rows 1 and 2 by angleX.
                        double const r = (double)angleX * DEGREES_TO_RADIANS_FLOAT;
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
                        // Rows 0 and 2 by angleY.
                        double const r = (double)angleY * DEGREES_TO_RADIANS_FLOAT;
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
                        // Rows 0 and 1 by angleZ.
                        double const r = (double)angleZ * DEGREES_TO_RADIANS_FLOAT;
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

                    entry.Mine = false;
                    entry.InstantKill = false;
                    if (!reader.IsValueEmpty(7))
                    {
                        char const* flag = reader.GetValueString(7);
                        if (std::strcmp(flag, "mine") == 0)
                            entry.Mine = true;
                        else if (std::strcmp(flag, "instant_kill") == 0)
                            entry.InstantKill = true;
                    }
                }
            }
        }
        else if (reader.IsHeader("Exclusion Zones"))
        {
            if (m_ExclusionMgr == nullptr)
                m_ExclusionMgr = new Exclusion::CAsteroidExclusionZoneMgr();

            // The zone the keys after an exclusion line apply to: the one that line added, or
            // null while no line of this section has added one.
            Exclusion::AsteroidExclusionZone* zone = nullptr;
            while (reader.ReadValue())
            {
                if (reader.IsValue("exclusion"))
                {
                    // The const GetZone is used here (GetNonConstZone serves the
                    // LootableZone "zone" key below).
                    char const* name = reader.GetValueString(0);
                    Universe::IZone const* found = Universe::GetZone(m_SystemID, name);
                    if (found == nullptr)
                    {
                        g_Fdump(FDUMP_ERROR,
                              "%s(%d) : *** ERROR: AsteroidField linked to missing Exclusion Zone (%s) in file named (%s)",
                              __FILE__, __LINE__, name, reader.GetFileName());
                        zone = nullptr;
                    }
                    else
                    {
                        m_ExclusionMgr->push_back(found, m_Zone);
                        zone = m_ExclusionMgr->back();
                    }
                }
                else if (reader.IsValue("exclude_billboards"))
                {
                    if (zone == nullptr)
                    {
                        LogExclusionKeyWithoutZone(reader);
                        continue;
                    }
                    // Truncation of the unrounded value.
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
                    // Only for sphere or ellipsoid zones.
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
                    // The unrounded value is tested; below 0 or unordered is skipped.
                    double const freq = reader.ValueNum(0);
                    if (freq >= 0.0)
                        zone->EmptyCubeFrequency = (float)freq;
                }
            }
        }
        else if (reader.IsHeader("LootableZone"))
        {
            // The entry is allocated before the value loop and handed to the zone below, whose
            // SetLootableInfo frees the previous one with free(), hence malloc. An entry no zone
            // takes is freed here.
            LootableZoneEntry* const entry = static_cast<LootableZoneEntry*>(std::malloc(sizeof(LootableZoneEntry)));
            // With the address space exhausted the section is left out.
            if (entry == nullptr)
                continue;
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

            if (reader.ReadValue())
            {
                do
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
                        // A later "zone" line overwrites it, null included.
                        namedZone = Universe::GetNonConstZone(m_SystemID, reader.GetValueString(0));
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
                    // "asteroid_loot_container" / "_commodity" / "_count" / "_difficulty" are not
                    // stored here (see LootableZoneEntry).
                } while (reader.ReadValue());

                if (!hasDynamicLoot)
                {
                    std::free(entry);
                    continue;
                }

                if (namedZone != nullptr)
                {
                    namedZone->SetLootableInfo(entry);
                    m_LootZones.push_back(namedZone);
                }
                else if (m_Zone != nullptr)
                {
                    // The field's own zone takes it; not added to m_LootZones.
                    m_Zone->SetLootableInfo(entry);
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
            else
            {
                // A section with no values has no loot to install.
                std::free(entry);
            }
        }
    } while (reader.ReadHeader());
}

// Helpers local to this file.
namespace
{
    // The nudge-then-truncate step (see NudgeTruncate in AsteroidSystem.cpp). Takes double
    // because PopulateAsteroids nudges one coordinate that is still unrounded on the x87 stack.
    inline int TruncWithEpsilon(double v)
    {
        double const nudged = (v > 0.0) ? v + (double)0.1f : v - (double)0.1f;
        return (int)(long long)nudged;
    }
} // namespace

// Snap the position to the cube centre before packing the ID.
// Retail: 0x062a3270
unsigned long AsteroidField::CreateCubeID(Vector const& pos)
{
    // The +/-0.1 nudge guards exact grid boundaries; it is not a round-to-nearest.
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
    // CreateCubeID's snap without the hash.
    int const halfSize = (int)(long long)(((double)m_CubeSize + 1.0) * 0.5);

    Vector snapped;
    snapped.x = (float)ClosestCubeCoord(TruncWithEpsilon(pos.x), m_CubeSize, halfSize);
    snapped.y = (float)ClosestCubeCoord(TruncWithEpsilon(pos.y), m_CubeSize, halfSize);
    snapped.z = (float)ClosestCubeCoord(TruncWithEpsilon(pos.z), m_CubeSize, halfSize);
    return snapped;
}

// Mark unvisited cubes for removal once their timer exceeds CUBE_FAR_SECONDS.
// Retail: 0x062a52a0
void AsteroidField::Update(float dt)
{
    // CUBE_STATE_FAR only when StateTimer is strictly above CUBE_FAR_SECONDS; unordered is
    // CUBE_STATE_NEAR.
    for (std::map<unsigned long, AsteroidCube>::iterator it = m_Cubes.begin(); it != m_Cubes.end(); ++it)
    {
        AsteroidCube& cube = it->second;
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

// Test the expanded bounding sphere first, then the zone radius towards the observer.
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

    // distSq (sum order x, z, y) is stored to a float but compared unrounded.
    double const reach = (double)m_Zone->GetRadius() + (double)margin;
    double const distSqWide = (double)delta.x * delta.x + (double)delta.z * delta.z +
                              (double)delta.y * delta.y;
    float const distSq = (float)distSqWide;
    if (distSqWide > reach * reach)
        return false;

    // The root is compared unrounded (unordered gives 0 excess), but dir uses the float dist.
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

    // Unordered is false.
    return excess <= (double)margin;
}

// Fall from one at the boundary to zero at dist outside it. Interior values can exceed one.
// Retail: 0x062a54e0
float AsteroidField::NearFieldFraction(Vector const& pos, float dist)
{
    if (m_Zone == nullptr)
        return 1.0f;

    // Non-positive or unordered dist takes the default.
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

    // Unlike NearField: no small-length test, and the reciprocal is of the unrounded root.
    double const lenWide = std::sqrt((double)distSq);
    float const len = (float)lenWide;
    double const invLen = 1.0 / lenWide;
    Vector dir;
    dir.x = (float)(delta.x * invLen);
    dir.y = (float)(delta.y * invLen);
    dir.z = (float)(delta.z * invLen);
    double const excess = (double)len - (double)m_Zone->GetRadiusAlong(dir);

    // Unordered gives 0.
    if (!(excess <= (double)dist))
        return 0.0f;
    return (float)(1.0 - excess / (double)dist);
}

// Remove distant cubes, reset the survivors and release the cached change list.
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

// The field owns the returned marker chain until FlushChanges.
// Retail: 0x062a5300
AsteroidMarker* AsteroidField::GetChanges()
{
    // Builds and caches the concatenation of every cube's markers in map order.
    if (m_Changes != nullptr)
        return m_Changes;

    AsteroidMarker* tail = nullptr;
    for (std::map<unsigned long, AsteroidCube>::iterator it = m_Cubes.begin(); it != m_Cubes.end(); ++it)
    {
        AsteroidMarker* cubeChanges = it->second.GetChanges();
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

// Refresh a nearby cube or create one if the field covers its centre.
// Retail: 0x062a5ab0
void AsteroidField::PopulateAsteroidsInternal(Vector const& pos, Vector const& candidate, float distSqThreshold)
{
    // An exclusion zone's "empty_cube_frequency" (returned through IsExcluded's out value)
    // overrides m_EmptyFreq when it is >= 0 (NaN does not). An existing cube that is neither
    // CUBE_STATE_ACTIVE nor CUBE_STATE_NEAR is marked CUBE_STATE_NEAR when within the
    // threshold; a new cube is created when within the threshold and the zone immersion is
    // nonzero.
    float freqOverride = m_EmptyFreq;
    bool notExcluded = true;
    if (m_ExclusionMgr != nullptr)
    {
        float zoneEmptyFrequency = NO_ZONE_EMPTY_FREQUENCY;
        notExcluded = !m_ExclusionMgr->IsExcluded(candidate, Exclusion::EOT_CMN_ASTEROID, &zoneEmptyFrequency);
        if (notExcluded && zoneEmptyFrequency >= 0.0f)
            freqOverride = zoneEmptyFrequency;
    }

    // The cube id is computed before either bail-out is tested.
    unsigned long const cubeIDValue = ComputeCubeID(candidate);
    if (cubeIDValue == 0)
        return;
    if (!notExcluded)
        return;

    AsteroidCube* existing = FindCube(cubeIDValue);
    if (existing != nullptr)
    {
        if (existing->State == CUBE_STATE_ACTIVE || existing->State == CUBE_STATE_NEAR)
            return;

        // Each component is rounded to float; the sum (z, y, x order) is not rounded.
        Vector delta;
        delta.x = pos.x - candidate.x;
        delta.y = pos.y - candidate.y;
        delta.z = pos.z - candidate.z;
        double distSq = (double)delta.z * delta.z + (double)delta.y * delta.y;
        distSq += (double)delta.x * delta.x;
        // Strictly below; NaN leaves the cube alone.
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

    // m_Zone is set: PopulateAsteroids returns for a field with no zone. Only an exact 0.0f
    // bails; NaN builds the cube.
    if (m_Zone->GetImmersion(candidate) == 0.0f)
        return;

    AsteroidCube& newCube = m_Cubes.emplace(std::piecewise_construct,
        std::forward_as_tuple(cubeIDValue), std::forward_as_tuple(this)).first->second;
    newCube.State = CUBE_STATE_ACTIVE;
    newCube.Size = m_CubeSize;
    newCube.SystemID = m_SystemID;
    newCube.Init(candidate, cubeIDValue, this, m_Rotations, freqOverride);
}

// Check the eight surrounding cube centres first and one more along the viewing direction.
// Retail: 0x062a5710
void AsteroidField::PopulateAsteroids(Vector const& pos, Vector const& dir)
{
    // pos and dir are an observer's position and negated forward axis. Populates the 2x2x2
    // grid cubes around pos, then one cube ahead along dir. A field whose zone does not exist
    // (its creator logs the zone name) has no cubes.
    if (m_Zone == nullptr)
        return;

    Vector const grid = ClosestCubePos(pos);
    double const scaledSize = (double)m_CubeSize * GRID_CUBE_REACH;
    float const distSqThresholdGrid = (float)(scaledSize * scaledSize);

    if (s_AsteroidGridSearch)
    {
        // Unordered gives -m_CubeSize.
        int const offsetX = (pos.x > grid.x) ? m_CubeSize : -m_CubeSize;
        int const offsetY = (pos.y > grid.y) ? m_CubeSize : -m_CubeSize;
        int const offsetZ = (pos.z > grid.z) ? m_CubeSize : -m_CubeSize;

        // z outer, y middle, x inner.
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
    }

    if (s_AsteroidAheadSearch)
    {
        // x87 rounding differs per axis: x rounds once, y keeps the final sum unrounded, z
        // rounds every step.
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

// Prefer the first matching loot zone, falling back to loot on the field itself.
// Retail: 0x062a5e80
Universe::IZone const* AsteroidField::GetLootableZone(Vector const& pos) const
{
    // The first m_LootZones entry with nonzero immersion at pos.
    for (std::list<Universe::IZone*>::const_iterator it = m_LootZones.begin();
         it != m_LootZones.end(); ++it)
    {
        if ((*it)->GetImmersion(pos) != 0.0f)
            return *it;
    }

    // GetLootableInfo returns the entry SetLootableInfo installed. A field with no zone has
    // no lootable zone of its own.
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

// Drop one reference and delete the field on the final release.
// Retail: 0x062a5e50
int AsteroidField::Release()
{
    int newCount = --m_RefCount;
    if (newCount == 0)
        delete this;
    return newCount;
}

}
