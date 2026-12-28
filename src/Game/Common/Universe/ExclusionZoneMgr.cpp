// The exclusion zones of asteroid fields and nebulas and their managers.
//
// Retail: Common.dll, Common\ExclusionZoneMgr.cpp.

#include "Common/ExclusionZoneMgr.h"
#include "Common/FLIDMaker.h"

#include "DACOM/DACOM.h"
#include "Decomp/Vc6Sort.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

// Constants local to this file.
namespace
{
    // Until the first UpdateDist.
    constexpr float FAR_AWAY_DIST_SQ = 10000000.0f;
    constexpr float NO_VALUE = -1.0f;
    // In metres, squared.
    constexpr float DEFAULT_MAX_CLI_DIST_SQ = 2000.0f * 2000.0f;
    // In metres, squared.
    constexpr float DEFAULT_MAX_DYN_DIST_SQ = 500.0f * 500.0f;
    // For nearOnly.
    constexpr float NEAR_ONLY_DIST_SQ = 10.0f;
    constexpr float MIN_IMMERSION = 1.0e-5f;
} // namespace

namespace Exclusion
{
// Retail: 0x062bc480
AsteroidExclusionZone::AsteroidExclusionZone()
    : ZonePtr(nullptr)
    , SurfaceDistSq(FAR_AWAY_DIST_SQ)
    , ExcludeBillboards(0)
    , ExcludeDynamicAsteroids(0)
    , EmptyCubeFrequency(NO_VALUE)
    , BillboardCount(NO_VALUE)
{
}

// Retail: 0x062bc4a0
void AsteroidExclusionZone::UpdateDist(const Vector& pos)
{
    if (ZonePtr == nullptr)
        return;

    unsigned const shape = ZonePtr->GetShape();
    Vector const zonePos = ZonePtr->GetPos();

    float const dx = pos.x - zonePos.x;
    float const dy = pos.y - zonePos.y;
    float const dz = pos.z - zonePos.z;
    float len = 0.0f;
    double radius = 0.0;

    if (shape == Universe::ZONE_SHAPE_SPHERE)
    {
        // The order of the sum differs from the ellipsoid's.
        len = (float)(sqrt(((double)dz * dz + (double)dy * dy) + (double)dx * dx));
        radius = ZonePtr->GetRadius();
    }
    else if (shape == Universe::ZONE_SHAPE_ELLIPSOID)
    {
        len = (float)(sqrt(((double)dz * dz + (double)dx * dx) + (double)dy * dy));
        double const inv = 1.0f / (double)len;
        Vector dir;
        dir.x = (float)(dx * inv);
        dir.y = (float)(dy * inv);
        dir.z = (float)(dz * inv);
        radius = ZonePtr->GetRadiusAlong(dir);
    }
    else
    {
        SurfaceDistSq = 0.0f;
        return;
    }

    double const dist = len - radius;
    if (dist < 0.0)
        SurfaceDistSq = 0.0f;
    else
        SurfaceDistSq = (float)(dist * dist);
}

// Retail: 0x062a8920
AsteroidExclusionZone::~AsteroidExclusionZone()
{
}

// Retail: 0x06261d90
Universe::IZone const* AsteroidExclusionZone::GetZone() const
{
    return ZonePtr;
}

// False when the centre of zone is outside parent. The zone is set all the same.
// Retail: 0x062bc620
bool AsteroidExclusionZone::SetZone(Universe::IZone const* zone, Universe::IZone const* parent)
{
    ZonePtr = zone;
    if (zone == nullptr)
        return false;
    return parent->GetImmersion(zone->GetPos()) > 0.0f;
}

// Retail: 0x062bcbc0
NebulaExclusionZone::NebulaExclusionZone()
    : ZonePtr(nullptr)
    , SurfaceDistSq(FAR_AWAY_DIST_SQ)
    , FogFar(NO_VALUE)
{
    ZoneShellName.Clear();
}

// Retail: 0x062a8920
NebulaExclusionZone::~NebulaExclusionZone()
{
}

// Retail: 0x06261d90
Universe::IZone const* NebulaExclusionZone::GetZone() const
{
    return ZonePtr;
}

// Retail: 0x06261da0
float NebulaExclusionZone::GetFogFar() const
{
    return FogFar;
}

// Retail: 0x0631d940
void NebulaExclusionZone::SetFogFar(float farValue)
{
    FogFar = farValue;
}

// Retail: 0x062bcbf0
void NebulaExclusionZone::UpdateDist(const Vector& pos)
{
    if (ZonePtr == nullptr)
        return;

    Vector const zonePos = ZonePtr->GetPos();
    double const dx = (double)pos.x - zonePos.x;
    double const dy = (double)pos.y - zonePos.y;
    double const dz = (double)pos.z - zonePos.z;
    float const length = (float)(sqrt((dz * dz + dx * dx) + dy * dy));
    double const dist = length - (double)(ZonePtr->GetRadius());
    if (dist < 0.0)
        SurfaceDistSq = 0.0f;
    else
        SurfaceDistSq = (float)(dist * dist);
}

// Logs a zone with a wrong shape or outside the nebula. The zone is set all the same.
// Retail: 0x062bcc90
bool NebulaExclusionZone::SetZone(Universe::IZone const* zone, Universe::IZone const* parent)
{
    ZonePtr = zone;

    if (zone->GetShape() != Universe::ZONE_SHAPE_SPHERE)
    {
        g_Fdump(FDUMP_ERROR,
            "%s(%d) : *** ERROR: DATA ERROR: nebula exclusion zones may only be SPHERE shaped\n %u is not a sphere zone",
            __FILE__, __LINE__, (unsigned int)zone->GetID());
    }

    double const immersion = parent->GetImmersion(zone->GetPos());
    float const inside = (float)immersion;

    if (immersion >= 1.0)
        return inside > 0.0f;

    IDString parentID;
    parentID.ID = (unsigned int)parent->GetID();
    IDString zoneID;
    zoneID.ID = (unsigned int)zone->GetID();
    char const* const parentText = parentID.GetLogString();
    char const* const zoneText = zoneID.GetLogString();
    g_Fdump(FDUMP_ERROR,
        "%s(%d) : *** ERROR: DATA ERROR: nebula exclusion zone (%s) is not fully inside nebula zone (%s)\n",
        __FILE__, __LINE__, zoneText, parentText);

    return inside > 0.0f;
}

// Retail: 0x062a2db0
IDString NebulaExclusionZone::GetZoneShellName() const
{
    return ZoneShellName;
}

// Retail: 0x062bcd50
void NebulaExclusionZone::SetZoneShellName(const char* name)
{
    ZoneShellName.ID = CreateID(name);
}

// Helpers local to this file.
namespace
{
    struct ZoneCloser
    {
        template <typename ZoneType>
        bool operator()(ZoneType const* a, ZoneType const* b) const
        {
            return a->SurfaceDistSq < b->SurfaceDistSq;
        }
    };
} // namespace

CAsteroidExclusionZoneMgr::CAsteroidExclusionZoneMgr()
    : m_MaxCliDist(DEFAULT_MAX_CLI_DIST_SQ)
    , m_MaxDynDist(DEFAULT_MAX_DYN_DIST_SQ)
{
}

// Retail: 0x062bbd70
CAsteroidExclusionZoneMgr::~CAsteroidExclusionZoneMgr()
{
    for (AsteroidExclusionZone* zone : m_Zones)
        delete zone;
}

// Retail: 0x062bbe70
bool CAsteroidExclusionZoneMgr::IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue)
{
    switch ((unsigned)type)
    {
    case EOT_CLI_ASTEROID:
        return IsCliasteroidExcluded(pos, outValue);
    case EOT_CMN_ASTEROID:
        return IsCmnasteroidExcluded(pos, outValue);
    case EOT_BILLBOARD:
        return IsBillboardExcluded(pos, outValue);
    case EOT_DYNAMIC_ASTEROID:
        return IsDynamicAsteroidExcluded(pos);
    default:
        return false;
    }
}

