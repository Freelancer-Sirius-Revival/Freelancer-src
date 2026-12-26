// The script mission: a mission driven by the [Trigger] sections of its ini. The story missions
// derive from it (StoryMissions.cpp); the conditions are in MissionCnd.h, the actions in
// MissionAct.h and MissionNag.h.
//
// Retail: Content.dll.

#pragma once

#include "Content/Content.h"
#include "MissionObject.h"
#include "Bases/RTCScripts.h"
#include "Common/Reputation.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

// Stands for the default success or failure text.
constexpr unsigned int DEFAULT_STATE_MESSAGE_ID = 1;

class CCnd;
class CAct;
class CMissionNag;
class INIReader;
struct CMissionScript;
struct LootAcquiredMessage;
enum PilotFleeMode : int;

// Keeps the patrol guides from scanning. Set when an offer is accepted, cleared when the
// mission ends; "scan_clamp" in the save.
extern bool g_MissionScanClamp;

enum TriggerState
{
    TRIGGER_STATE_ACTIVE = 0,
    TRIGGER_STATE_INACTIVE = 1,
    TRIGGER_STATE_COMPLETE = 2
};

// The first Cnd_ key of a trigger that is no condition. Name is empty without one.
struct UnknownCondition
{
    std::string Name;
    int Line = 0;
};

// One [Trigger] section.
struct Trigger
{
    TriggerState State = TRIGGER_STATE_INACTIVE;
    std::unique_ptr<CCnd> Condition;
    std::list<std::unique_ptr<CAct>> Actions;
    CMissionScript* Mission = nullptr;
    std::vector<pub::Controller::Message> EventIDs; // messages the condition is tested on
    bool Repeatable = false;
    unsigned int ID = 0;

    // Reads the conditions, the actions and the other keys of the section.
    void Load(INIReader* reader, UnknownCondition* outUnknown);

    // Makes the trigger active again.
    void Rearm();
    void Fire();
};

typedef std::map<unsigned int, Trigger> TriggerMap;

// An action that runs after a delay.
struct MissionTimer
{
    float Remaining;
    CAct* Action;                      // owned by its trigger
};

// One RTC script of the mission.
struct MissionRTC
{
    FixedString<0x80> Path;
    int BarSceneHandle = -1;                          // -1 for none
    std::unique_ptr<CharacterEncounter> Encounter;    // null until the script is started
    bool Finished = false;
    bool OfferOpen = false;                           // the player has not answered the offer yet
    bool Repeatable = false;

    MissionRTC() { Path.Clear(); }
};

// An ambient scene of a base room. It plays while the player is on the base and is saved with
// the mission.
struct MissionAmbientScene
{
    FixedString<0x80> Path;
    int Handle;
    BaseRoomID RoomID;
    UniverseBaseID BaseID;
};

// The scene must run. Its handle stays.
void StopAmbientScene(const MissionAmbientScene& scene);

struct CMissionScript : CMissionObject
{
    CMissionScript(ContentControllerID controllerID, const CStoryMissionCreateParms* parms);
    ~CMissionScript() override;

    // Runs the timer only while the NN path is idle.
    void UpdateObjectiveTimer(pub::Controller::Message messageID, const void* messageParms) override;
    void HandleMissionMessage(pub::Controller::Message messageID, const void* messageParms) override;
    void EndMission() override;
    void OnMissionSucceed() override;
    void OnMissionFail() override;
    void LoadMission(INIReader* reader) override;
    // Knows FAIL, SUCCEED and NO_STATE.
    MissionState MissionStateFromName(const char* name) override;
    void OnNpcSystemEnter(const pub::Controller::NpcSystemEnterMessage& arrival) override;
    // Ignored for MISSION_STATE_FAIL while m_IgnoreFail is set.
    virtual void SetDesiredMissionState(MissionState state, unsigned int madLibID);
    // Does nothing while the state has not changed.
    virtual void ApplyDesiredMissionState();

    void SetChapter(StoryChapter joinedChapter, unsigned int joinSaveStringID);
    // Called at the end of every constructor of a derived mission.
    void LoadMissionINI(const char* iniPath);

