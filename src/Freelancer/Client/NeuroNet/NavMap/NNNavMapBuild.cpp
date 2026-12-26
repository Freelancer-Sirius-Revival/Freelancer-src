// The items, trade lanes and zones of the system view and the player marker of the navigation map.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "NNNavMapInternal.h"
#include "Common/EqObjArchetype.h"
#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Interface/Controls/UIPulse.h"
#include "Common/Archetype.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Resources/StringIDs.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{
    // The order of the zones in m_MapZones.
    enum ZonePass
    {
        PASS_NEBULAE,
        PASS_OBJECT_ZONES,
        PASS_EXCLUSIONS,
        PASSES
    };
} // namespace

namespace
{
    const float NAV_MAP_SUN_ALPHA = 0.99f;
    // The scale of the digits on the waypoint markers.
    const float NAV_MAP_WAYPOINT_SCALE = 0.6f;
} // namespace

bool CNNNavMap::IsSkippedSystem(const Universe::ISystem* system) const
{
    const unsigned id = system->GetID();
    for (int index = 0; index < SKIPPED_SYSTEMS; ++index)
    {
        if (m_SkipSystemIDs[index] == id)
            return true;
    }
    return false;
}

// Retail: 0x004917c0
void CNNNavMap::BuildSystemItems()
{
    m_MapExtentX = g_NavMapSettings.SystemExtent;
    m_MapExtentZ = g_NavMapSettings.SystemExtent;
    m_LaneSegments.clear();
    m_LaneRings.clear();

    Universe::SystemObject object;

    unsigned count = 0;
    if (m_CurrentSystem != nullptr)
    {
        if (!IsSkippedSystem(m_CurrentSystem))
            count = (unsigned)m_CurrentSystem->GetObjectCount();
        m_SystemScale = m_CurrentSystem->GetNavMapScale();
    }

    for (unsigned index = 0; index < count; ++index)
    {
        if (!m_CurrentSystem->GetSystemObject(index, &object))
            continue;
        const Archetype::CSolarArchetype* const arch = Archetype::GetSolar(object.ArchetypeID);
        if (arch == nullptr)
            continue;

        unsigned type = arch->ObjectType;
        if ((type & OBJ_TRADELANE_RING) != 0)
        {
            // A ring in the middle of a lane has no marker, but the lane needs its position.
            NavMapRing ring;
            ring.Nickname = object.Nickname.Data;
            ring.Pos = object.Pos;
            ring.ArchetypeID = object.ArchetypeID;
            ring.NextRing = object.NextRing.Data;
            ring.PrevRing = object.PrevRing.Data;
            m_LaneRings.push_back(ring);
            if (object.PrevRing.Data[0] != '\0' && object.NextRing.Data[0] != '\0')
                type = 0;
        }

        if ((m_SolarTypeMask & type) == 0 || type == OBJ_ASTEROID)
            continue;

        // Moons and planets turn towards the centre of the system.
        float heading = 0.0f;
        Archetype::ICliObj* const companion = arch->Companion;
        if ((type & (OBJ_MOON | OBJ_PLANET)) != 0 &&
            (object.Pos.x != 0.0f || object.Pos.z != 0.0f))
            heading = atan2f(object.Pos.z, -object.Pos.x) * NAV_MAP_RAD_TO_DEG;

        const unsigned id = CreateID(object.Nickname.Data);
        const Vector pos = object.Pos * m_SystemScale;
        NavMapItem* const item = AddItem(
            NAV_MAP_ITEM_SOLAR, (int)type, pos.x, pos.y, pos.z, arch->SolarRadius,
            Archetype::CliSolarShapeName(companion), object.IDsName, object.IDsInfo, heading, id,
            object.Visit);

        // A mod can use a solar for which the map has no mesh. It gets no marker.
        if (item == nullptr)
            continue;
        if ((type & OBJ_SUN) != 0)
            item->Mesh.GetInstanceColor().DiffuseAlpha = NAV_MAP_SUN_ALPHA;
        if (object.GotoValue != 0)
            item->System = Universe::GetSystem(object.GotoValue);
    }

    BuildLaneSegments();
    if (m_CurrentSystem == nullptr || IsSkippedSystem(m_CurrentSystem))
        m_MapZones.clear();
    else
        BuildMapZones();
    if (!HasVisitedContent())
        m_LaneSegments.clear();
}

// Retail: 0x00491410
void CNNNavMap::AddPlayerMarker()
{
    Vector pos;
    float heading;
    PlayerMapPosition(&pos, &heading, m_SystemScale);
    m_PlayerItem = AddItem(NAV_MAP_ITEM_PLAYER, 0, pos.x, pos.y, pos.z, m_ShipMarkerSize, "NNM_SM_INFO_POSITION",
                         IDS_NAV_MAP_PLAYER_SHIP, 0, heading, 0, 0);
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE && m_CurrentSystem->GetID() != GetPlayerStarSystemID())
        m_PlayerItem->Shown = false;

    for (int index = 0; index < DIGIT_MESHES; ++index)
    {
        char path[0x200];
        sprintf(path, "Interface\\NeuroNet\\NavMap\\NewNavMap\\waypoint%d.3db", index);
        CClientMeshHolder* const holder = &m_DigitMeshes[index];
        holder->LoadFromPath(path, 0, true);
        holder->SetColor(g_NNPaletteAmber);
        NavMapScaleMeshRotation(holder, NAV_MAP_WAYPOINT_SCALE);
    }
}

