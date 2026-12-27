// The zones of a system, read from its ini file.
//
// Retail: Content.dll.

#include "SystemInfo.h"
#include "SystemZoneEnumerator.h"

#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/StaticIDs.h"
#include "Common/INIReader.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "X86Math/X86Math.h"

#include <cstring>

// Helpers local to this file.
namespace
{

    // Ignores case.
    bool ContainsNoCase(char const* text, char const* word)
    {
        size_t const length = strlen(word);
        for (; *text != '\0'; ++text)
        {
            if (_strnicmp(text, word, length) == 0)
                return true;
        }
        return false;
    }

    // A zone that is cut out of an asteroid field or a nebula, found by its property flags or
    // by "exclusion" in its nickname.
    bool IsExclusionZone(SpaceZoneID zoneID, char const* nickname)
    {
        unsigned long properties = 0;
        pub::Zone::GetProperties(zoneID, properties);
        if ((properties & Universe::ZONE_PROP_EXCLUSION_ZONE) != 0)
            return true;
        return ContainsNoCase(nickname, "exclusion");
    }

    // A box zone named Tradelane counts as a trade lane when it is longer than this many times
    // its width and height.
    constexpr double TRADELANE_ZONE_LENGTH_RATIO = 10.0;
    // For a repop_time of 0 or less.
    constexpr float REPOP_TIME_FALLBACK_SECONDS = 1.0f;
} // namespace

// Retail: 0x06fa7ff0
bool SystemZone::GetPathEnds(Vector* outFirst, Vector* outSecond)
{
    Vector size;
    pub::Zone::GetSize(ZoneID, size);
    Vector const position = pub::Zone::GetPos(ZoneID);
    Matrix orientation;
    pub::Zone::GetOrientation(ZoneID, orientation);

    // The ends of the zone along its y axis.
    Transform placement;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            placement.rotation.e[row][column] = orientation.e[row][column];
    }
    placement.translation = position;

    Vector offset;
    offset.x = 0.0f;
    offset.y = size.y * 0.5f;
    offset.z = 0.0f;
    Vector transformed = TransformPoint(placement, offset);
    *outFirst = transformed;

    offset.x = 0.0f;
    offset.y = size.y * -0.5f;
    offset.z = 0.0f;
    transformed = TransformPoint(placement, offset);
    *outSecond = transformed;
    return true;
}

void SystemZone::SetPath(PatrolPath* path)
{
    Path = path;
}

// Retail: 0x06fa8130
PatrolPath* SystemZone::GetPath() const
{
    return Path;
}

// Retail: 0x06fa7fb0
WeightedVector<ReputationGroupID> const* SystemZone::GetPopulationFactions() const
{
    WeightedVector<ReputationGroupID> const* factions;
    pub::Zone::GetPopulation(ZoneID, factions);
    return factions;
}

// Retail: 0x06fa7fd0
float SystemZone::GetTradelaneAttack() const
{
    if (Unpopulated)
        return 0.0f;
    return Population.TradelaneAttack;
}

// Retail: 0x06fa77c0
void CSystemZoneEnumerator::OnZone(SpaceZoneID const* zoneID, INIReader* reader)
{
    SystemZone zone;
    zone.ZoneID = *zoneID;
    zone.Nickname.Clear();
    zone.System = System;

    ZonePathLabel pathLabel;
    pathLabel.Label.Clear();

    if (zone.Parse(reader, &pathLabel, LoadEncounters))
    {
        Zones->push_back(zone);
        if (PathLabels != nullptr && pathLabel.ZoneID != NO_ZONE_ID)
            PathLabels->push_back(pathLabel);
    }
}

// A zone without population is kept only when it has a path_label or a mission_type.
// Retail: 0x06fa7980
bool SystemZone::Parse(INIReader* reader, ZonePathLabel* pathLabel, bool loadEncounters)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            Nickname.ID = CreateID(reader->GetValueString());
            if (strstr(reader->GetValueString(), "Tradelane") != nullptr)
            {
                ZoneShape shape;
                pub::Zone::GetShape(ZoneID, shape);
                if (shape == ZONE_SHAPE_BOX)
                {
                    Vector size;
                    pub::Zone::GetSize(ZoneID, size);
                    if ((double)size.x * TRADELANE_ZONE_LENGTH_RATIO < (double)size.z &&
                        (double)size.y * TRADELANE_ZONE_LENGTH_RATIO < (double)size.z)
                        Tradelane = true;
                }
            }
            else if (strstr(reader->GetValueString(), "vignette") != nullptr)
            {
                // Not a mission zone, although its nickname contains "vignette" (GA-055).
                if (!IsExclusionZone(ZoneID, reader->GetValueString()))
                    Lawful = true;
            }
        }
        else if (reader->IsValue("path_label"))
        {
            // The label, then the indices.
            pathLabel->ZoneID = ZoneID;
            pathLabel->Label.ID = CreateID(reader->GetValueString(0));
            AppendUnique(&pathLabel->Indices, reader->GetValueInt(1));
            unsigned int index = 2;
            while (!reader->IsValueEmpty(index))
            {
                AppendUnique(&pathLabel->Indices, reader->GetValueInt(index));
                ++index;
            }
        }
        else if (reader->IsValue("usage"))
        {
            unsigned int index = 0;
            while (!reader->IsValueEmpty(index))
            {
                char const* usage = reader->GetValueString(index);
                if (_stricmp(usage, "trade") == 0)
                    pathLabel->Usage |= PATH_USAGE_TRADE;
                else if (_stricmp(usage, "patrol") == 0)
                    pathLabel->Usage |= PATH_USAGE_PATROL;
                ++index;
            }
        }
        else if (reader->IsValue("mission_eligible"))
        {
            pathLabel->MissionEligible = reader->GetValueBool(0);
        }
        else if (reader->IsValue("faction"))
        {
            // Read by Common.
        }
        else if (reader->IsValue("density"))
        {
            Population.Density = reader->GetValueInt(0);
        }
        else if (reader->IsValue("repop_time"))
        {
            Population.RepopTime = reader->GetValueFloat(0);
            if (Population.RepopTime <= 0.0f)
                Population.RepopTime = REPOP_TIME_FALLBACK_SECONDS;
        }
        else if (reader->IsValue("mission_type"))
        {
            // Unlawful is kept from an earlier line.
            Lawful = false;
            unsigned int index = 0;
            while (!reader->IsValueEmpty(index))
            {
                if (_stricmp(reader->GetValueString(index), "unlawful") == 0)
                    Unlawful = true;
                else if (_stricmp(reader->GetValueString(index), "lawful") == 0)
                    Lawful = true;
                ++index;
            }
            if (!Unlawful && !Lawful)
                Lawful = true;
        }
        else if (reader->IsValue("vignette_type"))
        {
            if (_stricmp(reader->GetValueString(0), "field") == 0)
                VignetteType = VIGNETTE_ZONE_FIELD;
            else if (_stricmp(reader->GetValueString(0), "exclusion") == 0)
                VignetteType = VIGNETTE_ZONE_EXCLUSION;
            else
                VignetteType = VIGNETTE_ZONE_OPEN;
        }
        else if (loadEncounters)
        {
            Population.ParseValue(reader, System, this);
        }
    }

    if (loadEncounters)
        Unpopulated = !Population.PopulationKeysRead && pathLabel->ZoneID == NO_ZONE_ID;

    if (Unpopulated && pathLabel->ZoneID == NO_ZONE_ID && !Lawful && !Unlawful)
        return false;
    return true;
}
