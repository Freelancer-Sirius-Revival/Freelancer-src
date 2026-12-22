// GFScriptSequence (scripts played one after another in a room) and CGFScriptManager (every
// live sequence), with the skip-transition latch.
//
// The classes are declared in ScriptSequence.h; GFScript is in Script.cpp.
//
// Retail: freelancer.exe, Client\Gf\ScriptSequence.cpp.

#include "ScriptSequence.h"

#include "DALib/DALib.h"
#include "Deformable2/IDeformable.h"
#include "GameFlow/CharacterInfoDB.h"
#include "Common/INIReader.h"
#include "Common/Universe.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "DACOM/DACOM.h"
#include "Common/Graphics/FadeToBlack.h"
#include "GameFlow/GF.h"
#include "GameFlow/CharacterObject.h"
#include "ThornCamera.h"
#include "ScriptLight.h"
#include "ThornScene.h"
#include "ThornComponent.h"
#include "ScriptSound.h"
#include "Common/Mouse.h"
#include "NeuroNet/Missions/KnowledgeMap.h"
#include "Network/LoginMgr.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "NeuroNet/Dialogs/NNOfferDialog.h"
#include "Interface/WinFactory.h"
#include "Common/Audio/ClientSoundArch.h"
#include "GameFlow/LocationController.h"
#include "NeuroNet/NNArrivalText.h"
#include "GameFlow/ObjectProp.h"
#include "Space/PlayerSpawn.h"
#include "GameFlow/RoomCamera.h"
#include "GameFlow/RoomControl.h"
#include "Common/Audio/ISound.h"
#include "Common/Audio/SoundConfig.h"
#include "SoundManager/SoundManager.h"
#include "Space/Letterbox.h"
#include "Thorn/Thorn.h"
#include "Decomp/TextOrEmpty.h"

#include <math.h>
#include <string.h>

CGFScriptManager g_GFScriptManager;

// Variables local to this file.
namespace
{
    bool s_GFScriptSequenceSkipLatch = false;

    // Whether Escape also skips a letterboxed sequence its script marks unskippable
    // ([Cinematics] escape_skips_all).
    bool s_EscapeSkipsAll = true;

    const DecompExtended::Key CINEMATICS_KEYS[] = {
        DecompExtended::Bool("Cinematics", "escape_skips_all", &s_EscapeSkipsAll, true,
                           DecompExtended::SIDE_CLIENT,
                           "Allow Escape to skip any letterboxed cutscene. "
                           "Disable to respect the mission's skip restrictions."),
    };

    DecompExtended::Registration s_CinematicsKeysRegistration(CINEMATICS_KEYS);
} // namespace

// The skip_transition_scripts option callback. Set when value < 0.5; the compare treats a NaN
// as less, so a NaN sets it too.
// Retail: 0x004548f0
void GFScriptSequenceSetSkipOption(float value)
{
    s_GFScriptSequenceSkipLatch = false;
    if (!((double)value >= 0.5))
        s_GFScriptSequenceSkipLatch = true;
}

// Retail: 0x00454910
bool GFScriptSequenceSkipLatch()
{
    return s_GFScriptSequenceSkipLatch;
}

// Constants local to this file.
namespace
{
    // The fixed-rate ducking of Setup / StopPlayback: -20 dB at 2.5 dB per second; 1e10 means
    // "the ducking config".
    float const SEQUENCE_DUCK_DB = -20.0f;
    float const SEQUENCE_DUCK_RATE = 2.5f;
    float const USE_DUCKING_CONFIG = 1.0e10f;

    // GFScriptSequence::m_Current when no entry is current.
    constexpr int NO_CURRENT_ENTRY = -1;

    // The script entries of a sequence (CreateSequence).
    constexpr int SEQUENCE_ENTRY_CAPACITY = 32;
} // namespace

// =========================================================================================
// GFScriptEntry
// =========================================================================================

// Retail: 0x00454e20
GFScriptEntry::GFScriptEntry()
    : Script(nullptr),
      Engine(nullptr),
      ScriptFile(nullptr),
      Kind(SCRIPT_ENTRY_PLAIN)
{
    Frame.SetIdentity();
}

// Retail: 0x00454d70
GFScriptEntry::~GFScriptEntry()
{
    if (Script != nullptr)
        Script->Teardown();
    MallocStrfree(&ScriptFile);
    ThornScriptDestroy(&Engine);
    delete Script;
}

