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

struct GFScript
{
    GFScript();
    // Deletes the spawned objects.
    ~GFScript();

    // Does not reset m_Sequence, m_PropsToRoom and m_SoundsUseFade.
    void Init();
    void SetRoom(CRoomRuntime* room, GFScriptSequence* sequence);
    // Stops the sounds and objects, detaches them from the engine and deletes the props of the
    // sequence. The objects stay until the destructor.
    void Teardown();
    // Creates one object per entity.
    void Spawn();

    // Fills out for a START_SOUND event of an entity that this script created. Returns false for
    // other events and for the engine sound of the player's ship.
    bool CollectSoundEvent(int eventID, GFScriptSoundEvent* out);
    void CollectSoundEvents();
    // Starts the streamed sounds and acquires the archetypes of the others.
    void StartScriptSounds();
    // Milliseconds from now to the end of the event of a voice line that has already finished, or
    // 0. Update skips this time.
    int GetSoundTailMs();
    // Reverses StartScriptSounds.
    void StopScriptSounds();
    // The caller keeps its handle.
    void RemoveSoundEvent(ISoundSource* handle);
    // Restarts the stream of the event at offset, or starts a new one that the caller owns.
    ISoundSource* PlayStreamedSoundEvent(int eventID, int offset);

    // Creates the objects and starts the script.
    void Start(IScriptEngine* engine, char const* scriptFile, ScriptBindMode bindMode,
               bool loop, bool ownScript, bool applySpatial,
               int priority, bool fade, char const* name,
               bool propsToRoom, bool soundsUseFade);
    // Returns true when the script has ended.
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
    bool GetOwnScript() const { return m_OwnScript; }
    bool HasPlayerActor() const { return m_PlayerActor; }
    Csys const& GetPlayerCsys() const { return m_PlayerCsys; }
    float GetPlayerFloorHeight() const { return m_PlayerFloorHeight; }
    void* GetPlayerDeformInstance() const { return m_PlayerDeformInstance; }
    CCharacterObject* GetPlayerCharacter() const { return m_PlayerCharacter; }
    char* GetScriptFile() const { return m_ScriptFile; }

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
    ScriptBindMode m_BindMode;
    bool m_Loop;
    // A character's own script: CCharacterObject::TakeOverForScript keeps it.
    bool m_OwnScript;
    bool m_ApplySpatial;               // use the poses of the entities
    int m_Priority;                     // of the script's cameras
    bool m_PropsToRoom;                // the room owns the props instead of the sequence
    bool m_Fade;                       // fade to black at the end
    bool m_FadeStarted;
    bool m_Finished;
    bool m_SoundsUseFade;              // the audio fade applies to the sounds
    bool m_PlayerActor;                // the script moves the player's character
    Csys m_PlayerCsys;                  // its pose before the script
    float m_PlayerFloorHeight;
    void* m_PlayerDeformInstance;
    CCharacterObject* m_PlayerCharacter;
    char* m_Name;                       // malloc'd
    char* m_ScriptFile;                 // malloc'd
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
        CCharacterObject* Object;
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
