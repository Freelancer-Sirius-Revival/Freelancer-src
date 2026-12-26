// Names of the story chapters, for rank_diff, news, rumors and other ini entries.
// Retail: Content.dll.

#pragma once

struct ContentStageName
{
    const char* Name;
    int Value;
};

const int CONTENT_STAGE_NAME_COUNT = 43;  // with a null entry at the end
extern const ContentStageName CONTENT_STAGE_NAMES[CONTENT_STAGE_NAME_COUNT];

// defaultValue for an unknown name.
int FindContentStageValue(const char* name, int defaultValue);