// A second run reloads the engine from the file before the new script.
// Retail: 0x00454820
GFScript* GFScriptEntry::Create(CRoomRuntime* room, GFScriptSequence* seq)
{
    if (Script != nullptr)
    {
        ThornScriptDestroy(&Engine);
        delete Script;
        Script = nullptr;
        // A path outside the data folder is refused.
        Engine = GFLoadScriptEngine(ScriptFile);
    }
    Script = new GFScript();
    Script->SetRoom(room, seq);
    Script->SetFrame(Frame);
    return Script;
}

// =========================================================================================
// GFScriptSequence
// =========================================================================================

// m_PlayerDeformInstance starts at null.
// Retail: 0x00454920
GFScriptSequence::GFScriptSequence()
    : m_BindMode(SCRIPT_BIND_SEQUENCE),
      m_Loop(false),
      m_OwnScript(false),
      m_Letterbox(true),
      m_Fade(false),
      m_ApplySpatial(true),
      m_RestoreCamera(true),
      m_DuckAmbient(false),
      m_DuckMusic(false),
      m_DuckSlow(false),
      m_SoundsUseFade(false),
      m_RestorePlayer(true),
      m_HoldTime(true),
      m_Priority(0),
      m_PropsToRoom(false),
      m_Skippable(true),
      m_Transition(false),
      m_Callback(nullptr),
      m_CallbackContext(nullptr),
      m_CallbackB(nullptr),
      m_RTCID(0),
      m_Location(0),
      m_Stopped(true),
      m_Playing(false),
      m_Skip(false),
      m_Findable(false),
      m_PlayerSaved(false),
      m_PlayerFloorHeight(0.0f),
      m_PlayerDeformInstance(nullptr),
      m_PlayerCharacter(nullptr),
      m_CameraHalfFovX(0.0f),
      m_CameraZNear(0.0f),
      m_CameraZFar(0.0f),
      m_HasAmbient(false),
      m_HasMusic(false),
      m_Room(nullptr),
      m_Entries(nullptr),
      m_Capacity(0),
      m_Count(0),
      m_Current(NO_CURRENT_ENTRY),
      m_Active(false),
      m_OfferType(DIALOG_BLOWOFF),
      m_OfferID(0),
      m_OfferKind(pub::Controller::MISSION_OFFER_CONTROLLER),
      m_OfferShown(false),
      m_OfferAnswered(false),
      m_OfferAccepted(false),
      m_OfferDialog(nullptr),
      m_InfoShown(false),
      m_InfoClosed(false),
      m_InfoDialog(nullptr),
      m_Name(nullptr)
{
    m_PlayerCsys.SetIdentity();
    for (int index = 0; index < 3; ++index)
        m_CameraPos[index] = 0.0f;
    for (int index = 0; index < 9; ++index)
        m_CameraOrient[index] = 0.0f;
}

// Only the offer dialog is deleted here; the info dialog is not.
// Retail: 0x00454bb0
GFScriptSequence::~GFScriptSequence()
{
    // The mission offer sequence is cleared when it names this sequence, so that a server answer
    // to a group offer that arrives after a room change or the end of the sequence does not run
    // OnMissionOfferAnswered on the freed sequence.
    if (GetMissionOfferSequence() == this)
        SetMissionOfferSequence(nullptr);
    if (!m_Stopped)
        StopPlayback(true);
    delete[] m_Entries;
    m_Entries = nullptr;
    m_DialogName.Destroy();
    m_DialogDescription.Destroy();
    delete m_OfferDialog;
    m_OfferDialog = nullptr;
    MallocStrfree(&m_Name);
    std::list<Prop>::iterator propIt = m_Props.begin();
    for (; propIt != m_Props.end(); ++propIt)
    {
        delete propIt->Prop;
        propIt->Prop = nullptr;
    }
    m_Props.clear();
    std::list<Character>::iterator charIt = m_Characters.begin();
    for (; charIt != m_Characters.end(); ++charIt)
    {
        delete charIt->Character;
        charIt->Character = nullptr;
    }
    m_Characters.clear();
}

// Retail: 0x00454e80
void GFScriptSequence::SetName(char const* name)
{
    MallocStrfree(&m_Name);
    MallocStrcpy(&m_Name, name);
}

