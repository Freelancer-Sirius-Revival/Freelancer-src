// GFScriptSequence, which plays scripts one after another, and CGFScriptManager, which holds all
// sequences.
//
// Retail: freelancer.exe, Client\Gf\ScriptSequence.cpp.

#pragma once

#include "Script.h"
#include "GameFlow/RoomCamera.h"
#include "Common/FmtStr.h"
#include "Common/ScriptBehavior.h"
#include "Server/Controller.h"

#include <string>
#include <deque>
#include <memory>
#include <optional>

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

    std::unique_ptr<GFScript> Script;
    IScriptEngine* Engine;
    std::string ScriptFile;
    Csys Frame;
    ScriptEntryKind Kind;
};

struct GFScriptSequence
{
    GFScriptSequence(CRoomRuntime* room, GFScriptSettings const& settings);
    // Stops the sequence and deletes its props and characters.
    ~GFScriptSequence();

    void SetName(char const* name);
    // Loads the script from file when scriptEngine is null. Takes the ownership of scriptEngine.
    void AddScript(char const* file, ScriptEntryKind kind, Csys const* frame, IScriptEngine* scriptEngine);
    // What a SCRIPT_ENTRY_OFFER or SCRIPT_ENTRY_INFO entry shows, and the offer that the player
    // answers.
    void SetDialog(CharacterDialogType offerType, int offerID, pub::Controller::MissionOfferKind offerKind,
                   FmtStr const& dialogName, FmtStr const& dialogDescription);
    bool HasScripts() const { return !m_Entries.empty(); }
    // At least one script is needed.
    void Play();
    void StartEntry(int index);
    // Saves the camera of the room, loads the animations and fades out the background sounds.
    void Setup();
    // Restores the room unless the sequence moves the player to another location. aborted goes to
    // the callback; it is set when the sequence is deleted before its end.
    void StopPlayback(bool aborted);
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
        std::unique_ptr<CObjectProp> Prop;
        std::string Name;
    };
    struct Character
    {
        std::unique_ptr<CCharacterObject> Character;
        std::string Name;
    };

    // A null objName is "".
    void AddMirror(CCharacterObject* object, char const* objName) { m_Mirror.Add(object, objName); }

private:
    friend class CGFScriptManager;

    bool OfferHasOnlyAcceptBranch() const;
    void ShowOfferDialog(bool singleButton);
    void ShowInfoDialog();
    void CloseDialog(std::unique_ptr<CNNOfferDialog>& dialog);
    // The bars and the cursor of a sequence with black bars.
    void HideLetterbox();
    void ShowLetterbox();
    // There must be a current entry.
    GFScript& CurrentScript() const { return *m_Entries[m_Current].Script; }
    ScriptEntryKind CurrentKind() const { return m_Entries[m_Current].Kind; }
    // Null without a current entry.
    GFScript* CurrentScriptOrNull() const;
    int FindNextBranchEntry(ScriptEntryKind branch) const;
    // The entry after the current one. The current one again while the player or the server has not
    // answered.
    int NextEntryIndex() const;

    GFScriptSettings m_Settings;
    bool m_Stopped;
    bool m_Playing;
    bool m_Skip;                    // run through the remaining scripts
    std::optional<PlayerPose> m_PlayerPose; // before the first script that moves him
    RoomCameraView m_RoomView{};    // the camera of the room before the sequence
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
    FmtStr m_DialogDescription;     // text of a rumor or an info dialog
    bool m_OfferAnswered;           // by this player
    bool m_OfferAccepted;
    std::unique_ptr<CNNOfferDialog> m_OfferDialog; // null when closed
    bool m_InfoClosed;
    std::unique_ptr<CNNOfferDialog> m_InfoDialog; // null when closed
    GFMirrorDatabase m_Mirror;
    std::string m_Name;             // of the setpoint where it plays, empty for none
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

    GFScriptSequence* CreateSequence(CRoomRuntime* room, GFScriptSettings const& settings);
    // Advances the sequences, deletes those that have ended and applies the audio fade.
    void Update(int ms);
    void DrawEffects(CRoomRuntime const* room, ICamera* camera);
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
