// The random mission controllers: CRandomMissionObject, their base, and CDestroyMission, the
// "DestroyMission" controller. A random mission is a CMissionObject and a state machine group.
//
// Retail: Content.dll.

#pragma once

#include "Missions/MissionObject.h"
#include "RandomMission.h"
#include "RandomMissionDB.h"
#include "Common/StateMachine.h"

#include <map>
#include <string>
#include <vector>

struct CContentPlayerState;
struct CRandomMissionData;
struct CSystemInfo;

class CRandomMissionObject : public CMissionObject, public CStateMachineGroup
{
public:
    CRandomMissionObject(ContentControllerID controllerID, CRandomMissionData* data);
    ~CRandomMissionObject() override;

    CMissionPlayer* GetOrCreatePlayer(GameClientID playerID) override;
    // Takes the players of the new player's group.
    void SetPlayer(GameClientID playerID) override;
    // Passes the message to the state machines.
    void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms) override;
    void OnMissionSucceed() override;

    virtual std::vector<CContentPlayerState*>* GetPlayerStates();
    virtual std::map<GameClientID, CContentPlayerState*>* GetPlayerStateMap();
    // The three Update functions return true when an objective has changed.
    // The number of lives left.
    virtual bool UpdatePlayerCountObjective(CMissionPlayer* player);
    virtual int DecrementPlayerCount();
    virtual int IncrementPlayerCount();
    virtual int GetPlayerCount() const;
    // Leaving the group counts as an abort.
    virtual void FailMission(RmFailReason reason);
    // A player who leaves a won mission gets no reward, but also no failure.
    virtual void RemoveMissionPlayer(GameClientID playerID, RmFailReason reason);
    // From the last goal on. The mission can then no longer fail.
    virtual bool IsWon() const = 0;
    virtual void RefreshAllObjectives();
    // Sends the objectives only when one has changed.
    virtual void RefreshObjectives(GameClientID playerID);
    // The "launch to space" objective of a docked player.
    virtual bool UpdateDockedObjective(CMissionPlayer* player);
    // The path to the mission's system.
    virtual bool UpdatePathObjectives(CMissionPlayer* player);
    // Each player name and faction counts once unless force is set.
    virtual void ChangePlayerReputation(GameClientID playerID, ReputationGroupID group, float delta,
                                        bool force, bool empathy);
    virtual void ChangePlayerReputationAlways(GameClientID playerID, ReputationGroupID group,
                                              float delta);
    virtual void ChangeGroupReputation(ReputationGroupID group, float delta, bool empathy);
    virtual void ChangeGroupReputationAlways(ReputationGroupID group, float delta);

protected:
    // Handles the controller messages.
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    void UpdatePlayerSystemFlags(GameClientID playerID, StarSystemID systemID);
    // After a load.
    void RejoinPlayer(GameClientID playerID);
    // ABORT_MISSION.
    void OnPlayerLeftGroup(GameClientID playerID);
    void AddGroupMember(GameClientID playerID);
    // Whether the player's reputation with the group was changed before. Also true for a player
    // whose name comes later.
    bool HasReputationEntry(GameClientID playerID, ReputationGroupID group);
    // Adds a life for each new name, up to 8.
    void AddPlayerName(std::wstring const& name);

    // Player name and faction of the changes made so far.
    std::multimap<std::wstring, ReputationGroupID> m_ReputationChanges;
    RefHandle<CRandomMissionData> m_Data;
    // In group order; in id order once a player has left or loaded.
    std::vector<CContentPlayerState*> m_PlayerStates;
    // By player id.
    std::map<GameClientID, CContentPlayerState*> m_PlayerStateMap;
    // The lives of the group.
    int m_PlayerCount = 0;
    // Everybody who was in the mission.
    std::vector<std::wstring> m_PlayerNames;
    // Seconds since the start; -1 once FlagTime of the mission is over.
    float m_ElapsedTime = 0.0f;
    // Set by CDestroyMission.
    RmFailReason m_FailReason = RM_FAIL_UNKNOWN_0;
};

enum DestroyMissionState
{
    DM_STATE_BRIEF = 0,       // shows the title
    DM_STATE_LAUNCH = 1,      // creates the machines and starts the first one
    DM_STATE_RUNNING = 2,
    DM_STATE_SUCCEEDED = 3,
    DM_STATE_FAILED = 4,
};

class CDestroyMission : public CRandomMissionObject
{
public:
    CDestroyMission(ContentControllerID controllerID, CRandomMissionData* data);
    ~CDestroyMission() override;

    // The system of the first running machine, else the destination system.
    StarSystemID GetTargetSystemID() override;
    ConnectionType GetJumpPreference() const override;
    // A mission goes on when a player dies.
    bool FailOnPlayerDeath() override;
    void EndMission() override;
    void OnMissionSucceed() override;
    void FailMission(RmFailReason reason) override;
    void RemoveMissionPlayer(GameClientID playerID, RmFailReason reason) override;
    bool IsWon() const override;
    // 1 for an unknown reason.
    virtual unsigned int GetReasonIDs(RmFailReason reason) const;

protected:
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    bool HandleAnyState(CSMEventData const* event);
    void HandleControllerEvent(CSMControllerEvent const* controller);
    // Writes [RandomMission], unless the running machine cannot be saved.
    void OnPlayerSave(pub::Controller::PlayerSaveMessage const& save);
    // Shows the title for a moment.
    bool HandleBrief(CSMEventData const* event);
    // Waits for the machines to succeed or to fail.
    bool HandleRunning(CSMEventData const* event);

    // One machine per offer.
    void CreateRuntimeMachines();
    // Moves the first pending machine to the starting ones and tells it to start.
    void StartNextMachine();

    CSystemInfo* m_DestSystem = nullptr;
    MissionObjectiveList m_Objectives;
    std::vector<unsigned int> m_PendingMachines;          // not started yet
    std::vector<unsigned int> m_StartingMachines;         // told to start
    std::vector<unsigned int> m_RunningMachines;
};
