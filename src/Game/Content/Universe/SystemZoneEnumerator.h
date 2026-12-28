// The zones of a system and the enumerator that reads them.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Encounters/PatrolPath.h"
#include "Encounters/ZonePopulation.h"

#include <vector>

struct CSystemInfo;
struct ZonePathLabel;

// vignette_type of a zone. A random mission allows a set of these bits.
enum VignetteZoneType : unsigned int
{
    VIGNETTE_ZONE_OPEN = 1,
    VIGNETTE_ZONE_FIELD = 2,
    VIGNETTE_ZONE_EXCLUSION = 4
};

struct SystemZone
{
    SpaceZoneID ZoneID = NO_ZONE_ID;
    IDString Nickname{};
    CSystemInfo* System = nullptr;
    PatrolPath* Path = nullptr;        // null without a path_label
    // The zone has no population keys and no path_label. Always true when the encounters are not
    // loaded.
    bool Unpopulated = true;
    bool Tradelane = false;            // a trade lane runs through it
    bool Lawful = false;               // mission_type lawful, or "vignette" in the nickname
    bool Unlawful = false;             // mission_type unlawful
    VignetteZoneType VignetteType = VIGNETTE_ZONE_OPEN;
    ZonePopulation Population;

    // The ends of the zone along its y axis. Always true.
    bool GetPathEnds(Vector* outFirst, Vector* outSecond);
    void SetPath(PatrolPath* path);
    PatrolPath* GetPath() const;
    // The factions of the zone and their weights.
    WeightedVector<ReputationGroupID> const* GetPopulationFactions() const;
    // 0 for a zone without population.
    float GetTradelaneAttack() const;

    // Reads one [Zone] section. False when the zone is not needed.
    bool Parse(INIReader* reader, ZonePathLabel* pathLabel, bool loadEncounters);

private:
    // The nickname also tells trade lane zones and mission zones.
    void SetNickname(char const* nickname);
};

// The path_label of a zone, for CSystemInfo::BuildPatrolPaths.
struct ZonePathLabel
{
    SpaceZoneID ZoneID = NO_ZONE_ID;    // 0 without a path_label
    IDString Label{};
    std::vector<int> Indices;           // each once, in the order of the file
    // The ends of the zone, set by PatrolPath.
    Vector Start = {};
    Vector End = {};
    unsigned int Usage = 0;             // PATH_USAGE_TRADE, PATH_USAGE_PATROL
    bool MissionEligible = false;
};

struct CSystemZoneEnumerator : public pub::System::CZoneEnumerator
{
    CSystemInfo* System = nullptr;
    bool LoadEncounters = false;
    std::vector<SystemZone>* Zones = nullptr;
    std::vector<ZonePathLabel>* PathLabels = nullptr;

    void OnZone(SpaceZoneID const* zoneID, INIReader* reader) override;
};