// Retail: 0x062bbde0
void CAsteroidExclusionZoneMgr::push_back(Universe::IZone const* zone, Universe::IZone const* parent)
{
    m_Zones.push_back(new AsteroidExclusionZone());
    back()->SetZone(zone, parent);
}

// Retail: 0x062bbfe0
void CAsteroidExclusionZoneMgr::Sort(Vector const* observer)
{
    for (AsteroidExclusionZone* zone : m_Zones)
        zone->UpdateDist(*observer);
    Vc6Sort::Sort(m_Zones.data(), m_Zones.data() + m_Zones.size(), ZoneCloser());
}

// Retail: 0x062bbe60
AsteroidExclusionZone* CAsteroidExclusionZoneMgr::back()
{
    return m_Zones.back();
}

// Retail: 0x062bc3d0
int CAsteroidExclusionZoneMgr::GetMaxBillboardCount() const
{
    int maxCount = -1;
    for (AsteroidExclusionZone const* zone : m_Zones)
    {
        int const count = (int)((long long)(zone->BillboardCount));
        if ((float)count > 0.0f && count > maxCount)
            maxCount = count;
    }
    return maxCount;
}

// From a number of billboards to a part of totalCount.
// Retail: 0x062bc420
void CAsteroidExclusionZoneMgr::NormalizeBillboardDensity(int totalCount)
{
    float const inverse = (float)(1.0 / (double)totalCount);
    for (AsteroidExclusionZone* zone : m_Zones)
    {
        int const count = (int)((long long)zone->BillboardCount);
        if ((double)count > 0.0)
            zone->BillboardCount = (float)((double)count * inverse);
    }
}