// The old file string is not freed. The Gameflow arrival caption's delay takes the script's
// duration. There is no check against m_Capacity: a 33rd script writes past the 32 entries.
// Retail: 0x00454eb0
void GFScriptSequence::AddScript(char const* file, ScriptEntryKind kind, Csys const* frame,
                                  IScriptEngine* scriptEngine)
{
    GFScriptEntry& entry = m_Entries[m_Count];
    MallocStrcpy(&entry.ScriptFile, file);
    entry.Kind = kind;
    entry.Frame = *frame;
    IScriptEngine* engine = scriptEngine;
    // A path outside the data folder is refused.
    if (engine == nullptr)
        engine = GFLoadScriptEngine(entry.ScriptFile);
    entry.Engine = engine;
    // A script file that did not load leaves the arrival delay alone. The entry keeps the null
    // engine, which GFScript treats as a script that has ended.
    if (engine != nullptr)
        SetGameflowArrivalDelayMs((unsigned)engine->GetScriptDuration());
    ++m_Count;
}

// Retail: 0x00454f30
void GFScriptSequence::SetDialog(CharacterDialogType offerType, int offerID,
                                 pub::Controller::MissionOfferKind offerKind,
                                 FmtStr const& dialogName, FmtStr const& dialogDescription)
{
    m_OfferType = offerType;
    m_OfferID = offerID;
    m_OfferKind = offerKind;
    m_DialogName = dialogName;
    m_DialogDescription = dialogDescription;
}

// Retail: 0x00454f80
void GFScriptSequence::Play()
{
    RefreshLoadingProgress();
    m_Playing = true;
    Setup();
    StartEntry(0);
    m_Active = true;
}

// The fade is forced on when a location to move to is set and this is the last entry. An
// offer entry opens the offer dialog (ShowOfferDialog), an info entry the info box.
// Retail: 0x00454fb0
void GFScriptSequence::StartEntry(int index)
{
    RefreshLoadingProgress();
    m_Current = index;
    GFScriptEntry& entry = m_Entries[index];
    entry.Create(m_Room, this);
    m_Entries[m_Current].Script->SetMirror(&m_Mirror);

    bool scriptFade = m_Fade;
    if (m_Location != 0 && NextEntryIndex() >= m_Count)
        scriptFade = true;

    GFScriptEntry& started = m_Entries[m_Current];
    started.Script->Start(started.Engine, started.ScriptFile, m_BindMode, m_Loop, m_OwnScript,
                          m_ApplySpatial, m_Priority, scriptFade, m_Name, m_PropsToRoom,
                          m_SoundsUseFade);

    if (m_Transition && GFScriptSequenceSkipLatch() && m_Playing && m_Skippable)
        m_Skip = true;
    if (m_HoldTime)
        HoldGameflowTime();

    GFScript* const script = m_Entries[m_Current].Script;
    if (!m_PlayerSaved && script->HasPlayerActor())
    {
        m_PlayerSaved = true;
        m_PlayerCsys = script->GetPlayerCsys();
        m_PlayerFloorHeight = script->GetPlayerFloorHeight();
        m_PlayerDeformInstance = script->GetPlayerDeformInstance();
        m_PlayerCharacter = script->GetPlayerCharacter();
    }

    if (m_Entries[m_Current].Kind == SCRIPT_ENTRY_OFFER && !m_OfferShown)
    {
        ShowOfferDialog(OfferHasOnlyAcceptBranch());
        if (m_Letterbox)
        {
            SetLetterboxTarget(LETTERBOX_AMOUNT_NONE, LETTERBOX_SLIDE_SPEED);
            SetClientMouseCursorDrawFlag(1);
        }
        m_OfferShown = true;
        m_OfferAnswered = false;
        m_OfferAccepted = false;
    }

    // Focus the nav map on the place named in the info dialog.
    if (m_Entries[m_Current].Kind != SCRIPT_ENTRY_INFO || m_InfoShown)
        return;

    unsigned id = 0;
    unsigned char flags = 0;
    if (KnowledgeMapLookupFmtStr(&m_DialogDescription, &id, &flags))
        NavMapRequestFocus(id, (flags & VISIT_ZONE) != 0);
    m_InfoDialog = static_cast<CNNOfferDialog*>(
        WinFactoryCreate("ScriptSequence_InfoDialog", "NN_OfferDialog", nullptr, nullptr));
    m_InfoDialog->Open(OFFER_DIALOG_INFO, &m_DialogDescription, true, &GFScriptSequence::OnInfoDialogClosed, this);
    if (m_Letterbox)
    {
        SetLetterboxTarget(LETTERBOX_AMOUNT_NONE, LETTERBOX_SLIDE_SPEED);
        SetClientMouseCursorDrawFlag(1);
    }
    m_InfoShown = true;
    m_InfoClosed = false;
}

