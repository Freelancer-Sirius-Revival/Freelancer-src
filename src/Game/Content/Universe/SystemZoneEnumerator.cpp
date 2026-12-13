// The zone enumerator that fills CSystemInfo's zones.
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

#include <cstring>

// Helpers local to this file.
namespace
{

    CI3DMathEngine* GetZoneMath()
    {
        return ContentMathEngine();
    }

    // SystemZone::Parse leaves an exclusion zone out of the lawful mission zones ([Fixes]
    // mission_zones_skip_exclusions); off, every zone with "vignette" in its nickname is one.
    bool s_FixMissionZonesSkipExclusions = true;

    const DecompExtended::Key MISSION_ZONE_FIX_KEYS[] = {
        DecompExtended::Bool("Fixes", "mission_zones_skip_exclusions",
                             &s_FixMissionZonesSkipExclusions, true, DecompExtended::SIDE_SERVER,
                             "The original makes every zone with vignette in its nickname a "
                             "lawful random mission zone, also the 72 asteroid field exclusion "
                             "zones of the vignettes. On, exclusion zones are left out: lawful "
                             "random missions no longer sit in the holes cut into asteroid "
                             "fields. Takes effect when the universe is loaded."),
    };

    DecompExtended::Registration s_MissionZoneFixKeysRegistration(MISSION_ZONE_FIX_KEYS);

    // True when text contains word, letters compared without case.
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

    // A zone that cuts an exclusion out of an asteroid field or a nebula: its property flags
    // hold an exclusion bit or its nickname contains "exclusion".
    bool IsExclusionZone(unsigned int zoneID, char const* nickname)
    {
        unsigned long properties = 0;
        pub::Zone::GetProperties(zoneID, properties);
        if ((properties & Universe::ZONE_PROP_EXCLUSION_ZONE) != 0)
            return true;
        return ContainsNoCase(nickname, "exclusion");
    }
} // namespace

// Retail: 0x06fa7ff0
bool SystemZone::GetPathEnds(Vector* outFirst, Vector* outSecond)
{
    Vector size;
    pub::Zone::GetSize(ZoneID, size);
    Vector const position = pub::Zone::GetPos(ZoneID);
    Matrix orientation;
    pub::Zone::GetOrientation(ZoneID, orientation);

    // The zone transform and (0, y/2, 0).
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
    Vector transformed;
    GetZoneMath()->TransformXform(transformed, placement, offset);
    *outFirst = transformed;

    offset.x = 0.0f;
    offset.y = size.y * -0.5f;
    offset.z = 0.0f;
    GetZoneMath()->TransformXform(transformed, placement, offset);
    *outSecond = transformed;
    return true;
}

void SystemZone::SetPath(PatrolPath* inPath)
{
    Path = inPath;
}

// Retail: 0x06fa8130
PatrolPath* SystemZone::GetPath()
{
    return Path;
}

// The result code of GetPopulation is not read.
// Retail: 0x06fa7fb0
WeightedVector<unsigned int> const* SystemZone::GetPopulationFactions()
{
    WeightedVector<unsigned int> const* factions;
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

// VignetteType is not copied, as in the original.
// Retail: 0x06fa7e40
SystemZone& SystemZone::operator=(SystemZone const& other)
{
    ZoneID = other.ZoneID;
    Nickname = other.Nickname;
    System = other.System;
    Path = other.Path;
    Tradelane = other.Tradelane;
    Unpopulated = other.Unpopulated;
    Lawful = other.Lawful;
    Unlawful = other.Unlawful;
    Population = other.Population;
    return *this;
}

// Retail: 0x06fa77c0
void CSystemZoneEnumerator::OnZone(unsigned int const* zoneID, INIReader* reader)
{
    SystemZone zone;
    zone.ZoneID = *zoneID;
    zone.Nickname.Clear();
    zone.System = System;

    ZonePathLabel pathLabel;
    pathLabel.Label.Clear();

    if (zone.Parse(reader, &pathLabel, LoadEncounters))
    {
        Zones->insert(Zones->end(), 1, zone);
        if (PathLabels != nullptr && pathLabel.ZoneID != 0)
            PathLabels->insert(PathLabels->end(), 1, pathLabel);
    }
}

// Keep path and mission zones even without population data. On an encounter load,
// population keys also qualify a zone.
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
                    // Unordered skips. The product stays in x87 precision (not rounded to
                    // float).
                    if ((double)size.x * 10.0 < (double)size.z &&
                        (double)size.y * 10.0 < (double)size.z)
                        Tradelane = true;
                }
            }
            else if (strstr(reader->GetValueString(), "vignette") != nullptr)
            {
                // With s_FixMissionZonesSkipExclusions the exclusion zone of a vignette is no
                // mission zone.
                if (!s_FixMissionZonesSkipExclusions ||
                    !IsExclusionZone(ZoneID, reader->GetValueString()))
                    Lawful = true;
            }
        }
        else if (reader->IsValue("path_label"))
        {
            // Label, then unique path indices from value 1 on.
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
            // Recognised and ignored.
        }
        else if (reader->IsValue("density"))
        {
            Population.Density = reader->GetValueInt(0);
        }
        else if (reader->IsValue("repop_time"))
        {
            // A value <= 0 becomes 1.0 (NaN stays).
            Population.RepopTime = reader->GetValueFloat(0);
            if (Population.RepopTime <= 0.0f)
                Population.RepopTime = 1.0f;
        }
        else if (reader->IsValue("mission_type"))
        {
            // unlawful is not reset first.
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
            // The return value is not used.
            Population.ParseValue(reader, System, this);
        }
    }

    if (loadEncounters)
        Unpopulated = !Population.PopulationKeysRead && pathLabel->ZoneID == 0;

    if (Unpopulated && pathLabel->ZoneID == 0 && !Lawful && !Unlawful)
        return false;
    return true;
}