// Retail: 0x062a2b70
void CAsteroidExclusionZoneMgr::SetMaxCliasteroidExclusionDistance(float dist)
{
    m_MaxCliDist = dist * dist;
}

// Retail: 0x062a2b80
void CAsteroidExclusionZoneMgr::SetMaxDynamicasteroidExclusionDistance(float dist)
{
    m_MaxDynDist = dist * dist;
}

// Retail: 0x062bc200
bool CAsteroidExclusionZoneMgr::IsCliasteroidExcluded(const Vector& pos, float* outFrequency)
{
    // The list is sorted, so the first zone beyond the limit ends the search. Of several
    // frequencies the last counts.
    *outFrequency = NO_VALUE;
    for (AsteroidExclusionZone const* zone : m_Zones)
    {
        if (zone->SurfaceDistSq > m_MaxCliDist)
            return false;
        if (zone->ZonePtr->GetImmersion(pos) != 0.0f)
        {
            if (zone->EmptyCubeFrequency < 0.0f)
                return true;
            *outFrequency = zone->EmptyCubeFrequency;
        }
    }
    return false;
}

// As IsCliasteroidExcluded, without a distance limit.
// Retail: 0x062bc270
bool CAsteroidExclusionZoneMgr::IsCmnasteroidExcluded(const Vector& pos, float* outFrequency)
{
    *outFrequency = NO_VALUE;
    for (AsteroidExclusionZone const* zone : m_Zones)
    {
        if (zone->ZonePtr->GetImmersion(pos) != 0.0f)
        {
            if (zone->EmptyCubeFrequency < 0.0f)
                return true;
            *outFrequency = zone->EmptyCubeFrequency;
        }
    }
    return false;
}

// Retail: 0x062bc2d0
bool CAsteroidExclusionZoneMgr::IsBillboardExcluded(const Vector& pos, float* outDensity)
{
    bool found = false;
    for (AsteroidExclusionZone const* zone : m_Zones)
    {
        if (zone->ExcludeBillboards)
        {
            if (zone->ZonePtr->GetImmersion(pos) != 0.0f)
                return true;
            continue;
        }
        float const density = zone->BillboardCount;
        if (found || density <= 0.0f)
            continue;
        if (zone->ZonePtr->GetImmersion(pos) != 0.0f)
        {
            found = true;
            *outDensity = density;
        }
    }
    return false;
}

