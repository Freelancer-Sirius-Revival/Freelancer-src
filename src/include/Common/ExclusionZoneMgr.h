// The exclusion zones of asteroid fields and nebulas and their managers.
//
// Retail: Common.dll, namespace Exclusion.

#pragma once

#include "Exports.h"
#include "Universe.h"

#include <cstddef>
#include <list>
#include <string>
#include <vector>

// The copy of SetMaxCliasteroidExclusionDistance in CliAsteroid.cpp.
struct CliAsteroidExclusionInline;

namespace Exclusion
{

// What IsExcluded tests.
enum ExcludeObjectType
{
    EOT_CLI_ASTEROID       = 0,
    EOT_CMN_ASTEROID       = 1,
    EOT_BILLBOARD         = 2,
    EOT_DYNAMIC_ASTEROID   = 3,
    EOT_NEBULA             = 4,
};

// An exclusion zone of an asteroid field.
struct COMMON_API AsteroidExclusionZone
{
    Universe::IZone const* ZonePtr;
    // The squared distance from the observer to the surface, 0 inside. Set by UpdateDist.
    float         SurfaceDistSq;
    unsigned char ExcludeBillboards;
    unsigned char ExcludeDynamicAsteroids;
    // empty_cube_frequency. A value from 0 up does not exclude asteroids but changes their number.
    float         EmptyCubeFrequency; // -1: not set
    // billboard_count, after NormalizeBillboardDensity as a part of all billboards.
    float         BillboardCount;     // -1: not set

    AsteroidExclusionZone();
    ~AsteroidExclusionZone();
    void UpdateDist(const Vector& pos);  // retail: update_dist
    bool SetZone(Universe::IZone const* zone, Universe::IZone const* parent);  // retail: set_zone
    Universe::IZone const* GetZone() const;  // retail: get_zone
};

// An exclusion zone of a nebula.
struct COMMON_API NebulaExclusionZone
{
    Universe::IZone const* ZonePtr;
    // The squared distance from the observer to the surface, 0 inside. Set by UpdateDist.
    float         SurfaceDistSq;
    float         FogFar;             // fog_far; -1: not set
    IDString     ZoneShellName;      // the mesh, from zone_shell

    NebulaExclusionZone();
    ~NebulaExclusionZone();
    void UpdateDist(const Vector& pos);  // retail: update_dist
    bool SetZone(Universe::IZone const* zone, Universe::IZone const* parent);  // retail: set_zone
    Universe::IZone const* GetZone() const;  // retail: get_zone
    float GetFogFar() const;  // retail: get_fog_far
    void SetFogFar(float farValue);  // retail: set_fog_far

    IDString GetZoneShellName() const;  // retail: get_zone_shell_name
    void SetZoneShellName(const char* name);  // retail: set_zone_shell_name
};

class CExclusionZoneMgr  // retail: ExclusionZoneMgr
{
public:
    virtual void push_back(Universe::IZone const* zone, Universe::IZone const* parent) = 0;
    virtual bool IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue) = 0;
    virtual void Sort(Vector const* observer) = 0;

protected:
    ~CExclusionZoneMgr() = default;
};

#pragma warning(push)
#pragma warning(disable : 4275)

// retail: AsteroidExclusionZoneMgr
class COMMON_API CAsteroidExclusionZoneMgr : public CExclusionZoneMgr
{
public:
    ~CAsteroidExclusionZoneMgr();
    void push_back(Universe::IZone const* zone, Universe::IZone const* parent) override;
    // retail: is_excluded
    bool IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue) override;
    // Updates the distances to observer and puts the nearest zone first. The tests with a distance
    // limit need this order.
    void Sort(Vector const* observer) override;  // retail: sort

    CAsteroidExclusionZoneMgr();
    CAsteroidExclusionZoneMgr(const CAsteroidExclusionZoneMgr&) = delete;
    CAsteroidExclusionZoneMgr& operator=(const CAsteroidExclusionZoneMgr&) = delete;

    AsteroidExclusionZone* back();
    int  GetMaxBillboardCount() const;  // retail: get_max_billboard_count
    void NormalizeBillboardDensity(int count);  // retail: normalize_billboard_density
    // retail: set_max_cliasteroid_exclusion_distance
    void SetMaxCliasteroidExclusionDistance(float dist);
    // retail: set_max_dynamicasteroid_exclusion_distance
    void SetMaxDynamicasteroidExclusionDistance(float dist);

private:
    // freelancer.exe squares the distance before the rounding to float, the exported function after
    // it. The results differ in the last bit.
    friend struct ::CliAsteroidExclusionInline;

    // retail: is_cliasteroid_excluded
    bool IsCliasteroidExcluded(const Vector& pos, float* outFrequency);
    // retail: is_cmnasteroid_excluded
    bool IsCmnasteroidExcluded(const Vector& pos, float* outFrequency);
    // An exclusion wins over a density. Of several densities the first counts.
    // retail: is_billboard_excluded
    bool IsBillboardExcluded(const Vector& pos, float* outDensity);
    bool IsDynamicAsteroidExcluded(const Vector& pos) const;  // retail: is_dynamic_asteroid_excluded

    std::vector<AsteroidExclusionZone*> m_Zones;    // owned
    // Squared distances.
    float                   m_MaxCliDist;           // 2000 m
    float                   m_MaxDynDist;           // 500 m
};

// retail: NebulaExclusionZoneMgr
class COMMON_API CNebulaExclusionZoneMgr : public CExclusionZoneMgr
{
public:
    ~CNebulaExclusionZoneMgr();
    void push_back(Universe::IZone const* zone, Universe::IZone const* parent) override;
    // retail: is_excluded
    bool IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue) override;
    // Updates the distances to observer and puts the nearest zone first.
    void Sort(Vector const* observer) override;  // retail: sort

    CNebulaExclusionZoneMgr();
    CNebulaExclusionZoneMgr(const CNebulaExclusionZoneMgr&) = delete;
    CNebulaExclusionZoneMgr& operator=(const CNebulaExclusionZoneMgr&) = delete;

    NebulaExclusionZone* back();
    // nearOnly tests only zones less than sqrt(10) m away.
    // retail: is_in_exclusion_zone
    bool IsInExclusionZone(const Vector& pos, NebulaExclusionZone** outZone,
                              float* outImmersion, bool nearOnly);
    void SetMaxDistance(float dist);  // retail: set_max_distance

private:
    std::vector<NebulaExclusionZone*> m_Zones;      // owned
    // A squared distance. Not used.
    float                 m_MaxDist;
};

#pragma warning(pop)

} // namespace Exclusion
