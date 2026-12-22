// GFScriptSequence, which plays scripts one after another, and CGFScriptManager, which holds all
// sequences.
//
// Retail: freelancer.exe, Client\Gf\ScriptSequence.cpp.

#pragma once

#include "Script.h"
#include "Common/FmtStr.h"
#include "Common/ScriptBehavior.h"
#include "Server/Controller.h"

#include <deque>

enum OfferAnswer : int;

// A script of a sequence.
struct GFScriptEntry
{
    GFScriptEntry();
    ~GFScriptEntry();
    GFScriptEntry(GFScriptEntry const&) = delete;
    GFScriptEntry& operator=(GFScriptEntry const&) = delete;

    // Creates the script object. A second call loads the file again.
    GFScript* Create(CRoomRuntime* room, GFScriptSequence* seq);

    GFScript* Script;
    IScriptEngine* Engine;
    char* ScriptFile;        // malloc'd
    Csys Frame;
    ScriptEntryKind Kind;
};

struct GFScriptSequence
{
    GFScriptSequence();
    // Stops the sequence and deletes its props and characters.
    ~GFScriptSequence();

    void SetName(char const* name);
    // Loads the script from file when scriptEngine is null. Takes the ownership of scriptEngine.
    void AddScript(char const* file, ScriptEntryKind kind, Csys const* frame, IScriptEngine* scriptEngine);
    // What a SCRIPT_ENTRY_OFFER or SCRIPT_ENTRY_INFO entry shows, and the offer that the player
    // answers.
    void SetDialog(CharacterDialogType offerType, int offerID, pub::Controller::MissionOfferKind offerKind,
                   FmtStr const& dialogName, FmtStr const& dialogDescription);
    void Play();
    void StartEntry(int index);
    // Saves the camera of the room, loads the animations and fades out the background sounds.
    void Setup();
    // Restores the room unless the sequence moves the player to another location. param1 goes to
    // the callback.
    void StopPlayback(bool param1);
    // The server has answered a group offer.
    void OnMissionOfferAnswered();
    static void __cdecl OnOfferAnswer(void* context, OfferAnswer answer);
    static void __cdecl OnInfoDialogClosed(void* context, OfferAnswer answer);
    // The sequence deletes the prop. A null propName is "".
    void AddProp(CObjectProp* prop, char const* propName);
    void ClearProps();
    // Finds the prop by its engine instance.
    void SetPropDetached(InstanceIndex instance, bool detached);
    // The sequence deletes the character. A null charName is "".
    void AddCharacter(CCharacterObject* character, char const* charName);
    // Ignores case. Null when there is none.
    CCharacterObject* FindCharacter(char const* charName) const;
    // Returns true when the sequence has ended.
    bool Update(int ms);
    void RestartCurrent();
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
    // A null objName is "".
    void AddMirror(CCharacterObject* object, char const* objName) { m_Mirror.Add(object, objName); }

private:
    friend class CGFScriptManager;

    bool OfferHasOnlyAcceptBranch() const;
    void ShowOfferDialog(bool singleButton);
    void CloseDialog(CNNOfferDialog*& dialog, bool& shown);
    int FindNextBranchEntry(ScriptEntryKind branch) const;
    // The entry after the current one. The current one again while the player or the server has not
    // answered.
    int NextEntryIndex() const;