// Retail: 0x004981f0
void CNNNavMap::BuildLaneSegments()
{
    const int count = (int)m_LaneRings.size();
    for (int chain = 0; chain < count; ++chain)
    {
        NavMapRing& first = m_LaneRings[chain];
        if (first.PrevRing.Data[0] != '\0' || first.NextRing.Data[0] == '\0')
            continue;
        first.Nickname.Data[0] = '\0';
        FixedString<32> name = first.NextRing;
        Vector pos = {first.Pos.x, first.Pos.y, first.Pos.z};

        for (;;)
        {
            // A next_ring that names no unused ring of the system ends the lane at this ring.
            // Freelancer 1.1 never leaves this loop.
            NavMapRing* next = nullptr;
            for (int index = 0; index < count; ++index)
            {
                NavMapRing& ring = m_LaneRings[index];
                if (ring.Nickname.Data[0] == '\0')
                    continue;
                if (_stricmp(name.Data, ring.Nickname.Data) == 0)
                {
                    next = &ring;
                    break;
                }
            }
            if (next == nullptr)
                break;

            NavMapSegment segment;
            segment.Start = pos * m_SystemScale;
            segment.End = next->Pos * m_SystemScale;
            m_LaneSegments.push_back(segment);

            next->Nickname.Data[0] = '\0';
            pos = next->Pos;
            if (next->NextRing.Data[0] == '\0')
                break;
            name = next->NextRing.Data;
        }
    }

    m_LaneRings.clear();
}

// Retail: 0x004a0670
void CNNNavMap::BuildMapZones()
{
    m_TerrainZoneCount = 0;
    m_TerrainRecheckTimer = ZONE_RECHECK_SECONDS;
    m_MapZones.clear();

    int passStart[PASSES];
    for (int pass = 0; pass < PASSES; ++pass)
    {
        passStart[pass] = (int)m_MapZones.size();
        const std::list<Universe::SystemZone>* const zones = m_CurrentSystem->GetZones();
        for (const Universe::SystemZone& systemZone : *zones)
        {
            const Universe::IZone* const zone = systemZone.Zone;
            const unsigned long props = zone->GetProperties();
            bool add = false;
            if (pass == PASS_NEBULAE)
                add = (props & Universe::ZONE_PROP_NEBULA) != 0 && (props & Universe::ZONE_PROP_EXCLUSION_ZONE) == 0;
            else if (pass == PASS_OBJECT_ZONES)
                add = (props & (Universe::ZONE_PROP_NEBULA | Universe::ZONE_PROP_EXCLUSION_ZONE)) == 0 &&
                    (props & Universe::ZONE_PROP_OBJECT_ZONE) != 0;
            else
                add = (props & Universe::ZONE_PROP_EXCLUSION_ZONE) != 0;
            if (add)
                m_MapZones.push_back(zone);
        }
    }

    // Object zones are sorted by their type.
    std::stable_sort(m_MapZones.begin() + passStart[PASS_OBJECT_ZONES],
                     m_MapZones.begin() + passStart[PASS_EXCLUSIONS],
                     [](const Universe::IZone* a, const Universe::IZone* b)
                     {
                         return (a->GetProperties() & Universe::ZONE_PROP_OBJECT_ZONE) <
                                (b->GetProperties() & Universe::ZONE_PROP_OBJECT_ZONE);
                     });
}

// Retail: 0x00498a80
bool CNNNavMap::HasVisitedContent() const
{
    Universe::SystemObject object;

    const unsigned count = (unsigned)m_CurrentSystem->GetObjectCount();
    for (unsigned index = 0; index < count; ++index)
    {
        if (!m_CurrentSystem->GetSystemObject(index, &object))
            continue;
        const Archetype::CSolarArchetype* const arch = Archetype::GetSolar(object.ArchetypeID);
        if (arch != nullptr && (arch->ObjectType & (OBJ_SUN | OBJ_TRADELANE_RING)) != 0)
            continue;
        const unsigned char visit = GetPlayerVisitFlags(CreateID(object.Nickname.Data));
        if (((visit | object.Visit) & VISIT_SHOWN) != 0)
            return true;
    }

    const int zoneCount = (int)m_MapZones.size();
    for (int index = 0; index < zoneCount; ++index)
    {
        const Universe::IZone* const zone = m_MapZones[index];
        const unsigned char visit = GetPlayerVisitFlags(zone->GetID());
        if (((visit | zone->GetVisit()) & VISIT_SHOWN) != 0)
            return true;
    }
    return false;
}