// The room ambience / music duck unless a script plays its own: at the fixed rate with
// m_DuckSlow, else by the ducking config.
// Retail: 0x00455290
void GFScriptSequence::Setup()
{
    RefreshLoadingProgress();
    ICamera* const camera = GetRoomRuntimeCamera(m_Room);
    const Transform transform = camera->GetTransform();
    m_CameraPos[0] = transform.translation.x;
    m_CameraPos[1] = transform.translation.y;
    m_CameraPos[2] = transform.translation.z;
    for (int index = 0; index < 9; ++index)
        m_CameraOrient[index] = transform.rotation.e[index / 3][index % 3];
    m_CameraHalfFovX = camera->GetHalfFovXDeg();
    m_CameraZNear = camera->GetZNear();
    m_CameraZFar = camera->GetZFar();

    m_HasAmbient = false;
    m_HasMusic = false;
    for (int index = 0; index < m_Count; ++index)
    {
        IScriptEngine* const engine = m_Entries[index].Engine;
        bool ambient = false;
        bool music = false;
        GFScriptCharacterAnimations(engine, true);
        GFScriptFindBackgroundAudio(engine, &ambient, &music);
        if (ambient)
            m_HasAmbient = true;
        if (music)
            m_HasMusic = true;
    }

    RefreshLoadingProgress();
    GetCharacterInfoDB()->FlushQueuedScripts();

    if (m_DuckAmbient && !m_HasAmbient)
    {
        if (m_DuckSlow)
        {
            FadeClientBackgroundAmbient(3, SEQUENCE_DUCK_DB, SEQUENCE_DUCK_RATE);
            SetClientAudioFadeTargetRate(SEQUENCE_DUCK_DB, SEQUENCE_DUCK_RATE);
        }
        else
        {
            FadeClientBackgroundAmbient(3, USE_DUCKING_CONFIG, USE_DUCKING_CONFIG);
            float downBy = 0.0f;
            float downTime = 0.0f;
            GetClientDuckingConfig(&downBy, nullptr, nullptr);
            GetClientDuckingConfig(nullptr, &downTime, nullptr);
            // Target down_by; rate |down_by - current| / down_time, or 1e6 when down_time is not
            // above 0.
            SetClientAudioFade(downBy, downTime > 0.0f ? downTime : 0.0f);
        }
    }
    if (m_DuckMusic && !m_HasMusic)
    {
        if (m_DuckSlow)
            FadeClientBackgroundMusic(3, SEQUENCE_DUCK_DB, SEQUENCE_DUCK_RATE);
        else
            FadeClientBackgroundMusic(3, USE_DUCKING_CONFIG, USE_DUCKING_CONFIG);
    }
    if (m_Letterbox)
    {
        SetLetterboxTarget(LETTERBOX_AMOUNT_FULL, LETTERBOX_SLIDE_SPEED);
        LockHotspotInput();
        SetClientMouseCursorDrawFlag(0);
    }
    m_Stopped = false;
}

