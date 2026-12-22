// CSystem, a star system with the searches for its zones.
//
// Retail: Common.dll, Common\Systems.cpp.

#include "Common/Universe.h"
#include "UniverseInternal.h"

#include "Common/Archetype.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Zone.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"

#include <list>
#include <map>
#include <math.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace CmnUniverse
{
    // Larger than every zone.
    float const NO_ZONE_RADIUS = 1.0e20f;
    constexpr float POINT_QUERY_RADIUS = 0.1f;
    constexpr float PROPERTY_QUERY_RADIUS = 1.0f;

    CSystem::CSystem()
        : m_Spatial(nullptr)
        , m_SpaceMusicID(0)
    {
        NicknameID = 0;
        Nickname.Clear();
        File.Clear();
        StridName = 0;
        IDsInfo = 0;
        Visit = 0;
        NavMapScale = 1.0f;
        // Pos is not set: a [System] without pos has the position of the one before it.
    }

    // Retail: 0x0633aee0
    CSystem::~CSystem()
    {
        if (m_Spatial != nullptr)
            FreeSpatial(m_Spatial);
    }

    // Retail: 0x062969c0
    unsigned CSystem::GetID() const
    {
        return NicknameID;
    }

    // Retail: 0x0633afa0
    FixedString<64> const& CSystem::GetMsgIDPrefix() const
    {
        return CCommReferrable::GetMsgIDPrefix();
    }

    // Retail: 0x063390f0
    char const* CSystem::GetNickname() const
    {
        return Nickname.Value;
    }

    // Retail: 0x0633aff0
    int CSystem::GetStridName() const
    {
        return StridName;
    }

    // Retail: 0x0633b000
    int CSystem::GetIDsInfo() const
    {
        return IDsInfo;
    }

    // Retail: 0x0629ba60
    char const* CSystem::GetFile() const
    {
        return File.Value;
    }

    // Retail: 0x0633b020
    std::list<Universe::SystemZone> const* CSystem::GetZones() const
    {
        return &m_Zones;
    }

    // The order of the zones in the file decides which of two zones with the same radius counts.
    ISpatialPartition* CSystem::BuildZoneTree() const
    {
        if (m_Spatial == nullptr)
        {
            m_Spatial = NewSpatial("BSP");
            std::list<Universe::SystemZone>::const_iterator it = m_Zones.begin();
            std::list<Universe::SystemZone>::const_iterator end = m_Zones.end();
            for (; it != end; ++it)
            {
                Universe::IZone const* zone = it->Zone;
                SpatialEntry entry;
                entry.Radius = zone->GetRadius();
                entry.Position = zone->GetPos();
                entry.Object = const_cast<Universe::IZone*>(zone);
                SpatialAddObject(m_Spatial, &entry);
            }
        }
        return m_Spatial;
    }

    // Retail: 0x0633b030
    ISpatialPartition* CSystem::GetZoneTree() const
    {
        return BuildZoneTree();
    }

    // Of two object zones with the same radius the first counts.
    // Retail: 0x0633b0c0
    unsigned CSystem::GetSphereProperties(Geometry::Sphere const* query) const
    {
        ISpatialPartition* tree = BuildZoneTree();
        SpatialQueryResult result;
        result.Capacity = sizeof(result.Items) / sizeof(result.Items[0]);
        result.Count = 0;
        SpatialFill(tree, query, &result);

        unsigned combined = 0;
        unsigned exclusiveFlags = 0;
        float exclusiveRadius = 0.0f;
        unsigned index = 0;
        for (; index < result.Count; ++index)
        {
            Universe::IZone const* zone = static_cast<Universe::IZone const*>(result.Items[index]);
            if (SphereCull(*query, zone))
                continue;
            unsigned flags = zone->GetProperties();
            if ((flags & Universe::ZONE_PROP_OBJECT_ZONE) == 0)
            {
                combined |= flags;
                continue;
            }
            if (exclusiveFlags == 0)
            {
                exclusiveFlags = flags;
                exclusiveRadius = zone->GetRadius();
            }
            else if (zone->GetRadius() < exclusiveRadius)
            {
                exclusiveFlags = flags;
                exclusiveRadius = zone->GetRadius();
            }
        }
        return combined | exclusiveFlags;
    }

    // Retail: 0x0633b230
    unsigned CSystem::GetNestedProperties(Geometry::Sphere const* query) const
    {
        ISpatialPartition* tree = BuildZoneTree();
        SpatialQueryResult result;
        result.Capacity = sizeof(result.Items) / sizeof(result.Items[0]);
        result.Count = 0;
        SpatialFill(tree, query, &result);

        unsigned combined = 0;
        unsigned index = 0;
        for (; index < result.Count; ++index)
        {
            Universe::IZone const* zone = static_cast<Universe::IZone const*>(result.Items[index]);
            if (!SphereCull(*query, zone))
                combined |= zone->GetProperties();
        }
        return combined;
    }

    // Retail: 0x0633b350
    Universe::IZone const* CSystem::GetSmallestZoneAt(Vector const* point) const
    {
        BuildZoneTree();
        if (m_Spatial == nullptr)
            return nullptr;

        Geometry::Sphere query;
        query.center = *point;
        query.radius = POINT_QUERY_RADIUS;
        SpatialQueryResult result;
        result.Capacity = sizeof(result.Items) / sizeof(result.Items[0]);
        result.Count = 0;
        if (SpatialFill(m_Spatial, &query, &result) == 0)
            return nullptr;

        Universe::IZone const* best = nullptr;
        float bestRadius = NO_ZONE_RADIUS;
        unsigned index = 0;
        for (; index < result.Count; ++index)
        {
            Universe::IZone const* zone = static_cast<Universe::IZone const*>(result.Items[index]);
            if (!zone->InZone(*point, 0.0f))
                continue;
            float radius = zone->GetRadius();
            if (radius < bestRadius)
            {
                bestRadius = radius;
                best = zone;
            }
        }
        return best;
    }

    // Retail: 0x0633b4b0
    Universe::IZone const* CSystem::GetSmallestPhysicalZoneAt(Vector const* point) const
    {
        Universe::IZone const* best = nullptr;
        float bestRadius = NO_ZONE_RADIUS;
        BuildZoneTree();
        if (m_Spatial == nullptr)
            return best;

        Geometry::Sphere query;
        query.center = *point;
        query.radius = POINT_QUERY_RADIUS;
        SpatialQueryResult result;
        result.Capacity = sizeof(result.Items) / sizeof(result.Items[0]);
        result.Count = 0;
        if (SpatialFill(m_Spatial, &query, &result) == 0)
            return best;

        unsigned index = 0;
        for (; index < result.Count; ++index)
        {
            Universe::IZone const* zone = static_cast<Universe::IZone const*>(result.Items[index]);
            if (!zone->HasPhysicalEffect())
                continue;
            float radius = zone->GetRadius();
            if (!(radius < bestRadius))
                continue;
            if (zone->InZone(*point, 0.0f))
            {
                best = zone;
                bestRadius = radius;
            }
        }
        return best;
    }

    // Retail: 0x0633b620
    Universe::IZone const* CSystem::GetSmallestZoneWithPropertiesAt(Vector const* point, unsigned mask) const
    {
        Universe::IZone const* best = nullptr;
        float bestRadius = NO_ZONE_RADIUS;
        BuildZoneTree();
        if (m_Spatial == nullptr)
            return best;

        Geometry::Sphere query;
        query.center = *point;
        query.radius = PROPERTY_QUERY_RADIUS;
        SpatialQueryResult result;
        result.Capacity = sizeof(result.Items) / sizeof(result.Items[0]);
        result.Count = 0;
        if (SpatialFill(m_Spatial, &query, &result) == 0)
            return best;

        unsigned index = 0;
        for (; index < result.Count; ++index)
        {
            Universe::IZone const* zone = static_cast<Universe::IZone const*>(result.Items[index]);
            if ((mask & zone->GetProperties()) == 0)
                continue;
            float radius = zone->GetRadius();
            if (!(radius < bestRadius))
                continue;
            if (zone->InZone(*point, 0.0f))
            {
                best = zone;
                bestRadius = radius;
            }
        }
        return best;
    }

    // Retail: 0x0633b790
    int CSystem::GetConnectionCount() const
    {
        return (int)m_Connections.size();
    }

    // Retail: 0x0633b7b0
    bool CSystem::GetConnection(unsigned index, Universe::SystemConnection* out) const
    {
        if (index >= m_Connections.size())
            return false;
        *out = m_Connections[index];
        return true;
    }

    // Retail: 0x0633b7f0
    int CSystem::GetObjectCount() const
    {
        if (this != g_SystemObjectPoolOwner)
        {
            LoadSystemObjectPool(File.Value);
            g_SystemObjectPoolOwner = this;
        }
        return (int)g_SystemObjectPool.size();
    }

    // Retail: 0x0633b840
    bool CSystem::GetSystemObject(unsigned index, Universe::SystemObject* out) const
    {
        if (index >= (unsigned)GetObjectCount())
            return false;
        if (index >= g_SystemObjectPool.size())
            return false;

        Universe::SystemObject const& src = g_SystemObjectPool[index];
        out->Nickname = src.Nickname.Data;
        out->Pos = src.Pos;
        out->ArchetypeID = src.ArchetypeID;
        out->IDsName = src.IDsName;
        out->IDsInfo = src.IDsInfo;
        out->Reputation = src.Reputation.Data;
        out->DockWith = src.DockWith;
        out->GotoValue = src.GotoValue;
        out->BaseID = src.BaseID;
        out->NextRing = src.NextRing.Data;
        out->PrevRing = src.PrevRing.Data;
        out->Visit = src.Visit;
        return true;
    }

    // Retail: 0x0633b010
    Vector const* CSystem::GetPos() const
    {
        return &Pos;
    }

    // Retail: 0x0633afb0
    unsigned char CSystem::GetVisit() const
    {
        return Visit;
    }

    // Retail: 0x0633afe0
    void CSystem::SetVisit(unsigned char newVisit)
    {
        Visit = newVisit;
    }

    // Retail: 0x0633afc0
    float CSystem::GetNavMapScale() const
    {
        return NavMapScale;
    }

    // Retail: 0x0633afd0
    unsigned CSystem::GetSpaceMusic() const
    {
        return m_SpaceMusicID;
    }
}
