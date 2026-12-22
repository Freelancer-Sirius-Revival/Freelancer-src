// Declarations of the Gf script sequence: GFScriptEntry (one script slot), GFScriptSequence
// (scripts played one after another), CGFScriptManager (the list of live sequences) and the
// skip-transition option latch.
//
// Implemented in ScriptSequence.cpp; GFScript is declared in Script.h.
//
// Retail: freelancer.exe, Client\Gf\ScriptSequence.cpp.

#pragma once

#include "Script.h"
#include "Common/FmtStr.h"
#include "Common/ScriptBehavior.h"
#include "Server/Controller.h"

#include <deque>

enum OfferAnswer : int;

// One script slot of a sequence.
struct GFScriptEntry
{
    GFScriptEntry();
    ~GFScriptEntry();
    GFScriptEntry(GFScriptEntry const&) = delete;
    GFScriptEntry& operator=(GFScriptEntry const&) = delete;

    // A new Script bound to room / seq, framed by Frame. A
    // second run reloads the engine from the file first.
    GFScript* Create(CRoomRuntime* room, GFScriptSequence* seq);

    GFScript* Script;
    IScriptEngine* Engine;
    char* ScriptFile;        // malloc'd
    Csys Frame;
    ScriptEntryKind Kind;    // read by GFScriptSequence::NextEntryIndex
};

struct GFScriptSequence
{
    GFScriptSequence();
    // Stopped first unless already (StopPlayback(true)); entries, names, the pending object,
    // props and characters deleted.
    ~GFScriptSequence();

    // m_Name = malloc copy of name.
    void SetName(char const* name);
    // Append a script: file, kind, frame; the engine loaded from the file when none is given.
    void AddScript(char const* file, ScriptEntryKind kind, Csys const* frame, IScriptEngine* scriptEngine);
    // m_OfferType, m_OfferID, m_OfferKind and the two text blocks.
    void SetDialog(CharacterDialogType offerType, int offerID, pub::Controller::MissionOfferKind offerKind,
                   FmtStr const& dialogName, FmtStr const& dialogDescription);
    // Play: the setup (Setup), the first script, active.
    void Play();
    // Start entry index.
    void StartEntry(int index);
    // The room camera saved, the scripts' animations / audio flags gathered.
    void Setup();
    // Restore the room only when staying there. Release animations before the stop callback.
    void StopPlayback(bool param1);
    // A group offer can stay open after the local player accepts it.
    void OnMissionOfferAnswered();
    static void __cdecl OnOfferAnswer(void* context, OfferAnswer answer);
    static void __cdecl OnInfoDialogClosed(void* context, OfferAnswer answer);
    // Append {prop, propName}.
    void AddProp(CObjectProp* prop, char const* propName);
    // Every prop deleted, the list emptied.
    void ClearProps();
    // The first prop of m_Props whose engine instance is instance gets detached
    // (CObjectProp::SetDetached); none, nothing.
    void SetPropDetached(InstanceIndex instance, bool detached);
    // Append {character, charName}.
    void AddCharacter(CCharacterObject* character, char const* charName);
    // The first character named charName (stricmp), or null
    // (null for a null name).
    CCharacterObject* FindCharacter(char const* charName) const;
    // Advance by ms and return true once the sequence is done.
    bool Update(int ms);
    // The current script restarted (GFScript::Restart), playing again.
    void RestartCurrent();
    // While playing, GFScript::Advance on the current script.
    void AdvanceCurrent(float scale);

    struct Prop
    {
        CObjectProp* Prop;
        std::string Name;
    };
    struct Character
    {
        CCharacterObject* Character;
        std::string Name;
    };

    typedef void(__cdecl* StopCallback)(void* context, void* param2, bool param3);

