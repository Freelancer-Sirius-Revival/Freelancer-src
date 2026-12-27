// The nags of a mission, comms that remind the player of a task, and the actions Act_Nag* that
// create and remove them.
//
// Retail: Content.dll.

#pragma once

#include "MissionAct.h"
#include "Server/Controller.h"

#include <vector>

struct MsnNpc;

// A source of nag lines. It gets the messages listed in MessageIDs until Done is set.
class CMissionNag
{
public:
    CMissionNag();
    virtual ~CMissionNag();

    virtual bool HandleMessage(pub::Controller::Message messageID, void const* messageParms) = 0;
    virtual void Say(char const* name);

    // SpeakerCostume points into npc, which must live as long as the nag.
    void FillSpeaker(CMissionScript const* mission, MsnNpc const* npc);


    WorldObjectID SpeakerID;          // 0 for none

    GameClientID PlayerID;

    StarSystemID SystemID;

    Costume const* SpeakerCostume;    // null without an [NPC] record
    VoiceProfileID VoiceID;           // 0 for none
    VoiceLineID LineID;               // of the last line sent
    unsigned int SpeakerNameID;       // IDS_BLANK for none

    bool Done;                       // the dispatcher deletes the nag
    std::vector<pub::Controller::Message> MessageIDs;
};

// Greet nag: message LAUNCH_COMPLETE.
class CMissionNagGreet : public CMissionNag
{
public:
    CMissionNagGreet();
    bool HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;
};

// Distance nag: messages HEARTBEAT, COMM_COMPLETE, TIMER_EXPIRED, TRADELANE_ENTER,
// DOCK_COMPLETE and DOCK_EVENT.
class CMissionNagDist : public CMissionNag
{
public:
    CMissionNagDist();
    bool HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;
    void Say(char const* name) override;
    // Counts one nag; the last one fails the mission.
    virtual bool CountDown();

    void FetchTargetPosition(Matrix& orientation) { pub::SpaceObj::GetLocation(TargetID, Position, orientation); }


private:
    void StartTimer();
    // Follows the target and starts the timer when the player is farther away than Distance.
    void OnHeartbeat(CContentPlayerState const* player);
    // The result of CountDown when the line of this nag has ended.
    bool OnCommComplete(pub::Controller::CommCompleteMessage const& done);
    void OnTimerExpired(pub::Controller::TimerExpired const& timer, CSystemInfo* system,
                        CContentPlayerState const* player);
    // The line depends on the kind of the target. A ship that is in combat or out of combat
    // against NagInCombat and NagOutOfCombat gets no line, and the timer stops.
    void SayTargetLine(CSystemInfo* system);
    void OnDockComplete(pub::Controller::DockCompleteMessage const& docked,
                        WorldObjectID playerShipID);
    void OnTradelaneEnter(pub::Controller::TradelaneMessage const& lane,
                          WorldObjectID playerShipID);
    void OnDockEvent(pub::Controller::DockEventMessage const& dock, WorldObjectID playerShipID);

public:
    CMissionScript* Mission;
    WorldObjectID TargetID;           // 0 for a fixed position
    float Distance;
    unsigned int FailMadLibID;
    Vector Position;
    Vector LastPosition;              // the player's position at the last check
    float Threshold;                  // progress expected until the next check
    bool PositionMode;               // Say uses the position lines
    bool NagInCombat;
    bool NagOutOfCombat;
    bool LeavingArea;                // Say uses "nag_leaving_mission_area"
    unsigned int TimerID;
    bool Armed;
    int NagsLeft;
};

// Act_NagGreet: adds a greet nag.
class CActNagGreet : public CAct
{
public:
    explicit CActNagGreet(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_NagID;
    FixedString<0x30> m_Speaker;
};

// Act_NagDistLeaving: adds a distance nag, replacing one with the same id.
class CActNagDistLeaving : public CAct
{
public:
    explicit CActNagDistLeaving(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_NagID;
    FixedString<0x30> m_Speaker;
    FixedString<0x30> m_Target;           // a label, or "position"
    Vector m_Position;                // with "position"
    bool m_HasPosition;
    float m_Distance;
    unsigned int m_FailMadLibID;
    bool m_NagInCombat;
    bool m_NagOutOfCombat;
};

// Act_NagDistTowards: adds a distance nag, replacing one with the same id.
class CActNagDistTowards : public CAct
{
public:
    explicit CActNagDistTowards(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_NagID;
    FixedString<0x30> m_Speaker;
    FixedString<0x30> m_Target;           // with the "OBJ" form
    float m_Distance;
    unsigned int m_FailMadLibID;
    Vector m_Position;                // with the "POS" form
    bool m_NagInCombat;
    bool m_NagOutOfCombat;
};

// Act_NagOff: removes a nag.
class CActNagOff : public CAct
{
public:
    explicit CActNagOff(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_NagID;
};