// Once. Moving to a location (RequestGameflowMissionBriefing for spaceflight, else
// QueueClientLocationChange with audio unless the room is already loaded) skips every restore
// below it.
// Retail: 0x004554c0
void GFScriptSequence::StopPlayback(bool param1)
{
    if (m_Stopped)
        return;
    RefreshLoadingProgress();

    bool moved = false;
    if (m_Location != 0)
    {
        if (m_Location == g_SpaceflightLocationID.ID)
        {
            RequestGameflowMissionBriefing();
        }
        else if (IsClientLocationRoomLoaded(m_Location))
        {
            ApplyClientLocationAudio(m_Location);
            QueueClientLocationChange(m_Location, 0.0f, false);
        }
        else
        {
            QueueClientLocationChange(m_Location, 0.0f, true);
        }
        SetFadeImmediate(FADE_LEVEL_COVERED);
        HoldGameflowTime();
        moved = true;
    }

    if (m_RestorePlayer && !moved && m_PlayerSaved)
    {
        // Results unused; the character is not null-tested.
        DALib::g_Deform->SetPosePos(m_PlayerDeformInstance, &m_PlayerCsys.Pos);
        DALib::g_Deform->SetPoseOri(m_PlayerDeformInstance, &m_PlayerCsys.Orient);
        m_PlayerCharacter->SetFloorHeight(m_PlayerFloorHeight);
    }

    if (m_Letterbox && !moved)
    {
        SetLetterboxTarget(LETTERBOX_AMOUNT_NONE, LETTERBOX_SLIDE_SPEED);
        UnlockHotspotInput();
        SetClientMouseCursorDrawFlag(1);
        m_Room->RequestCharacterScripts();
    }

    bool const restoreAmbient = m_DuckAmbient && !moved;
    bool const restoreMusic = m_DuckMusic && !moved;
    if (restoreAmbient)
    {
        if (m_DuckSlow)
        {
            FadeClientBackgroundAmbient(3, 0.0f, SEQUENCE_DUCK_RATE);
            SetClientAudioFadeTargetRate(0.0f, SEQUENCE_DUCK_RATE);
        }
        else
        {
            FadeClientBackgroundAmbient(3, 0.0f, USE_DUCKING_CONFIG);
            float downTime = 0.0f;
            GetClientDuckingConfig(nullptr, &downTime, nullptr);
            SetClientAudioFade(0.0f, downTime > 0.0f ? downTime : 0.0f);
        }
    }
    if (restoreMusic)
    {
        if (m_DuckSlow)
            FadeClientBackgroundMusic(3, 0.0f, SEQUENCE_DUCK_RATE);
        else
            FadeClientBackgroundMusic(3, 0.0f, USE_DUCKING_CONFIG);
    }

    if (m_RestoreCamera && !moved)
    {
        CRoomCamera* const camera = GetRoomRuntimeRoomCamera(m_Room);
        Transform transform;
        for (int index = 0; index < 9; ++index)
            transform.rotation.e[index / 3][index % 3] = m_CameraOrient[index];
        transform.translation.x = m_CameraPos[0];
        transform.translation.y = m_CameraPos[1];
        transform.translation.z = m_CameraPos[2];
        RoomCameraSetTransform(camera, &transform);
        RoomCameraSetHalfFovX(camera, m_CameraHalfFovX);
        RoomCameraSetZNear(camera, m_CameraZNear);
        RoomCameraSetZFar(camera, m_CameraZFar);
    }

    for (int index = 0; index < m_Count; ++index)
    {
        GFScriptCharacterAnimations(m_Entries[index].Engine, false);
    }

    m_Stopped = true;
    // g_Server is not null-tested.
    if (m_RTCID != 0)
        g_Server->RTCDone(GetPlayerConnectionID(), m_RTCID);
    if (m_Callback != nullptr)
        m_Callback(m_CallbackContext, m_CallbackB, param1);
}

// A server reply can arrive during MissionResponse. Either path may close the dialog first.
void GFScriptSequence::CloseDialog(CNNOfferDialog*& dialog, bool& shown)
{
    if (!shown)
        return;

    delete dialog;
    dialog = nullptr;
    if (m_Letterbox)
    {
        SetLetterboxTarget(LETTERBOX_AMOUNT_FULL, LETTERBOX_SLIDE_SPEED);
        SetClientMouseCursorDrawFlag(0);
    }
    m_Entries[m_Current].Script->SkipToEnd();
    shown = false;
}

// Retail: 0x004557d0
void GFScriptSequence::OnMissionOfferAnswered()
{
    SetMissionOfferSequence(nullptr);
    CloseDialog(m_OfferDialog, m_OfferShown);
}

// An offer with no scripted follow-up still shows both buttons. Info entries
// belong to the accept branch. A group offer taken by a teammate is a separate outcome.
bool GFScriptSequence::OfferHasOnlyAcceptBranch() const
{
    bool hasAccept = false;
    for (int index = m_Current + 1; index < m_Count; ++index)
    {
        ScriptEntryKind const kind = m_Entries[index].Kind;
        if (kind == SCRIPT_ENTRY_DECLINE)
            return false;
        if (kind == SCRIPT_ENTRY_ACCEPT || kind == SCRIPT_ENTRY_INFO)
            hasAccept = true;
        else if (kind != SCRIPT_ENTRY_OFFER_TAKEN)
            break;
    }
    return hasAccept;
}

// Retail: 0x00455850
void GFScriptSequence::ShowOfferDialog(bool singleButton)
{
    m_OfferDialog = static_cast<CNNOfferDialog*>(
        WinFactoryCreate("ScriptSequence_OfferDialog", "NN_OfferDialog", nullptr, nullptr));

    FmtStr text;
    OfferDialogType type = OFFER_DIALOG_MISSION;
    if (m_OfferType == DIALOG_BRIBE)
    {
        type = OFFER_DIALOG_BRIBE;
        text = m_DialogName;
    }
    else if (m_OfferType == DIALOG_RUMOR)
    {
        type = OFFER_DIALOG_RUMOR;
        text = m_DialogDescription;
    }
    else if (m_OfferType == DIALOG_MISSION)
    {
        type = OFFER_DIALOG_MISSION;
        text = m_DialogName;
    }
    else if (m_OfferType == DIALOG_INFO)
    {
        type = OFFER_DIALOG_INFO_OFFER;
        text = m_DialogName;
    }
    else
    {
        text = m_DialogName;
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Invalid offer type %d\n", __FILE__, __LINE__, m_OfferType);
    }

    m_OfferDialog->Open(type, &text, singleButton, &GFScriptSequence::OnOfferAnswer, this);
}