    // Deletes the triggers. The mission ends when the state of its player is gone.
    void OnPlayerLogout();
    void OnLootAcquired(const LootAcquiredMessage& acquired);
    void OnHeartbeat(float deltaSeconds);
    void OnLocationEnter(const pub::Controller::LocationMessage& location);
    // Chooses the failure text; CMissionObject then fails the mission.
    void OnGuideNotFollowed(const pub::Controller::GuideNotFollowedMessage& notFollowed);
    // Registers a ship of this mission.
    void OnNpcShipCreated(CContentNpcShip* npc);
    // Start scenes for this base and refresh objectives.
    void OnBaseEnter(const pub::Controller::BaseMessage& baseEnter);
    // Stop scenes and discard finished scripts.
    void OnBaseExit(const pub::Controller::BaseMessage& baseExit);
    void OnCharacterSelect(const pub::Controller::BarCharacterSelectMessage& select);
    // Release finished scenes without removing roles still in use.
    void OnLocationExit(const pub::Controller::LocationMessage& location);
    void OnOfferResponse(const pub::Controller::MissionResponseMessage& response);
    // Sends the dialog costumes to the player's client as hints.
    void OnSpaceEnter(const pub::Controller::SpaceEnterMessage& spaceEnter);
    // Notify triggers and remove the first matching friendly-fire exemption.
    void OnObjectDestroyed(const ObjectDestroyedMessage& destroyed);
    // Notify system-entry triggers for the player and the player's ship.
    void OnSystemEnter(const pub::Controller::SystemEnterMessage& systemEnter);
    // Shows the reputation offer pop-up.
    void OnSystemEnterPopUp(const pub::Controller::SystemEnterMessage& systemEnter);
    // The player aborts the mission.
    void OnAbortMission(const pub::Controller::AbortMissionMessage& abort);
    // Fails the mission when the player's ship attacks a victim that was not hostile and has no
    // label without friendly fire.
    void CheckFriendlyFire(const pub::Controller::DamageReputationMessage& reputation);
    // Restarts an unfinished RTC script and sends the first objective again.
    void OnPlayerMissionChanged(const pub::Controller::PlayerMissionChangedMessage& changed);
    void SaveMissionState(FILE* file);
    void LoadMissionState(INIReader* reader);
    // One [MissionState] of the save. The first "rtc" releases the started scripts and sets
    // rtcReleased.
    void LoadMissionStateSection(INIReader* reader, bool* rtcReleased);
    // One [TriggerSave] of the save. The first "trigger" replaces the active and pending triggers
    // and sets triggersDropped.
    void LoadTriggerSave(INIReader* reader, bool* triggersDropped);
    // Joins the player's group to the mission that was live when the game was saved.
    void RejoinSavedMission();
    static void SubmitNpcPersonality(CContentNpcShip* npc, PilotFleeMode mode);
    // Removes the bar scene of the script from base, except for the roles of keepRoles, which may
    // be null, and deletes the encounter.
    static void ReleaseRTCScene(MissionRTC* rtc, CContentBase* base,
                                const std::vector<RTCScriptRole>* keepRoles);
    // Stops and deletes every RTC script.
    void ReleaseRTCScripts();
    // The bar scene starts, and the script is kept in rtc->Encounter, only when the player is
    // docked at the script's base.
    void StartRTCScript(MissionRTC* rtc);
    // Makes the player's ship invincible and mutes the nags, the NPCs and GCS.
    void BeginCutscene();
    // Takes BeginCutscene back.
    void EndCutscene();
    // Sets the attitude of objA, and of the formation it leads, towards objB. Returns the
    // attitude.
    float SetObjectVibe(WorldObjectID objA, WorldObjectID objB, float lo, float hi);

