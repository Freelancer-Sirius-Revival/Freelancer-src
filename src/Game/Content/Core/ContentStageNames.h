// Story stage names for rank_diff, news, rumors and other INI entries.
// Retail: Content.dll.

#pragma once

struct ContentStageName
{
    char const* Name;
    int Value;
};

int const CONTENT_STAGE_NAME_COUNT = 43;  // 42 named stages and the null entry
extern ContentStageName const CONTENT_STAGE_NAMES[CONTENT_STAGE_NAME_COUNT];

// Unknown names return defaultValue, which may be the previous stage.
int FindContentStageValue(char const* name, int defaultValue);