// An accepted multiplayer mission keeps its dialog open until the server answers.
// Retail: 0x004559b0
void __cdecl GFScriptSequence::OnOfferAnswer(void* context, OfferAnswer answer)
{
    GFScriptSequence* const seq = static_cast<GFScriptSequence*>(context);
    if (answer == OFFER_ANSWER_ACCEPT)
    {
        // A teammate may have taken the offer before this player clicked Accept.
        if (!seq->m_OfferAnswered)
        {
            seq->m_OfferAnswered = true;
            seq->m_OfferAccepted = true;
            if (SinglePlayer() || seq->m_OfferType != DIALOG_MISSION || GetMissionOfferAnswered() == 0)
            {
                if (!SinglePlayer() && seq->m_OfferType == DIALOG_MISSION)
                    SetMissionOfferSequence(seq);
                g_Server->MissionResponse((unsigned)seq->m_OfferID,
                                          seq->m_OfferKind,
                                          seq->m_OfferAccepted, GetPlayerConnectionID());
            }
        }
        // A multiplayer group offer the server has not answered yet stays open
        // (OnMissionOfferAnswered closes it later).
        if (!SinglePlayer() && seq->m_OfferType == DIALOG_MISSION && GetMissionOfferAnswered() == 0)
            return;
    }
    else if (answer == OFFER_ANSWER_DECLINE)
    {
        if (!seq->m_OfferAnswered)
        {
            seq->m_OfferAnswered = true;
            seq->m_OfferAccepted = false;
            g_Server->MissionResponse((unsigned)seq->m_OfferID,
                                      seq->m_OfferKind, false,
                                      GetPlayerConnectionID());
        }
    }
    else
    {
        return;
    }

    seq->CloseDialog(seq->m_OfferDialog, seq->m_OfferShown);
}

// Retail: 0x00455b10
void __cdecl GFScriptSequence::OnInfoDialogClosed(void* context, OfferAnswer answer)
{
    (void)answer;
    GFScriptSequence* const seq = static_cast<GFScriptSequence*>(context);
    seq->m_InfoClosed = true;
    seq->CloseDialog(seq->m_InfoDialog, seq->m_InfoShown);
}

// A null name is "".
// Retail: 0x00455b80
void GFScriptSequence::AddProp(CObjectProp* prop, char const* propName)
{
    Prop entry;
    entry.Prop = prop;
    entry.Name = TextOrEmpty(propName);
    m_Props.push_back(entry);
}

// Retail: 0x00455ca0
void GFScriptSequence::ClearProps()
{
    std::list<Prop>::iterator it = m_Props.begin();
    for (; it != m_Props.end(); ++it)
    {
        delete it->Prop;
        it->Prop = nullptr;
    }
    m_Props.clear();
}

// The props are not null-tested.
// Retail: 0x00455d20
void GFScriptSequence::SetPropDetached(InstanceIndex instance, bool detached)
{
    std::list<Prop>::iterator it = m_Props.begin();
    for (; it != m_Props.end(); ++it)
    {
        if (it->Prop->GetEngineInstance() == instance)
        {
            it->Prop->SetDetached(detached);
            return;
        }
    }
}

// AddProp's body on m_Characters.
// Retail: 0x00455d70
void GFScriptSequence::AddCharacter(CCharacterObject* character, char const* charName)
{
    Character entry;
    entry.Character = character;
    entry.Name = TextOrEmpty(charName);
    m_Characters.push_back(entry);
}

// A node with null string storage reads as "".
// Retail: 0x00455ed0
CCharacterObject* GFScriptSequence::FindCharacter(char const* charName) const
{
    if (charName == nullptr)
        return nullptr;
    std::list<Character>::const_iterator it = m_Characters.begin();
    for (; it != m_Characters.end(); ++it)
    {
        if (_stricmp(it->Name.c_str(), charName) == 0)
            return it->Character;
    }
    return nullptr;
}

