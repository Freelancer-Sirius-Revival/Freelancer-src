// GFScript, a Thorn script (.thn) that plays in a room, and GFMirrorDatabase. ScriptSequence.h is
// included at the end.
//
// Retail: freelancer.exe, Client\Gf\Script.cpp, Client\Gf\ScriptSequence.cpp and
// Client\Gf\MirrorDatabase.h.

#pragma once

// GFScript creates one Thorn object for each entity of a script and advances the script and its
// sounds. A GFScriptSequence plays scripts one after another and owns the props and characters that
// they create. g_GFScriptManager holds all sequences.

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "Common/IDTypes.h"
#include "Interface/EventHandler.h"

#include <list>
#include <string>
#include <vector>

struct ISoundSource;
namespace Archetype
{
    struct ISound;
}

class CObjectProp;
class CNNOfferDialog;
struct CCharacterObject;
struct CRoomObject;
struct CRoomRuntime;
struct CThornComponent;
struct CThornScene;
struct ThornEntitySnap;
struct CThornSound;
struct ICamera;
struct IScriptEngine;
struct GFScriptSequence;
class GFMirrorDatabase;

// A sound that a script plays.
struct GFScriptSoundEvent
{
    Archetype::ISound* Arch;
    CThornSound* Sound;
    int StartMs;
    int EndMs;
    bool Loop;
    bool Spatial;
    int EventID;
    ISoundSource* Handle;    // of a streamed sound, or null
    bool Started;
};

// Where a script looks for an actor. The player and the dealers always come from the room, and an
// actor that is not found in the mirror database is looked up in the sequence by name.
enum ScriptBindMode : int
{
    SCRIPT_BIND_SEQUENCE = 0,
    SCRIPT_BIND_MIRROR_FIRST = 1,
    SCRIPT_BIND_MIRROR_BY_NAME = 2,
};

// How a sequence plays its scripts.
struct GFScriptSettings
{
    typedef void(__cdecl* StopCallback)(void* context, bool aborted);

    ScriptBindMode BindMode = SCRIPT_BIND_SEQUENCE;
    bool Findable = false;          // references of other scripts can use the entities
    bool Loop = false;
    // A character's own script: CCharacterObject::TakeOverForScript keeps it.
    bool OwnScript = false;
    bool Letterbox = true;          // black bars, no cursor, no hotspots
    bool Fade = false;              // fade to black at the end of each script
    bool ApplySpatial = true;       // use the poses of the entities
    bool RestoreCamera = true;      // when the sequence stops
    bool RestorePlayer = true;      // the player's pose, when the sequence stops
    bool DuckAmbient = false;       // fade out the ambient sound of the room
    bool DuckMusic = false;         // fade out the music of the room
    // The audio fade applies to the sounds of the scripts. A flag of the original for a fixed fade
    // rate (-20 dB at 2.5 dB per second) is left out, because nothing sets it.
    bool SoundsUseFade = false;
    bool HoldTime = true;           // hold the time of the game when a script starts
    bool PropsToRoom = false;       // the room owns the props instead of the sequence
    // The player can skip the sequence. [Cinematics] escape_skips_all allows it for all.
    bool Skippable = true;
    // The option skip_transition_scripts skips the sequence. Set for scripts on entering a room,
    // launching and dealers.
    bool Transition = false;
    int Priority = 0;               // of the cameras
    // Called with CallbackContext and the argument of StopPlayback.
    StopCallback Callback = nullptr;
    void* CallbackContext = nullptr;
    unsigned RTCID = 0;             // when not 0, the server is told that this script has ended
    BaseRoomID Location = NO_ROOM_ID; // where the player goes at the end, 0 = nowhere
};

struct GFScript
{
    GFScript();
    // Deletes the spawned objects.
    ~GFScript();

    void Init();
    void SetRoom(CRoomRuntime* room, GFScriptSequence* sequence);
    // Stops the sounds and objects, detaches them from the engine and deletes the props of the
    // sequence. The objects stay until the destructor.
    void Teardown();
    // Creates one object per entity.
    void Spawn();
    CThornComponent* SpawnEntity(int index, ThornEntitySnap const* snap, bool reference, bool hasPriority);

    // Fills out for a START_SOUND event of an entity that this script created. Returns false for
    // other events and for the engine sound of the player's ship.
    bool CollectSoundEvent(int eventID, GFScriptSoundEvent* out);
    void CollectSoundEvents();
    // Starts the streamed sounds and acquires the archetypes of the others.
    void StartScriptSounds();
    // Milliseconds from now to the end of the event of a voice line that has already finished, or
    // 0. Update skips this time.
    int GetSoundTailMs() const;
    // Reverses StartScriptSounds.
    void StopScriptSounds();
    // The caller keeps its handle.
    void RemoveSoundEvent(ISoundSource const* handle);
    // Restarts the stream of the event at offset, or starts a new one that the caller owns.
    ISoundSource* PlayStreamedSoundEvent(int eventID, int offset);

    // Creates the objects and starts the script.
    void Start(IScriptEngine* engine, char const* scriptFile, char const* name,
               GFScriptSettings const& settings);
    // Returns true when the script has ended.
    void StartFadeAtEnd(unsigned remainingMs);
    bool Update(int ms);
    void Restart();
    void DrawEffects(ICamera* camera);
    // A detached prop is not drawn on its own.
    void SetEntityPropDetached(int index, bool detached);
    // The next update goes to the end of the script and starts no sounds.
    void SkipToEnd();
    // Advances by the share scale of the remaining time.
    void Advance(float scale);

