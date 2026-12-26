// The shared interface of the story and mission controllers of Content.dll: IDLL, the message
// handler that Server.dll drives, and the story's mission-event callback and creation parameters.
//
// IDLL is the controller base that Server.dll calls through: HandleMessage and the destructor.
// IStoryMissionEvents is the story's callback interface, passed to mission controllers in their
// create parms. Not a DACOM component. See docs/re/content.md.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"

struct IDLL
{
    IDLL();
    IDLL(const IDLL& other);
    IDLL& operator=(const IDLL& other);

    virtual void HandleMessage(pub::Controller::Message messageID, const void* parms) = 0;
    virtual ~IDLL();
};

// IStoryMissionEvents::OnMissionEvent's eventKind. The story acts on these two and ignores any
// other kind. The names come from the senders: STORY_MISSION_EVENT_JOINED right after the
// player joined the mission (CContentPlayerState::JoinMissionAsGroup: CMissionScript's
// "mission_accepted" / MissionResponse, Mission_01a / 01b), STORY_MISSION_EVENT_SUCCEEDED once
// the mission state became "succeed" (CMissionScript::ApplyDesiredMissionState).
enum StoryMissionEventKind : unsigned int
{
    STORY_MISSION_EVENT_JOINED = 1,
    STORY_MISSION_EVENT_SUCCEEDED = 3,
};

// MissionNum in a save identifies a story stage. Loading a mission and accepting
// it are separate stages. Stage 6 has no name in the game's stage table.
enum StoryChapter
{
    STORY_CHAPTER_BASE_RANK = 0,
    STORY_CHAPTER_MISSION01A = 1,
    STORY_CHAPTER_MISSION01A_ACCEPTED = 2,
    STORY_CHAPTER_MISSION01B = 3,
    STORY_CHAPTER_MISSION01B_ACCEPTED = 4,
    STORY_CHAPTER_FREETIME_01_02 = 5,

    STORY_CHAPTER_MISSION02 = 7,
    STORY_CHAPTER_MISSION02_ACCEPTED = 8,
    STORY_CHAPTER_FREETIME_02_03 = 9,
    STORY_CHAPTER_MISSION03 = 10,
    STORY_CHAPTER_MISSION03_ACCEPTED = 11,
    STORY_CHAPTER_FREETIME_03_04 = 12,
    STORY_CHAPTER_MISSION04 = 13,
    STORY_CHAPTER_MISSION04_ACCEPTED = 14,
    STORY_CHAPTER_FREETIME_04_05 = 15,
    STORY_CHAPTER_MISSION05 = 16,
    STORY_CHAPTER_MISSION05_ACCEPTED = 17,
    STORY_CHAPTER_FREETIME_05_06 = 18,
    STORY_CHAPTER_MISSION06 = 19,
    STORY_CHAPTER_MISSION06_ACCEPTED = 20,
    STORY_CHAPTER_FREETIME_06_07 = 21,
    STORY_CHAPTER_MISSION07 = 22,
    STORY_CHAPTER_MISSION07_ACCEPTED = 23,
    STORY_CHAPTER_FREETIME_07_08 = 24,
    STORY_CHAPTER_MISSION08 = 25,
    STORY_CHAPTER_MISSION08_ACCEPTED = 26,
    STORY_CHAPTER_FREETIME_08_09 = 27,
    STORY_CHAPTER_MISSION09 = 28,
    STORY_CHAPTER_MISSION09_ACCEPTED = 29,
    STORY_CHAPTER_FREETIME_09_10 = 30,
    STORY_CHAPTER_MISSION10 = 31,
    STORY_CHAPTER_MISSION10_ACCEPTED = 32,
    STORY_CHAPTER_FREETIME_10_11 = 33,
    STORY_CHAPTER_MISSION11 = 34,
    STORY_CHAPTER_MISSION11_ACCEPTED = 35,
    STORY_CHAPTER_FREETIME_11_12 = 36,
    STORY_CHAPTER_MISSION12 = 37,
    STORY_CHAPTER_MISSION12_ACCEPTED = 38,
    STORY_CHAPTER_FREETIME_12_13 = 39,
    STORY_CHAPTER_MISSION13 = 40,
    STORY_CHAPTER_MISSION13_ACCEPTED = 41,
    STORY_CHAPTER_COMPLETE = 42,
};

// The story's callback for mission events, passed to mission controllers by their create
// parms. CStory implements it.
struct IStoryMissionEvents
{
    virtual void OnMissionEvent(StoryMissionEventKind eventKind, StoryChapter chapter,
                                ContentControllerID controllerID) = 0;
};

// The parms the story hands to a story mission controller it creates: the player and the
// story's callback, both read by the mission constructor.
struct CStoryMissionCreateParms final : pub::Controller::CCreateParms
{
    GameClientID PlayerID = NO_CLIENT_ID;
    IStoryMissionEvents* StoryEvents = nullptr;
};

// The parms CStory::OnLoad hands to a GenericMission controller: the same two fields, then
// GenericMission's second token, which the GenericMission constructor reads.
struct CStoryOnLoadCreateParms final : pub::Controller::CCreateParms
{
    GameClientID PlayerID = NO_CLIENT_ID;
    IStoryMissionEvents* StoryEvents = nullptr;
    char GenericMissionPath[0x3c] = "";
};

// Look up the controller name without regard to case. Release the result with DestroyInstance.
extern "C" IDLL* __cdecl CreateInstance(ContentControllerID controllerID, const char* name,
                                        const void* parms);
extern "C" void __cdecl DestroyInstance(IDLL* instance);