// Skip scripts for the other outcomes. A plain entry rejoins the common sequence.
// Retail: 0x00455f50
int GFScriptSequence::FindNextBranchEntry(ScriptEntryKind branch) const
{
    for (int index = m_Current + 1; index < m_Count; ++index)
    {
        ScriptEntryKind const kind = m_Entries[index].Kind;
        if (kind == SCRIPT_ENTRY_PLAIN || kind == branch)
            return index;
        if (branch == SCRIPT_ENTRY_ACCEPT && kind == SCRIPT_ENTRY_INFO)
            return index;
    }
    return m_Count;
}

// Retail: 0x00455fc0
int GFScriptSequence::NextEntryIndex() const
{
    ScriptEntryKind const kind = m_Entries[m_Current].Kind;
    switch (kind)
    {
    case SCRIPT_ENTRY_PLAIN:
        return m_Current + 1;

    case SCRIPT_ENTRY_OFFER:
        if (!m_OfferAnswered)
            return m_Current;
        if (!m_OfferAccepted)
            return FindNextBranchEntry(SCRIPT_ENTRY_DECLINE);

        // Only the player who won the group offer sees the accept branch.
        if (!SinglePlayer() && m_OfferType == DIALOG_MISSION)
        {
            if (GetMissionOfferAnswered() == 0)
                return m_Current;
            if (GetMissionOfferAcceptorID() != GetPlayerConnectionID())
                return FindNextBranchEntry(SCRIPT_ENTRY_OFFER_TAKEN);
        }
        return FindNextBranchEntry(SCRIPT_ENTRY_ACCEPT);

    case SCRIPT_ENTRY_INFO:
        if (!m_InfoClosed)
            return m_Current;
        return FindNextBranchEntry(SCRIPT_ENTRY_ACCEPT);

    case SCRIPT_ENTRY_ACCEPT:
    case SCRIPT_ENTRY_DECLINE:
    case SCRIPT_ENTRY_OFFER_TAKEN:
        return FindNextBranchEntry(kind);

    default:
        return m_Current;  // repeat traffic scenes and unrecognized entry kinds
    }
}

// While skipping, each script is run out and the next started; an offer or info
// entry ends the skip.
// Retail: 0x00456150
bool GFScriptSequence::Update(int ms)
{
    if (!m_Playing)
        return false;
    if (!m_Active)
        return true;

    bool skippedToEnd = false;
    while (m_Skip)
    {
        m_Entries[m_Current].Script->SkipToEnd();
        m_Entries[m_Current].Script->Update(0);
        if (m_Entries[m_Current].Script != nullptr)
            m_Entries[m_Current].Script->Teardown();
        m_Current = NextEntryIndex();
        if (m_Current >= m_Count)
        {
            m_Current = NO_CURRENT_ENTRY;
            skippedToEnd = true;
            break;
        }

        ScriptEntryKind const kind = m_Entries[m_Current].Kind;
        if (kind == SCRIPT_ENTRY_OFFER || kind == SCRIPT_ENTRY_INFO)
            m_Skip = false;
        StartEntry(m_Current);
    }

    if (!skippedToEnd)
    {
        if (!m_Entries[m_Current].Script->Update(ms))
            return !m_Active;
        if (m_Entries[m_Current].Script != nullptr)
            m_Entries[m_Current].Script->Teardown();
        m_Current = NextEntryIndex();
        if (m_Current < m_Count)
        {
            StartEntry(m_Current);
            return !m_Active;
        }
        m_Current = NO_CURRENT_ENTRY;
    }

    StopPlayback(false);
    m_Current = NO_CURRENT_ENTRY;
    m_Active = false;
    return !m_Active;
}

// Retail: 0x004562e0
void GFScriptSequence::RestartCurrent()
{
    m_Entries[m_Current].Script->Restart();
    m_Playing = true;
}

// Retail: 0x00456300
void GFScriptSequence::AdvanceCurrent(float scale)
{
    if (!m_Playing)
        return;
    m_Entries[m_Current].Script->Advance(scale);
}

// =========================================================================================
// CGFScriptManager
// =========================================================================================

// The entries are one array of SEQUENCE_ENTRY_CAPACITY.
// Retail: 0x00456540
GFScriptSequence* CGFScriptManager::CreateSequence(CRoomRuntime* room, bool findable)
{
    GFScriptSequence* const sequence = new GFScriptSequence();
    sequence->m_Entries = new GFScriptEntry[SEQUENCE_ENTRY_CAPACITY];
    sequence->m_Capacity = SEQUENCE_ENTRY_CAPACITY;
    sequence->m_Count = 0;
    sequence->m_Room = room;
    sequence->m_Findable = findable;
    m_Sequences.push_back(sequence);
    return sequence;
}