    void SetBindMode(ScriptBindMode bindMode) { m_BindMode = bindMode; }
    void SetLoop(bool loop) { m_Loop = loop; }
    void SetOwnScript(bool ownScript) { m_OwnScript = ownScript; }
    void SetLetterbox(bool letterbox) { m_Letterbox = letterbox; }
    void SetFade(bool fade) { m_Fade = fade; }
    void SetApplySpatial(bool applySpatial) { m_ApplySpatial = applySpatial; }
    void SetRestoreCamera(bool restoreCamera) { m_RestoreCamera = restoreCamera; }
    void SetDuckAmbient(bool duckAmbient) { m_DuckAmbient = duckAmbient; }
    void SetDuckMusic(bool duckMusic) { m_DuckMusic = duckMusic; }
    void SetSoundsUseFade(bool soundsUseFade) { m_SoundsUseFade = soundsUseFade; }
    void SetRestorePlayer(bool restorePlayer) { m_RestorePlayer = restorePlayer; }
    void SetHoldTime(bool holdTime) { m_HoldTime = holdTime; }
    void SetPriority(int priority) { m_Priority = priority; }
    void SetPropsToRoom(bool propsToRoom) { m_PropsToRoom = propsToRoom; }
    void SetSkippable(bool skippable) { m_Skippable = skippable; }
    void SetTransition(bool transition) { m_Transition = transition; }
    void SetCallback(StopCallback callback) { m_Callback = callback; }
    void SetCallbackContext(void* callbackA) { m_CallbackContext = callbackA; }
    void SetCallbackB(void* callbackB) { m_CallbackB = callbackB; }
    void SetRTCID(unsigned rtcID) { m_RTCID = rtcID; }
    void SetLocation(unsigned location) { m_Location = location; }
    // {Object, Name} appended to the mirror database (a null Name is "").
    void AddMirror(CCharacterObject* object, char const* objName) { m_Mirror.Add(object, objName); }

private:
    // The manager creates, walks and skips its sequences.
    friend class CGFScriptManager;

    bool OfferHasOnlyAcceptBranch() const;
    void ShowOfferDialog(bool singleButton);
    void CloseDialog(CNNOfferDialog*& dialog, bool& shown);
    int FindNextBranchEntry(ScriptEntryKind branch) const;
    // Repeat the current entry while waiting for a choice or the server's reply.
    int NextEntryIndex() const;

    ScriptBindMode m_BindMode;       // -> GFScript::m_BindMode
    bool m_Loop;                    // -> GFScript::m_Loop
    bool m_OwnScript;               // a character's own script -> GFScript::m_OwnScript
    bool m_Letterbox;               // letterbox / cursor / hotspot lock around playback
    bool m_Fade;                    // -> GFScript::m_Fade
    bool m_ApplySpatial;            // -> GFScript::m_ApplySpatial
    bool m_RestoreCamera;           // the room camera restored at the stop
    bool m_DuckAmbient;             // the room ambience faded out while playing
    bool m_DuckMusic;               // the room music faded out while playing
    // Feature of the original that nothing switches on: a flag for a fixed ducking rate (-20 dB
    // at 2.5 dB per second).
    // -> GFScript::m_SoundsUseFade; CGFScriptManager::Update refreshes the sounds only when set.
    bool m_SoundsUseFade;
    bool m_RestorePlayer;           // the player character's pose restored at the stop
    bool m_HoldTime;                // HoldGameflowTime at each script start
    int m_Priority;                  // -> GFScript::m_Priority
    bool m_PropsToRoom;             // -> GFScript::m_PropsToRoom
    // OnEvent(USER_CANCEL) sets m_Skip only when this is set, unless [Cinematics]
    // escape_skips_all is on; CanSkipAll is false for a letterboxed sequence with it clear.
    bool m_Skippable;
    // Set for room-entry, launch and dealer scripts; with the skip_transition_scripts option
    // (GFScriptSequenceSkipLatch) StartEntry starts such a skippable sequence skipped.
    bool m_Transition;
    // Called at the stop with (m_CallbackContext, m_CallbackB, param1).
    StopCallback m_Callback;
    void* m_CallbackContext;
    void* m_CallbackB;
    // Non-zero: IServer::RTCDone(session, it) at the stop; the character behavior's RTCID.
    unsigned m_RTCID;
    unsigned m_Location;             // the location to move to at the stop, 0 = none
    bool m_Stopped;                 // set until Setup, set again after StopPlayback
    bool m_Playing;                 // Play / RestartCurrent
    bool m_Skip;                    // run the current script out
    // CreateSequence's flag; FindCreatedEntity searches only these.
    bool m_Findable;
    bool m_PlayerSaved;             // the player character's pose below was saved
    Csys m_PlayerCsys;               // GFScript::m_PlayerCsys
    float m_PlayerFloorHeight;       // GFScript::m_PlayerFloorHeight
    void* m_PlayerDeformInstance;    // GFScript::m_PlayerDeformInstance
    CCharacterObject* m_PlayerCharacter; // GFScript::m_PlayerCharacter
    float m_CameraPos[3];            // the room camera at Setup
    float m_CameraOrient[9];
    float m_CameraHalfFovX;
    float m_CameraZNear;
    float m_CameraZFar;
    bool m_HasAmbient;              // a script plays BackgroundAmbient
    bool m_HasMusic;                // a script plays BackgroundMusic
    CRoomRuntime* m_Room;
    std::deque<GFScriptEntry> m_Entries;
    int m_Current;                   // -1 = none
    bool m_Active;
    // SetDialog's first argument, from the behavior: picks the CNNOfferDialog
    // type and text (ShowOfferDialog); a mission is the multiplayer group offer (OnOfferAnswer /
    // NextEntryIndex).
    CharacterDialogType m_OfferType;
    int m_OfferID;                   // IServer::MissionResponse offer id (OnOfferAnswer)
    pub::Controller::MissionOfferKind m_OfferKind;
    FmtStr m_DialogName;            // the offer text of a bribe, a mission, an info offer
    FmtStr m_DialogDescription;            // the offer text of a rumor; the info text (info entry)
    bool m_OfferShown;              // the kind-1 CNNOfferDialog is up
    bool m_OfferAnswered;           // the local player has made a choice
    bool m_OfferAccepted;           // the answer was Accept
    CNNOfferDialog* m_OfferDialog;    // ShowOfferDialog's "ScriptSequence_OfferDialog"
    bool m_InfoShown;               // the kind-4 CNNOfferDialog is up
    bool m_InfoClosed;              // OnInfoDialogClosed ran
    CNNOfferDialog* m_InfoDialog;     // "ScriptSequence_InfoDialog" (StartEntry kind 4)
    GFMirrorDatabase m_Mirror;
    char* m_Name;
    std::list<Character> m_Characters;
    std::list<Prop> m_Props;

private:
    GFScriptSequence(GFScriptSequence const&) = delete;
    GFScriptSequence& operator=(GFScriptSequence const&) = delete;
};