    // Used by Spawn (ScriptSpawn.cpp).
    void ApplySceneUserStrings(int index);
    void ApplySnapshot(ThornEntitySnap const* snap, CThornComponent* object);
    CThornScene* SpawnScene(ThornEntitySnap const* snap);
    void ApplySpecialMarker(ThornEntitySnap const* snap, CThornComponent* obj);
    CThornComponent* SpawnMarker(ThornEntitySnap const* snap);
    CThornComponent* SpawnMonitor(ThornEntitySnap const* snap);
    void ApplySpecialCamera(ThornEntitySnap const* snap, CThornComponent* obj,
                            float const* cameraProps3);
    CThornComponent* SpawnCamera(ThornEntitySnap const* snap);
    CThornComponent* SpawnCameraReference(ThornEntitySnap const* snap);
    CThornComponent* SpawnCompound(int index, ThornEntitySnap const* snap);
    CThornComponent* SpawnDeformable(int index, ThornEntitySnap const* snap);
    CThornComponent* SpawnSound(int index, ThornEntitySnap const* snap);
    CThornComponent* SpawnPlayerEngineSound(ThornEntitySnap const* snap);
    CThornComponent* SpawnSoundReference(ThornEntitySnap const* snap);
    CThornComponent* SpawnLight(ThornEntitySnap const* snap);
    CThornComponent* SpawnLightReference(ThornEntitySnap const* snap);
    CThornComponent* SpawnPsys(ThornEntitySnap const* snap);
    CThornComponent* SpawnPlayerEnginePsys(ThornEntitySnap const* snap);
    // The object and engine instance that a COMPOUND entity moves.
    void ResolveCompoundTarget(int index, CRoomObject** outObject, long* outInstance,
                               void** outAnimScript, Csys* outOffset,
                               bool* outUseScene);
    // The character that a DEFORMABLE entity moves, or null.
    CCharacterObject* ResolveCharacter(ThornEntitySnap const* snap, char const* actor);

    void SetFrame(Csys const& frame) { m_Frame = frame; }
    void SetMirror(GFMirrorDatabase* mirror) { m_Mirror = mirror; }
    bool IsSkippingToEnd() const { return m_SkipToEnd; }
    std::vector<CThornComponent*> const& GetSpawned() const { return m_Spawned; }
    bool GetOwnScript() const { return m_Settings.OwnScript; }
    bool HasPlayerActor() const { return m_PlayerActor; }
    Csys const& GetPlayerCsys() const { return m_PlayerCsys; }
    float GetPlayerFloorHeight() const { return m_PlayerFloorHeight; }
    void* GetPlayerDeformInstance() const { return m_PlayerDeformInstance; }
    CCharacterObject* GetPlayerCharacter() const { return m_PlayerCharacter; }
    char const* GetScriptFile() const { return m_ScriptFile.c_str(); }

private:
    Csys m_Frame;                       // identity unless SetFrame was called
    CRoomRuntime* m_Room;
    GFScriptSequence* m_Sequence;
    GFMirrorDatabase* m_Mirror;        // the database of m_Sequence
    IScriptEngine* m_Engine;
    int m_Duration;                     // ms
    bool m_SkipToEnd;
    bool m_TornDown;
    std::vector<CThornComponent*> m_Spawned; // one per entity, or null
    GFScriptSettings m_Settings;        // of the sequence; the scene can set another Priority
    bool m_FadeStarted;
    bool m_Finished;
    bool m_PlayerActor;                // the script moves the player's character
    Csys m_PlayerCsys;                  // its pose before the script
    float m_PlayerFloorHeight;
    void* m_PlayerDeformInstance;
    CCharacterObject* m_PlayerCharacter;
    std::string m_Name;                 // of the sequence, empty for none
    std::string m_ScriptFile;
    std::list<GFScriptSoundEvent> m_SoundEvents;
};

// The characters that a sequence plays with, by name.
class GFMirrorDatabase
{
public:
    GFMirrorDatabase();
    ~GFMirrorDatabase();

    // A null objName is "".
    void Add(CCharacterObject* object, char const* objName);
    // The first object, or null.
    CCharacterObject* First() const;
    // Ignores case. Null when there is none.
    CCharacterObject* Find(char const* objName) const;

    struct Entry
    {
        CCharacterObject* Object = nullptr;
        std::string Name;
    };

    std::list<Entry> Entries;
};

// The parent of instance, levels times up. Returns instance when levels is not positive.
InstanceIndex GFEngineInstanceAncestor(InstanceIndex instance, int levels);

struct IScriptEngine;

// Queues the animations of all START_MOTION events for loading, or releases them. Does nothing for
// a null script.
void GFScriptCharacterAnimations(IScriptEngine* script, bool acquire);

// Whether the script has a sound entity "BackgroundAmbient" or "BackgroundMusic". Both pointers can
// be null.
void GFScriptFindBackgroundAudio(IScriptEngine* script, bool* outAmbient,
                                 bool* outMusic);

// Loads the script at path, relative to the data folder. Returns null and logs an error for a path
// that leaves the data folder; the original loads it.
IScriptEngine* GFLoadScriptEngine(char const* path);

#include "ScriptSequence.h"