// Remove finished sequences before applying the audio fade to surviving entities.
// Retail: 0x00456650
void CGFScriptManager::Update(int ms)
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    while (it != m_Sequences.end())
    {
        GFScriptSequence* const sequence = *it;
        if (sequence->Update(ms))
        {
            delete sequence;
            it = m_Sequences.erase(it);
        }
        else
        {
            ++it;
        }
    }

    float const seconds = (float)((double)ms * 0.001);
    if (!TickClientAudioFade(seconds))
        return;
    for (it = m_Sequences.begin(); it != m_Sequences.end(); ++it)
    {
        GFScriptSequence* const sequence = *it;
        if (!sequence->m_SoundsUseFade)
            continue;
        if (sequence->m_Current == NO_CURRENT_ENTRY)
            continue;
        GFScript* const script = sequence->m_Entries[sequence->m_Current].Script;
        if (script == nullptr)
            continue;
        for (int index = 0; index < script->GetSpawnedCount(); ++index)
        {
            if (script->GetSpawned()[index] != nullptr)
                script->GetSpawned()[index]->RefreshSound();
        }
    }
}

// No NO_CURRENT_ENTRY test on m_Current: a playing sequence has one.
// Retail: 0x00456740
void CGFScriptManager::DrawEffects(CRoomRuntime* room, ICamera* camera)
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    for (; it != m_Sequences.end(); ++it)
    {
        GFScriptSequence* const sequence = *it;
        if (sequence->m_Room != room)
            continue;
        if (!sequence->m_Playing)
            continue;
        sequence->m_Entries[sequence->m_Current].Script->DrawEffects(camera);
    }
}

// Resolve references across the current entries of findable sequences, in creation order.
// Retail: 0x00456790
CThornComponent* CGFScriptManager::FindCreatedEntity(ThornEntityType type, char const* entityName)
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    for (; it != m_Sequences.end(); ++it)
    {
        GFScriptSequence* const sequence = *it;
        if (!sequence->m_Findable)
            continue;
        if (sequence->m_Current == NO_CURRENT_ENTRY)
            continue;
        GFScript* const script = sequence->m_Entries[sequence->m_Current].Script;
        if (script == nullptr)
            continue;
        for (int index = 0; index < script->GetSpawnedCount(); ++index)
        {
            CThornComponent* const object = script->GetSpawned()[index];
            if (object == nullptr)
                continue;
            if (object->MatchesEntity(type, entityName))
                return object;
        }
    }
    return nullptr;
}

// Any letterboxed sequence consumes Cancel, even when none can skip.
// Retail: 0x00456840
bool CGFScriptManager::OnEvent(unsigned msgID)
{
    if (msgID != USER_CANCEL)
        return false;
    bool any = false;
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    for (; it != m_Sequences.end(); ++it)
    {
        GFScriptSequence* const sequence = *it;
        if (!sequence->m_Letterbox)
            continue;
        if (sequence->m_Playing && (sequence->m_Skippable || s_EscapeSkipsAll))
            sequence->m_Skip = true;
        any = true;
    }
    if (!any)
        return false;
    NNArrivalTextHurry();
    return true;
}

// Check the script flags alone, independently of the Escape override.
// Retail: 0x004568a0
bool CGFScriptManager::CanSkipAll() const
{
    std::list<GFScriptSequence*>::const_iterator it = m_Sequences.begin();
    for (; it != m_Sequences.end(); ++it)
    {
        if ((*it)->m_Letterbox && !(*it)->m_Skippable)
            return false;
    }
    return true;
}

// Retail: 0x004568d0
void CGFScriptManager::DestroySequence(GFScriptSequence* sequence)
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    for (; it != m_Sequences.end(); ++it)
    {
        if (*it != sequence)
            continue;

        delete sequence;
        m_Sequences.erase(it);
        return;
    }
}

// The list's own destructor erases what is left and frees it.
// Retail: 0x004563d0
CGFScriptManager::~CGFScriptManager()
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    while (it != m_Sequences.end())
    {
        if (*it != nullptr)
            delete *it;
        it = m_Sequences.erase(it);
    }
}

// Retail: 0x00456930
void CGFScriptManager::DestroyAll()
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    while (it != m_Sequences.end())
    {
        if (*it != nullptr)
            delete *it;
        it = m_Sequences.erase(it);
    }
}

// Retail: 0x004564d0
void CGFScriptManager::RegisterEvents()
{
    RegisterEvent(USER_CANCEL);
}

// Retail: 0x004564e0
void CGFScriptManager::Shutdown()
{
    DestroyAll();
    UnregisterEvent(USER_CANCEL);
}