// The list is sorted, so the first zone beyond the limit ends the search.
// Retail: 0x062bc370
bool CAsteroidExclusionZoneMgr::IsDynamicAsteroidExcluded(const Vector& pos) const
{
    for (AsteroidExclusionZone const* zone : m_Zones)
    {
        if (zone->SurfaceDistSq > m_MaxDynDist)
            return false;
        if (zone->ExcludeDynamicAsteroids && zone->ZonePtr->GetImmersion(pos) != 0.0f)
            return true;
    }
    return false;
}

// Retail: 0x062bc660
CNebulaExclusionZoneMgr::CNebulaExclusionZoneMgr()
    : m_MaxDist(0.0f)
{
}

// Retail: 0x062bc6b0
CNebulaExclusionZoneMgr::~CNebulaExclusionZoneMgr()
{
    for (NebulaExclusionZone* zone : m_Zones)
        delete zone;
}

// Retail: 0x062bc840
bool CNebulaExclusionZoneMgr::IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue)
{
    (void)outValue;
    if (type != EOT_NEBULA)
        return false;
    for (NebulaExclusionZone const* zone : m_Zones)
    {
        if (zone->ZonePtr->GetImmersion(pos) != 0.0f)
            return true;
    }
    return false;
}

// Logs mistakes in the data. The zone is added all the same.
// Retail: 0x062bc720
void CNebulaExclusionZoneMgr::push_back(Universe::IZone const* zone, Universe::IZone const* parent)
{
    m_Zones.push_back(new NebulaExclusionZone());
    bool const inside = back()->SetZone(zone, parent);
    if (zone->GetEdgeFraction() <= 0.0f)
    {
        g_Fdump(FDUMP_ERROR,
            "%s(%d) : *** ERROR: DATA ERROR: edge fraction must be added to exclusion zone %u inorder for transitions to work",
            __FILE__, __LINE__, (unsigned int)zone->GetID());
    }
    if (!inside)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: DATA ERROR: exclusion zone %u not inside nebula",
            __FILE__, __LINE__, (unsigned int)zone->GetID());
    }
}

// Retail: 0x062bc890
void CNebulaExclusionZoneMgr::Sort(Vector const* observer)
{
    Vector const& observerPos = *observer;
    for (NebulaExclusionZone* zone : m_Zones)
    {
        if (zone->ZonePtr == nullptr)
            continue;
        Vector const zonePos = zone->ZonePtr->GetPos();
        float const dx = observerPos.x - zonePos.x;
        float const dy = observerPos.y - zonePos.y;
        float const dz = observerPos.z - zonePos.z;
        float const length = (float)(sqrt(((double)dy * dy + (double)dz * dz) + (double)dx * dx));
        double const dist = length - (double)(zone->ZonePtr->GetRadius());
        if (dist < 0.0)
            zone->SurfaceDistSq = 0.0f;
        else
            zone->SurfaceDistSq = (float)(dist * dist);
    }
    Vc6Sort::Sort(m_Zones.data(), m_Zones.data() + m_Zones.size(), ZoneCloser());
}

// Retail: 0x062bbe60
NebulaExclusionZone* CNebulaExclusionZoneMgr::back()
{
    return m_Zones.back();
}

// Retail: 0x062bcb40
bool CNebulaExclusionZoneMgr::IsInExclusionZone(const Vector& pos,
                                                NebulaExclusionZone** outZone,
                                                float* outImmersion, bool nearOnly)
{
    *outZone = nullptr;
    *outImmersion = 0.0f;
    for (NebulaExclusionZone* zone : m_Zones)
    {
        if (nearOnly && zone->SurfaceDistSq > NEAR_ONLY_DIST_SQ)
            return false;
        double const inside = zone->ZonePtr->GetImmersion(pos);
        if (inside > MIN_IMMERSION)
        {
            *outZone = zone;
            *outImmersion = (float)inside;
            return true;
        }
    }
    return false;
}

// Retail: 0x062a2b70
void CNebulaExclusionZoneMgr::SetMaxDistance(float dist)
{
    m_MaxDist = dist * dist;
}

} // namespace Exclusion
