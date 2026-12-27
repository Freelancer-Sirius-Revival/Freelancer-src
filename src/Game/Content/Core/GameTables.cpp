// Loads and releases the static tables of Content: voices, formations, pilots, NPC ships,
// factions, loot, ranks and news.
//
// Retail: Content.dll.

#include "GameTables.h"

#include "Bases/BaseSupport.h"
#include "Bases/BaseDB.h"
#include "Bases/GenericScripts.h"
#include "Comms/Voices.h"
#include "Bases/LootProps.h"

#include "ContentFileNames.h"
#include "ContentInternal.h"
#include "ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"
#include "NPCs/FactionProps.h"
#include "NPCs/PilotPersonalities.h"
#include "NPCs/NpcArchetypes.h"
#include "SpaceSupport/SpacePop.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Encounters/Formations.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <cstdlib>
#include <utility>
#include <vector>

// A file that cannot be opened leaves its table empty. The client warns about unknown
// sections in the voice files of audio and about unknown keys of [Voice] and [Sound], Common about
// unknown names in shiparch.ini.
// Retail: 0x06efe300
void __cdecl LoadContentGameTables()
{
    INIReader reader;

    OpenContentDataINI("audio\\voices_space_male.ini", &reader);
    LoadVoiceLines(&reader);
    reader.Reset();
    reader.WarnUnknownNames(KEYS_ONLY);
    LoadVoiceProperties(&reader);
    reader.Close();

    OpenContentDataINI("audio\\voices_space_female.ini", &reader);
    LoadVoiceLines(&reader);
    reader.Reset();
    reader.WarnUnknownNames(KEYS_ONLY);
    LoadVoiceProperties(&reader);
    reader.Close();

    OpenContentDataINI("audio\\voices_recognizable.ini", &reader);
    LoadVoiceLines(&reader);
    reader.Reset();
    reader.WarnUnknownNames(KEYS_ONLY);
    LoadVoiceProperties(&reader);
    reader.Close();

    LoadFactionEmpathy("missions\\empathy.ini");

    OpenContentDataINI("missions\\voice_properties.ini", &reader);
    reader.WarnUnknownNames();
    LoadVoiceProperties(&reader);
    reader.Close();

    OpenContentDataINI("missions\\formations.ini", &reader);
    reader.WarnUnknownNames();
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Formation"))
            LoadFormation(&reader);
    }
    reader.Close();

    OpenContentDataINI("missions\\pilots_population.ini", &reader);
    reader.WarnUnknownNames(PILOT_NAMES);
    LoadPilotPersonalities(&reader);
    reader.Close();

    OpenContentDataINI("missions\\pilots_story.ini", &reader);
    reader.WarnUnknownNames(PILOT_NAMES);
    LoadPilotPersonalities(&reader);
    reader.Close();

    OpenContentDataINI("missions\\npcships.ini", &reader);
    reader.WarnUnknownNames();
    LoadNpcShipArchs(&reader, &g_NpcShipArchs);
    reader.Close();

    OpenContentDataINI("missions\\npcships_test.ini", &reader);
    reader.WarnUnknownNames();
    LoadNpcShipArchs(&reader, &g_NpcShipArchs);
    reader.Close();

    OpenContentDataINI("missions\\faction_prop.ini", &reader);
    reader.WarnUnknownNames();
    CFactionProps::LoadFactionProps(&reader);
    reader.Close();

    OpenContentDataINI("equipment\\commodities_per_faction.ini", &reader);
    reader.WarnUnknownNames();
    CFactionProps::LoadFactionGoods(&reader);
    reader.Close();

    OpenContentDataINI("missions\\shipclasses.ini", &reader);
    reader.WarnUnknownNames();
    LoadShipClasses(&reader);
    reader.Close();

    OpenContentDataINI("ships\\shiparch.ini", &reader);
    LoadShipMissionProperties(&reader);
    reader.Close();

    OpenContentDataINI("missions\\lootprops.ini", &reader);
    reader.WarnUnknownNames(LOOT_PROPS_NAMES);
    LoadLootProps(&reader);
    reader.Reset();
    LoadPhantomLoot(&reader);
    reader.Close();

    LoadGcsExclusions("scripts\\GCS\\GCSExcl.ini");

    OpenContentDataINI("missions\\PTough.ini", &reader);
    reader.WarnUnknownNames();
    LoadPlayerToughnessScale(&reader);
    reader.Close();

    OpenContentDataINI("missions\\RankDiff.ini", &reader);
    reader.WarnUnknownNames();
    LoadRankDifficulties(&reader);
    reader.Close();

    OpenContentDataINI("missions\\news.ini", &reader);
    reader.WarnUnknownNames();
    LoadNewsItems(&reader);
    reader.Close();
}

// Retail: 0x06efe870
void __cdecl UnloadContentGameTables()
{
    ClearRankDifficulties();
    UnloadContentBases();
    ClearSystemInfos();
    ClearShipClasses();
    UnloadFactionEmpathy();
    UnloadFactionProps();
    ClearNpcShipArchs();
    ClearPilotPersonalities();
    ClearFormations();
}
