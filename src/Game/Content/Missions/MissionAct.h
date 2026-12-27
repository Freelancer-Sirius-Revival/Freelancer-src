// The mission trigger actions: one class per Act_* key of a mission ini [Trigger] section. Each
// object is kept in its trigger's action list; the list runs in order when the trigger's
// condition matches.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentPlayerState.h"
#include "ObjListDirective.h"
#include "Common/Costume.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "RPC/IClientArgs.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"
#include "Common/EquipDesc.h"

#include <list>
#include <vector>

class INIReader;
struct Formation;
struct CMissionScript;
enum MissionState : int;

// The value of a REP_* name, from -1 to 1; -2 for any other name.
float GetRepValueFromName(FixedString<0x40> name);

// A value that is a number or a REP_* name.
float ParseRepValue(INIReader& reader, unsigned int index);

// Base of the trigger actions.
class CAct
{
public:
    explicit CAct(CMissionScript* mission);
    virtual ~CAct();

    virtual void Parse(INIReader& reader) = 0;
    virtual void Execute() = 0;

protected:
    CMissionScript* m_Mission;
};

// Act_ActTrig: activates another trigger of the mission.
class CActActTrig : public CAct
{
public:
    explicit CActActTrig(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_TargetTriggerID;
};

// Act_ChangeState: sets the mission's desired state.
class CActChangeState : public CAct
{
public:
    explicit CActChangeState(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    MissionState m_State;
    unsigned int m_MadLibID;
};

// Act_GCSClamp: turns the GCS clamp of the space population on or off.
class CActGcsClamp : public CAct
{
public:
    explicit CActGcsClamp(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_Clamp;
};

// Act_RandomPop: turns the random space population on or off.
class CActRandomPop : public CAct
{
public:
    explicit CActRandomPop(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_Enabled;
};

// CActRandomPopSphere::m_Mode, the "on" / "off" of the script line.
enum RandomPopSphereMode
{
    RANDOM_POP_SPHERE_ON = 0,    // remove the exclusion sphere
    RANDOM_POP_SPHERE_OFF = 1    // add it
};

// Act_RandomPopSphere: adds or removes a sphere that keeps the random population out.
class CActRandomPopSphere : public CAct
{
public:
    explicit CActRandomPopSphere(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    Vector m_Center;
    float m_Radius;
    RandomPopSphereMode m_Mode;
};

// Act_RpopAttClamp: clamps the attacks of the random population.
class CActRpopAttClamp : public CAct
{
public:
    explicit CActRpopAttClamp(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_Clamp;
};

// Act_RpopTLAttacksEnabled: turns trade lane attacks by the random population on or off.
class CActRpopTlAttacksEnabled : public CAct
{
public:
    explicit CActRpopTlAttacksEnabled(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_Enabled;
};

// Act_Save: saves the player's game at a mission save point.
class CActSave : public CAct
{
public:
    explicit CActSave(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_SaveTriggerID;
    unsigned int m_SaveType;
};

// Act_SetVibeOfferBaseHack: sets a base's attitude towards the player to 1.0.
class CActSetVibeOfferBaseHack : public CAct
{
public:
    explicit CActSetVibeOfferBaseHack(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    WorldObjectID m_SolarID;
};

// Act_AdjAcct: adds an amount (negative to take) to the player's cash.
class CActAdjAcct : public CAct
{
public:
    explicit CActAdjAcct(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    int m_Amount;
};

// Act_ForceLand: lands the player on a base.
class CActForceLand : public CAct
{
public:
    explicit CActForceLand(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    UniverseBaseID m_BaseID;
};

// Act_GiveNNObjs: renumbers the mission objectives.
class CActGiveNNObjs : public CAct
{
public:
    explicit CActGiveNNObjs(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;
};

// Act_PlayNN: sends the player a neural net message.
class CActPlayNN : public CAct
{
public:
    explicit CActPlayNN(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    VoiceLineID m_MessageID;
};

// Act_PlaySoundEffect: plays a sound effect for the player.
class CActPlaySoundEffect : public CAct
{
public:
    explicit CActPlaySoundEffect(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_SoundID;
};

// Act_PobjIdle: gives the player's ship an idle directive.
class CActPobjIdle : public CAct
{
public:
    explicit CActPobjIdle(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;
};

// Act_SetOffer: sets the mission offer text.
class CActSetOffer : public CAct
{
public:
    explicit CActSetOffer(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_OfferID;
};

// Act_SetTitle: sets the mission title text.
class CActSetTitle : public CAct
{
public:
    explicit CActSetTitle(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_TitleID;
};

// Act_RevertCam: returns the player's camera from a static camera.
class CActRevertCam : public CAct
{
public:
    explicit CActRevertCam(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;
};

// Act_DebugMsg: holds a debug text that is never shown.
class CActDebugMsg : public CAct
{
public:
    explicit CActDebugMsg(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x80> m_Text;
};

// Act_DisableEnc / Act_EnableEnc: turn a [MsnRandEnc] encounter of the mission off / on.
class CActDisableEnc : public CAct
{
public:
    explicit CActDisableEnc(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x20> m_Encounter; // [MsnRandEnc] nickname
};

class CActEnableEnc : public CAct
{
public:
    explicit CActEnableEnc(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x20> m_Encounter;
};

// Act_DisableTradelane: shuts down a trade lane ring by draining its shields.
class CActDisableTradelane : public CAct
{
public:
    explicit CActDisableTradelane(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    WorldObjectID m_RingID;
};

// Act_DockRequest: makes the first player's ship request docking at an object.
class CActDockRequest : public CAct
{
public:
    explicit CActDockRequest(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    WorldObjectID m_TargetID;
};

// Act_EnableManeuver: allows or forbids one maneuver for the player's ship.
class CActEnableManeuver : public CAct
{
public:
    explicit CActEnableManeuver(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    int m_ManeuverID;
    bool m_Enable;
};

// Act_LockManeuvers: locks or unlocks the maneuvers of the player's ship.
class CActLockManeuvers : public CAct
{
public:
    explicit CActLockManeuvers(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_Lock;
};

// Act_HostileClamp: sets the hostile clamp of the space population.
class CActHostileClamp : public CAct
{
public:
    explicit CActHostileClamp(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_Clamp;
};

// Act_NagClamp: mutes or unmutes the comms of the mission NPCs and sets the mission's nag
// clamp.
class CActNagClamp : public CAct
{
public:
    explicit CActNagClamp(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_Clamp;
};

// Act_PlayerEnemyClamp: sets the enemy clamp range of the player's ship.
class CActPlayerEnemyClamp : public CAct
{
public:
    explicit CActPlayerEnemyClamp(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    int m_MinClamp;
    int m_MaxClamp;
};

// Act_MovePlayer: moves the player's ship to a point when it is outside the radius around it.
class CActMovePlayer : public CAct
{
public:
    explicit CActMovePlayer(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    Vector m_Position;
    float m_RadiusSq;
};

// Act_RemoveRTC: removes a real-time cutscene from the mission.
class CActRemoveRTC : public CAct
{
public:
    explicit CActRemoveRTC(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x80> m_RTCFile;
};

// Act_SetNNHidden: hides or shows a neural net objective; "all" hides every objective.
class CActSetNNHidden : public CAct
{
public:
    explicit CActSetNNHidden(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_Visible;
    unsigned int m_ObjectiveID;
};

// The keywords of Act_SetNNObj as objective state flags (MissionObjectiveState).
enum NNObjKeywordState
{
    NN_OBJ_STATE_HISTORY = OBJECTIVE_KEEP_REQUESTS | OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_STATE_NUMBERED,
    NN_OBJ_STATE_OBJECTIVE = OBJECTIVE_KEEP_REQUESTS | OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED,
    NN_OBJ_STATE_OBJECTIVE_HISTORY =
        OBJECTIVE_KEEP_REQUESTS | OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED
};

// Act_SetNNObj: makes one objective the only visible one and sets its state.
class CActSetNNObj : public CAct
{
public:
    explicit CActSetNNObj(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_ObjectiveID;
    int m_State;
};

// Act_SetNNState: sets the state of a neural net objective.
class CActSetNNState : public CAct
{
public:
    explicit CActSetNNState(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_ObjectiveID;
    NNObjectiveState m_State;
};

// Act_NNIds: shows the player a mad-lib text as an objective or history message.
class CActNNIDs : public CAct
{
public:
    explicit CActNNIDs(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    int m_TextID;
    MissionMessageType m_MessageType;
};

// Act_PlayMusic: sets the player's music tracks; no values or "no_params" cancel the music.
class CActPlayMusic : public CAct
{
public:
    explicit CActPlayMusic(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    pub::Audio::Tryptich m_Music;
    bool m_Cancel;
};

// Act_PlayerCanDock: allows or forbids the player to dock, with a list of exceptions.
class CActPlayerCanDock : public CAct
{
public:
    explicit CActPlayerCanDock(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_CanDock;
    std::vector<WorldObjectID> m_Exceptions;
};

// Act_PlayerCanTradelane: allows or forbids the player to use trade lanes, with a list of
// exceptions.
class CActPlayerCanTradelane : public CAct
{
public:
    explicit CActPlayerCanTradelane(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_CanTradelane;
    std::vector<TlrException> m_Exceptions;
};

// Act_DisableFriendlyFire: adds labels to the mission's list of labels without friendly fire.
class CActDisableFriendlyFire : public CAct
{
public:
    explicit CActDisableFriendlyFire(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    std::list<FixedString<0x30>> m_Labels;
};

// Act_SetInitialPlayerPos: sets the player's start position and orientation.
class CActSetInitialPlayerPos : public CAct
{
public:
    explicit CActSetInitialPlayerPos(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    Matrix m_Orientation;
    Vector m_Position;
};

// Act_DeactTrig: deactivates another trigger of the mission.
class CActDeactTrig : public CAct
{
public:
    explicit CActDeactTrig(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_TargetTriggerID;
};

// Act_AdjHealth: adds a delta to the relative health of every object with a label, clamped
// to 0..1.
class CActAdjHealth : public CAct
{
public:
    explicit CActAdjHealth(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_LabelID;
    float m_Delta;
};

// Act_CallThorn: runs a Thorn script on an object or at a position.
class CActCallThorn : public CAct
{
public:
    explicit CActCallThorn(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Target;
    FixedString<0x80> m_Script;
    Vector m_Position;
    RequestSpaceScriptCameraMode m_Mode;
};

// Act_Cloak: cloaks or decloaks every object with a label.
class CActCloak : public CAct
{
public:
    explicit CActCloak(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Formation; // the label of the objects
    bool m_Cloak;
};

// CActLockDock::m_Mode, the "lock" / "unlock" of the script line.
enum LockDockMode
{
    LOCK_DOCK_UNSPECIFIED = -1,
    LOCK_DOCK_UNLOCK = 0,
    LOCK_DOCK_LOCK = 1
};

// Act_LockDock: locks or unlocks a gate for the player or for everyone.
class CActLockDock : public CAct
{
public:
    explicit CActLockDock(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Target; // "Player" or "Everyone"
    FixedString<0x30> m_Gate;
    // LOCK_DOCK_UNSPECIFIED, the value for any other word, is ignored by Execute.
    LockDockMode m_Mode;
};

// Act_Destroy: destroys a labelled object, with an explosion or silently.
class CActDestroy : public CAct
{
public:
    explicit CActDestroy(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Label;
    DestroyType m_DestroyMode;
};

// Act_LightFuse: lights a fuse on a labelled object.
class CActLightFuse : public CAct
{
public:
    explicit CActLightFuse(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x40> m_Fuse;
    FixedString<0x30> m_Label;
    float m_Delay;
};

// Act_AddAmbient: starts an ambient script in a base room and records it in the mission's
// AmbientScenes.
class CActAddAmbient : public CAct
{
public:
    explicit CActAddAmbient(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x80> m_Path;
    int m_Handle;
    BaseRoomID m_RoomID;
    UniverseBaseID m_BaseID;
};

// Act_RemoveAmbient: stops an ambient script started by Act_AddAmbient.
class CActRemoveAmbient : public CAct
{
public:
    explicit CActRemoveAmbient(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x80> m_Path;
};

// Act_AddRTC: starts a real-time cutscene and adds it to the mission.
class CActAddRTC : public CAct
{
public:
    explicit CActAddRTC(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x80> m_Path;
    bool m_Repeatable;
};

// Whether the pilot of a mission NPC flees.
enum PilotFleeMode : int
{
    PILOT_NO_FLEE = 0,
    PILOT_NORMAL_FLEE = 1
};

// Act_PilotParams: sets the flee mode of a mission NPC's pilot.
class CActPilotParams : public CAct
{
public:
    explicit CActPilotParams(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    PilotFleeMode m_FleeMode;
    FixedString<0x30> m_Label;
};

// Act_PopUpDialog: shows the player a pop-up dialog.
class CActPopUpDialog : public CAct
{
public:
    explicit CActPopUpDialog(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_TitleID;
    unsigned int m_TextID;
    // POP_UP_BUTTON_* flags.
    unsigned int m_Buttons;
};

// Act_SetPriority: sets the script priority of every NPC with a label.
class CActSetPriority : public CAct
{
public:
    explicit CActSetPriority(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_LabelID;
    ScriptPriority m_Priority;
};

// CActSetFlee::m_Mode, the first keyword of the script line.
enum SetFleeMode
{
    SET_FLEE_POSITION = 0,   // SET_POS
    SET_FLEE_OBJECT = 1,     // SET_OBJ
    SET_FLEE_CLEAR = 2
};

// Act_SetFlee: sets or clears where a mission NPC flees to.
class CActSetFlee : public CAct
{
public:
    explicit CActSetFlee(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Npc;
    SetFleeMode m_Mode;
    Vector m_Position;          // with SET_FLEE_POSITION
    FixedString<0x30> m_Target;     // with SET_FLEE_OBJECT
    float m_Distance;
    bool m_Dock;
};

// Act_SetLifeTime: sets the life time of a mission NPC, or of every NPC with a label.
class CActSetLifeTime : public CAct
{
public:
    explicit CActSetLifeTime(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Label;      // an NPC's nickname, or a label
    float m_LifeTime;
};

// Act_GiveMB / Act_GiveObjList: give an NPC a [MetaBehavior] / an [ObjList] (Act_GiveObjList
// also takes the player).
class CActGiveMb : public CAct
{
public:
    explicit CActGiveMb(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Npc;
    unsigned int m_ListID;
};

class CActGiveObjList : public CAct
{
public:
    explicit CActGiveObjList(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Npc;        // an NPC's nickname, or "Player"
    unsigned int m_ListID;
};

// Act_Invulnerable: makes the player, the objects with a label or a named system object
// invulnerable or vulnerable.
class CActInvulnerable : public CAct
{
public:
    explicit CActInvulnerable(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Label;         // "Player", a label or the name of a system object
    bool m_Invulnerable;
    bool m_PlayerCanDamage;
    float m_MaxHPLoss;             // the largest loss, as a fraction of the hit points
};

// Act_MarkObj: marks or unmarks objects for the player.
class CActMarkObj : public CAct
{
public:
    explicit CActMarkObj(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Label;
    MarkObjMode m_Mode;
};

// Act_Jumper: sets whether the mission NPCs with a label are jumpers.
class CActJumper : public CAct
{
public:
    explicit CActJumper(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_LabelID;
    bool m_Jumper;
};

// Act_SendComm: sends a comm from a labelled object to another, to the player or to anyone.
class CActSendComm : public CAct
{
public:
    explicit CActSendComm(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Sender;
    FixedString<0x30> m_Receiver;  // a label, "Player" or "anyone"
    VoiceLineID m_TextID;
    Costume m_SpeakerCostume;
    VoiceProfileID m_VoiceID;
    unsigned int m_CaptionIDs;
    int m_Duration;            // seconds, 1 to 10, or -1 for the default
};

// Act_EtherComm: sends a comm without a sender object to a labelled ship.
class CActEtherComm : public CAct
{
public:
    explicit CActEtherComm(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Receiver;
    Costume m_SpeakerCostume;
    VoiceProfileID m_VoiceID;
    unsigned int m_CaptionIDs;
    VoiceLineID m_TextID;
    int m_Duration;            // seconds, 1 to 10, or -1 for the default
};

// Act_SetOrient: turns a labelled object to a new orientation in place.
class CActSetOrient : public CAct
{
public:
    explicit CActSetOrient(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Label;
    Quaternion m_Orientation;   // not normalized
};

// Act_RelocateForm / Act_RelocateShip: move the formation of a mission NPC / a labelled object
// to a new placement.
class CActRelocateForm : public CAct
{
public:
    explicit CActRelocateForm(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Label;
    Transform m_Placement;
};

class CActRelocateShip : public CAct
{
public:
    explicit CActRelocateShip(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Label;
    Transform m_Placement;
};

// Act_RemoveCargo: removes a mission loot item from the player's cargo.
class CActRemoveCargo : public CAct
{
public:
    explicit CActRemoveCargo(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Loot;      // [MsnLoot] nickname
    int m_Count;
};

// Act_RepChangeRequest: arms the mission's reputation pop-up for a system and a list of
// reputation groups.
class CActRepChangeRequest : public CAct
{
public:
    explicit CActRepChangeRequest(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    bool m_Shown;                        // always false
    bool m_Armed;
    StarSystemID m_SystemID;
    std::vector<ReputationGroupID> m_Groups;  // unique
};

// Act_StaticCam: puts the player's camera at a fixed placement and starts the cutscene clamps.
class CActStaticCam : public CAct
{
public:
    explicit CActStaticCam(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    Transform m_Camera;
    float m_Fov;
    float m_Aspect;
};

// Act_NNPath: points the player's neural net path at a position or a named system object.
class CActNNPath : public CAct
{
public:
    explicit CActNNPath(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    Vector m_Position;         // the given position, or that of the system object m_Label
    FixedString<0x30> m_Label;
    StarSystemID m_SystemID;
    int m_TravelIDs;
    int m_TargetIDs;
};

// Act_PlayerForm: puts the player's ship and a mission NPC into a formation.
class CActPlayerForm : public CAct
{
public:
    explicit CActPlayerForm(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Npc;
    Formation* m_Formation;   // null when the formation does not exist
};

// Act_SetRep: sets the reputation of the player or of a labelled object towards a faction.
class CActSetRep : public CAct
{
public:
    explicit CActSetRep(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Label;     // a label, or "Player"
    FixedString<0x30> m_Faction;
    ReputationGroupID m_GroupID;
    float m_Value;
};

// Act_SetShipAndLoadout: gives the player a new ship and loadout.
class CActSetShipAndLoadout : public CAct
{
public:
    explicit CActSetShipAndLoadout(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x20> m_LoadoutName;
    FixedString<0x20> m_ShipName;
    EquipDescVector m_Loadout;
    GameArchetypeID m_ShipArchID;
};

// Act_SetVibe: sets the attitude between two labelled objects.
class CActSetVibe : public CAct
{
public:
    explicit CActSetVibe(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_LabelA;
    FixedString<0x30> m_LabelB;
    float m_Lo;
    float m_Hi;
};

// Act_SetVibeLbl: set attitudes from one label towards another, skipping solar-to-solar pairs.
class CActSetVibeLbl : public CAct
{
public:
    explicit CActSetVibeLbl(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_LabelA;
    unsigned int m_LabelB;
    float m_Lo;
    float m_Hi;
};

// Act_SetVibeLblToShip: sets the attitude of every object with a label towards a labelled
// ship.
class CActSetVibeLblToShip : public CAct
{
public:
    explicit CActSetVibeLblToShip(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_LabelID;
    FixedString<0x30> m_Ship;
    float m_Lo;
    float m_Hi;
};

// Act_SetVibeShipToLbl: sets the attitude of a labelled ship towards every object with a
// label.
class CActSetVibeShipToLbl : public CAct
{
public:
    explicit CActSetVibeShipToLbl(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Ship;
    unsigned int m_LabelID;
    float m_Lo;
    float m_Hi;
};

// Act_SpawnShip: spawns a [MsnShip] / [MsnFormation] record, optionally at a new placement
// and with other objectives.
class CActSpawnShip : public CAct
{
public:
    explicit CActSpawnShip(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Name;        // [MsnShip] or [MsnFormation] nickname
    Transform m_Placement;
    bool m_Position;            // the line gives a position
    bool m_Orientation;          // the line gives an orientation
    unsigned int m_ObjList;      // replaces the first ship's init_objectives
};

// CActSpawnShipRel::m_Mode, the fourth value of the script line.
enum SpawnRelMode
{
    SPAWN_REL_UNSPECIFIED = -1,
    SPAWN_REL_POINT = 0,         // 2500 units from the object towards the offset point
    SPAWN_REL_DIRECTIONAL = 1,   // at an offset in world axes
    SPAWN_REL_RELATIVE = 2       // at an offset in the object's axes
};

// Act_SpawnShipRel: spawns a ship placed relative to a labelled object.
class CActSpawnShipRel : public CAct
{
public:
    explicit CActSpawnShipRel(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Name;        // a ship, [MsnShip] or [MsnFormation] nickname
    FixedString<0x30> m_RelObj;
    FixedString<0x30> m_NewNickname;
    Transform m_Offset;         // only the translation is used
    SpawnRelMode m_Mode;
    bool m_Rename;
    unsigned int m_ObjList;
    float m_Heading;             // degrees about Y; negative for none
};

// Act_SpawnSolar / Act_SpawnFormation / Act_SpawnLoot: spawn a [MsnSolar], a [MsnShip] /
// [MsnFormation] or a [MsnLoot] record, optionally at a new placement.
class CActSpawnSolar : public CAct
{
public:
    explicit CActSpawnSolar(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Name;
    Transform m_Placement;
    bool m_Position;             // the line gives a position
    bool m_Orientation;          // the line gives an orientation
};

class CActSpawnFormation : public CAct
{
public:
    explicit CActSpawnFormation(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Name;
    Transform m_Placement;
    bool m_Position;
    bool m_Orientation;
};

class CActSpawnLoot : public CAct
{
public:
    explicit CActSpawnLoot(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    FixedString<0x30> m_Name;
    Transform m_Placement;
    bool m_Position;
    bool m_Orientation;
};

// Act_StartDialog: starts a mission dialog, optionally after a delay.
class CActStartDialog : public CAct
{
public:
    explicit CActStartDialog(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    void Execute() override;

private:
    unsigned int m_DialogID;
    int m_DelaySeconds;           // seconds, 1 to 10, or -1
    // The next Execute waits m_DelaySeconds instead of starting the dialog.
    bool m_DelayPending;
};