    ScriptBindMode m_BindMode;
    bool m_Loop;
    bool m_OwnScript;               // a character's own script
    bool m_Letterbox;               // black bars, no cursor, no hotspots
    bool m_Fade;                    // fade to black at the end of each script
    bool m_ApplySpatial;
    bool m_RestoreCamera;           // when the sequence stops
    bool m_DuckAmbient;             // fade out the ambient sound of the room
    bool m_DuckMusic;               // fade out the music of the room
    // The audio fade applies to the sounds of the scripts. A flag of the original for a fixed fade
    // rate (-20 dB at 2.5 dB per second) is left out, because nothing sets it.
    bool m_SoundsUseFade;
    bool m_RestorePlayer;           // restore the player's pose when the sequence stops
    bool m_HoldTime;                // hold the time of the game when a script starts
    int m_Priority;                  // of the cameras
    bool m_PropsToRoom;
    // The player can skip the sequence. [Cinematics] escape_skips_all allows it for all.
    bool m_Skippable;
    // The option skip_transition_scripts skips the sequence. Set for scripts on entering a room,
    // launching and dealers.
    bool m_Transition;
    // Called with m_CallbackContext, m_CallbackB and the argument of StopPlayback.
    StopCallback m_Callback;
    void* m_CallbackContext;
    void* m_CallbackB;
    // When not 0, the server is told that this script has ended.
    unsigned m_RTCID;
    unsigned m_Location;             // where the player goes at the end, 0 = nowhere
    bool m_Stopped;
    bool m_Playing;
    bool m_Skip;                    // run through the remaining scripts
    // References of other scripts can use the entities.
    bool m_Findable;
    bool m_PlayerSaved;             // the members below are set
    Csys m_PlayerCsys;
    float m_PlayerFloorHeight;
    void* m_PlayerDeformInstance;
    CCharacterObject* m_PlayerCharacter;
    float m_CameraPos[3];            // the camera of the room before the sequence
    float m_CameraOrient[9];
    float m_CameraHalfFovX;
    float m_CameraZNear;
    float m_CameraZFar;
    bool m_HasAmbient;              // a script plays its own ambient sound
    bool m_HasMusic;                // a script plays its own music
    CRoomRuntime* m_Room;
    std::deque<GFScriptEntry> m_Entries;
    int m_Current;                   // -1 = none
    bool m_Active;
    CharacterDialogType m_OfferType;
    int m_OfferID;
    pub::Controller::MissionOfferKind m_OfferKind;
    FmtStr m_DialogName;            // text of the offer
    FmtStr m_DialogDescription;            // text of a rumor or an info dialog
    bool m_OfferShown;              // the dialog is open
    bool m_OfferAnswered;           // by this player
    bool m_OfferAccepted;
    CNNOfferDialog* m_OfferDialog;
    bool m_InfoShown;               // the dialog is open
    bool m_InfoClosed;
    CNNOfferDialog* m_InfoDialog;
    GFMirrorDatabase m_Mirror;
    char* m_Name;
    std::list<Character> m_Characters;
    std::list<Prop> m_Props;

private:
    GFScriptSequence(GFScriptSequence const&) = delete;
    GFScriptSequence& operator=(GFScriptSequence const&) = delete;
};

// All sequences. The event USER_CANCEL skips them.
class CGFScriptManager : public CEventHandler
{
public:
    CGFScriptManager() = default;
    // Deletes the sequences.
    ~CGFScriptManager();

    GFScriptSequence* CreateSequence(CRoomRuntime* room, bool findable);
    // Advances the sequences, deletes those that have ended and applies the audio fade.
    void Update(int ms);
    void DrawEffects(CRoomRuntime* room, ICamera* camera);
    // Looks in the current scripts of the findable sequences. Ignores references. Null when there
    // is none.
    CThornComponent* FindCreatedEntity(ThornEntityType type, char const* entityName);
    // USER_CANCEL skips the sequences with black bars and shortens or closes the arrival text.
    // Returns true when there is such a sequence.
    bool OnEvent(unsigned msgID) override;
    // False when a sequence with black bars is not skippable.
    bool CanSkipAll() const;
    // Does nothing when sequence is not in the list.
    void DestroySequence(GFScriptSequence* sequence);
    void DestroyAll();
    void RegisterEvents();
    // Deletes all sequences.
    void Shutdown();

private:
    std::list<GFScriptSequence*> m_Sequences;
};

extern CGFScriptManager g_GFScriptManager;

// Whether the option skip_transition_scripts is on.
bool GFScriptSequenceSkipLatch();
// Callback of the option; a value below 0.5 skips the scripts.
void GFScriptSequenceSetSkipOption(float value);