    // Activates the triggers of m_InitiallyActive.
    void ActivateInitialMissionTriggers();
    const TriggerMap& GetTriggerMap() const { return m_TriggerMap; }
    // Does nothing when target is already queued.
    void AddPendingActivation(unsigned int target) { m_PendingActivations.insert(target); }
    void AddTimer(const MissionTimer& timer) { m_Timers.push_back(timer); }
    void SetNagClamp(bool value) { m_NagClamp = value; }
    // Locks or unlocks the maneuvers of the player's ship. The end of the mission unlocks them.
    void LockManeuvers(bool lock);
    const MissionNNPath& GetNNPath() const { return m_NNPath; }
    MissionNNPath& GetNNPath() { return m_NNPath; }
    IStoryMissionEvents* GetStoryEvents() const { return m_StoryEvents; }
    StoryChapter GetJoinedChapter() const { return m_JoinedChapter; }
    void SetRepPopUp(bool shown, bool armed, StarSystemID systemID,
                     const std::vector<ReputationGroupID>& groups)
    {
        m_RepPopUpShown = shown;
        m_RepPopUpArmed = armed;
        m_RepPopUpSystemID = systemID;
        m_RepPopUpGroups = groups;
    }
    void SetSaveTriggerID(unsigned int value) { m_SaveTriggerID = value; }
    const std::list<MissionRTC>& GetRTCScripts() const { return m_RTCScripts; }
    void AddRTCScript(MissionRTC script) { m_RTCScripts.push_back(std::move(script)); }
    const std::list<FixedString<0x30>>& GetFriendlyFireOffLabels() const { return m_FriendlyFireOffLabels; }
    void AddFriendlyFireOffLabel(const FixedString<0x30>& label) { m_FriendlyFireOffLabels.push_back(label); }
    BaseRoomID GetCurrentLocationID() const { return m_CurrentLocationID; }
    float GetElapsedTime() const { return m_ElapsedTime; }

protected:
    TriggerMap m_TriggerMap;
    std::list<TriggerMap::iterator> m_ActiveTriggers;
    std::set<unsigned int> m_PendingActivations;
    std::set<unsigned int> m_InitiallyActive;               // triggers with InitState ACTIVE
    std::list<MissionTimer> m_Timers;
public:
    // The nags by id.
    std::map<unsigned int, std::unique_ptr<CMissionNag>> Nags;
protected:
    bool m_NagClamp = false;
    bool m_ManeuversLocked = false;
    MissionNNPath m_NNPath;
    IStoryMissionEvents* m_StoryEvents;
    int m_PreviousMissionState;
    int m_MissionState;                                         // the requested state

    // Ignores requests to fail ([Developer] missions_cannot_fail in freelancer.ini).
    bool m_IgnoreFail;
    // The chapter reported to CStory when the group joins the mission, which makes it the
    // mission number, and when it succeeds, which selects the next mission.
    StoryChapter m_JoinedChapter;
    int m_StoryCue;                                             // "story_cue"
    // String id of the description of the save made when the group joins the mission.
    unsigned int m_JoinSaveStringID;
    // The reputation pop-up is open.
    bool m_RepPopUpShown;
    // The reputation pop-up opens when the player enters m_RepPopUpSystemID.
    bool m_RepPopUpArmed;
    StarSystemID m_RepPopUpSystemID;
    std::vector<ReputationGroupID> m_RepPopUpGroups;            // set to 0.6 on "yes"
    // The trigger of the last Act_Save.
    unsigned int m_SaveTriggerID = 0;
    // Id of the text shown with the state change.
    unsigned int m_StateMessageID;
    // The objectives need new numbers.
    bool m_NeedsObjectiveRenumber;
    std::list<MissionRTC> m_RTCScripts;
    // Labels without friendly fire.
    std::list<FixedString<0x30>> m_FriendlyFireOffLabels;
    // The room the player entered last.
    BaseRoomID m_CurrentLocationID = NO_ROOM_ID;
    // Mission time in seconds.
    float m_ElapsedTime = 0.0f;
public:
    std::list<MissionAmbientScene> AmbientScenes;
protected:
    // The costumes of the speakers who talk to the player in dialogs, sent as hints when the
    // player enters space.
    std::vector<Costume> m_DialogCostumes;

public:
    // Adds a costume that is not in the list yet.
    void AddDialogCostume(const Costume* speakerCostume);

    // "State" is read and ignored.
    void LoadTriggerSection(INIReader* reader);

    void ActivateTrigger(unsigned int triggerID);
    void DeactivateTrigger(unsigned int triggerID);
    void DispatchTriggerEvent(pub::Controller::Message eventID, const void* eventParms);
    template <pub::Controller::Message MESSAGE>
    void DispatchTriggerEvent(const typename pub::Controller::MessageRecord<MESSAGE>::Type& record)
    {
        DispatchTriggerEvent(MESSAGE, &record);
    }
    void OnPlayerSave(const pub::Controller::PlayerSaveMessage& save);
    void OnPlayerLoad(const pub::Controller::PlayerLoadMessage& load);
    void OnPopUpDialog(const pub::Controller::PopUpDialogMessage& dialog);

    // Marks the scripts with this path as finished, and ends the behaviour of the script's bar
    // character when the player is in the same room.
    void RemoveRTC(const FixedString<0x80>& path);

    // Does nothing when the ship is closer than the square root of radiusSq.
    void MovePlayer(const Vector& position, float radiusSq);

    void TickTimers(float deltaSeconds);

    // Also moves the nags of a player who enters a system, even when m_NagClamp is set.
    void DispatchNagMessage(pub::Controller::Message messageID, const void* messageParms);
};