// The live script sequences. Its event handler takes USER_CANCEL.
class CGFScriptManager : public CEventHandler
{
public:
    // The CEventHandler base, the empty list.
    CGFScriptManager() = default;
    // Every sequence still listed deleted, then the list and the CEventHandler base.
    ~CGFScriptManager();

    // A new sequence for room without entries, appended.
    GFScriptSequence* CreateSequence(CRoomRuntime* room, bool findable);
    // Every sequence advanced (the finished ones deleted), then the Gf fade advanced by
    // ms * 0.001 and, when it moved, RefreshSound on every spawned object of the current script
    // of each sequence with m_SoundsUseFade.
    void Update(int ms);
    // GFScript::DrawEffects on the current script of every playing sequence of room.
    void DrawEffects(CRoomRuntime* room, ICamera* camera);
    // The first created (not reference) entity of type named entityName among the current
    // scripts of the findable sequences, or null.
    CThornComponent* FindCreatedEntity(ThornEntityType type, char const* entityName);
    // USER_CANCEL: every letterboxed sequence is marked to skip (when playing and m_Skippable),
    // and NNArrivalTextHurry runs when there was one; true then.
    bool OnEvent(unsigned msgID) override;
    // False while a letterboxed sequence without m_Skippable exists.
    bool CanSkipAll() const;
    // Sequence deleted and taken out, if listed.
    void DestroySequence(GFScriptSequence* sequence);
    // Every sequence deleted.
    void DestroyAll();
    // Register USER_CANCEL.
    void RegisterEvents();
    // Every sequence deleted, USER_CANCEL unregistered.
    void Shutdown();

private:
    std::list<GFScriptSequence*> m_Sequences;
};

extern CGFScriptManager g_GFScriptManager;

// The skip latch, set by the option callback GFScriptSequenceSetSkipOption (value < 0.5). Read
// by GFScriptSequence::StartEntry.
bool GFScriptSequenceSkipLatch();
// The skip_transition_scripts option callback: latch = value < 0.5 (a NaN sets it too).
void GFScriptSequenceSetSkipOption(float value);
