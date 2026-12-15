// Map INI stage names to the MissionNum values stored in saves.
// Retail: Content.dll.

#include "Content/Content.h"
#include "ContentStageNames.h"

#include <string.h>

ContentStageName const CONTENT_STAGE_NAMES[CONTENT_STAGE_NAME_COUNT] = {
    { "base_0_rank",          STORY_CHAPTER_BASE_RANK },
    { "mission_01a_loaded",   STORY_CHAPTER_MISSION01A },
    { "mission_01a_accepted", STORY_CHAPTER_MISSION01A_ACCEPTED },
    { "mission_01b_loaded",   STORY_CHAPTER_MISSION01B },
    { "mission_01b_accepted", STORY_CHAPTER_MISSION01B_ACCEPTED },
    { "freetime_01_02",       STORY_CHAPTER_FREETIME_01_02 },
    { "mission_02_loaded",    STORY_CHAPTER_MISSION02 },
    { "mission_02_accepted",  STORY_CHAPTER_MISSION02_ACCEPTED },
    { "freetime_02_03",       STORY_CHAPTER_FREETIME_02_03 },
    { "mission_03_loaded",    STORY_CHAPTER_MISSION03 },
    { "mission_03_accepted",  STORY_CHAPTER_MISSION03_ACCEPTED },
    { "freetime_03_04",       STORY_CHAPTER_FREETIME_03_04 },
    { "mission_04_loaded",    STORY_CHAPTER_MISSION04 },
    { "mission_04_accepted",  STORY_CHAPTER_MISSION04_ACCEPTED },
    { "freetime_04_05",       STORY_CHAPTER_FREETIME_04_05 },
    { "mission_05_loaded",    STORY_CHAPTER_MISSION05 },
    { "mission_05_accepted",  STORY_CHAPTER_MISSION05_ACCEPTED },
    { "freetime_05_06",       STORY_CHAPTER_FREETIME_05_06 },
    { "mission_06_loaded",    STORY_CHAPTER_MISSION06 },
    { "mission_06_accepted",  STORY_CHAPTER_MISSION06_ACCEPTED },
    { "freetime_06_07",       STORY_CHAPTER_FREETIME_06_07 },
    { "mission_07_loaded",    STORY_CHAPTER_MISSION07 },
    { "mission_07_accepted",  STORY_CHAPTER_MISSION07_ACCEPTED },
    { "freetime_07_08",       STORY_CHAPTER_FREETIME_07_08 },
    { "mission_08_loaded",    STORY_CHAPTER_MISSION08 },
    { "mission_08_accepted",  STORY_CHAPTER_MISSION08_ACCEPTED },
    { "freetime_08_09",       STORY_CHAPTER_FREETIME_08_09 },
    { "mission_09_loaded",    STORY_CHAPTER_MISSION09 },
    { "mission_09_accepted",  STORY_CHAPTER_MISSION09_ACCEPTED },
    { "freetime_09_10",       STORY_CHAPTER_FREETIME_09_10 },
    { "mission_10_loaded",    STORY_CHAPTER_MISSION10 },
    { "mission_10_accepted",  STORY_CHAPTER_MISSION10_ACCEPTED },
    { "freetime_10_11",       STORY_CHAPTER_FREETIME_10_11 },
    { "mission_11_loaded",    STORY_CHAPTER_MISSION11 },
    { "mission_11_accepted",  STORY_CHAPTER_MISSION11_ACCEPTED },
    { "freetime_11_12",       STORY_CHAPTER_FREETIME_11_12 },
    { "mission_12_loaded",    STORY_CHAPTER_MISSION12 },
    { "mission_12_accepted",  STORY_CHAPTER_MISSION12_ACCEPTED },
    { "freetime_12_13",       STORY_CHAPTER_FREETIME_12_13 },
    { "mission_13_loaded",    STORY_CHAPTER_MISSION13 },
    { "mission_13_accepted",  STORY_CHAPTER_MISSION13_ACCEPTED },
    { "mission_end",          STORY_CHAPTER_COMPLETE },
    { nullptr, 0 },
};

int FindContentStageValue(char const* name, int defaultValue)
{
    for (ContentStageName const& stage : CONTENT_STAGE_NAMES)
    {
        if (stage.Name != nullptr && _stricmp(name, stage.Name) == 0)
            return stage.Value;
    }
    return defaultValue;
}
