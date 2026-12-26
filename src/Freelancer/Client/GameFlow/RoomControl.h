// A room of a base: its objects, lights, camera and ship pads.
//
// Retail: freelancer.exe, Client\gf\RoomControl.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Interface/EventHandler.h"
#include "AnimScriptSet.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Math/Math3D.h"
#include <memory>
#include <list>
#include <stdint.h>
#include <string>
#include <vector>
#include "Common/ColorRGB.h"
#include "Common/RoomData.h"
#include "RoomCamera.h"

struct ICamera;
class BaseData;
struct IRenderPipeline;

struct CRoomRuntime;
struct GFLightWrapper;
struct FlashLight;
class CRoomButton;
class CObjectShip;
class CDealerShipObject;
struct CThornScene;

namespace Archetype
{
    struct CliMaterialEntry;
}

// Returned by CRoomObject::GetEngineInstance when the object has no mesh.
static const InstanceIndex ROOM_OBJECT_NO_INSTANCE = INVALID_INSTANCE_INDEX;

enum RoomRenderMode : int
{
    ROOM_RENDER_MESH = 0,        // with an environment map when EnvMap is set
    ROOM_RENDER_STARSPHERE = 1,
    ROOM_RENDER_BACKDROP = 2
};

// A scene script of a room, from the ini file or from the server.
struct RoomSceneScript
{
    std::string Path;
    bool SoundsUseFade; // the sounds follow the audio fade
};

// An object that a room draws. All objects are in one global list. CRoomRuntime::Draw draws the
// objects whose Owner is the room, in the order of their layers; the tick of the base calls Update
// unless NoUpdate is set.
struct CRoomObject
{
    explicit CRoomObject(CRoomRuntime* owner);
    virtual ~CRoomObject();
    virtual bool UsesRoomAmbient() const;
    virtual void SetFloorHeight(float value);
    virtual float GetFloorHeight() const;
    virtual void Update(double deltaSeconds) = 0;
    virtual InstanceIndex GetEngineInstance() const;
    // The three passes of CRoomRuntime::Draw.
    virtual void DrawOpaque(ICamera* camera);
    virtual void DrawTranslucent(ICamera* camera);
    virtual void DrawEffects(ICamera* camera);
    // Sent by the hotspot of the object, with its cookie and the position of the cursor.
    virtual void OnHotspotEnter(unsigned long cookie, const int* point);
    virtual void OnHotspotLeave(unsigned long cookie, const int* point);
    virtual void OnHotspotClick(unsigned long cookie, const int* point);

    // The ambient colour of AmbientSource (0..255), or null.
    const int* GetAmbientOverride() const;


    bool NoUpdate;
    CRoomRuntime* Owner;          // the room that draws this object
    // Scene of a script that sets the ambient colour, or null.
    CThornScene* AmbientSource;
    bool LitAmbient;             // uses the ambient light of the room or script
    bool LitDynamic;             // uses the lights of LightGroup
    bool Fog;
    bool EnvMap;                 // drawn with an environment map
    bool RunningLights;          // draws its running lights
    unsigned char LightGroup;
    unsigned char Layer;          // signed; lower layers are drawn first
    RoomRenderMode RenderMode;

    float FloorHeight;            // height of the plane that gets the shadow
    // Released by the destructor.
    std::vector<Archetype::CliMaterialEntry*> MaterialEntries;
};

// Every CRoomObject, in the order of creation.
std::list<CRoomObject*>& GetRoomObjectList();

void DestroyRoomRuntime(CRoomRuntime* runtime);

// Null for a null room.
ICamera* GetRoomRuntimeCamera(const CRoomRuntime* runtime);

class CRoomCamera;
CRoomCamera* GetRoomRuntimeRoomCamera(const CRoomRuntime* runtime);

// A place for a character in the room and the character that stands there, or null.
class CharacterProperties;
struct CharPlaceInfo;
struct CCharacterObject;
enum CharacterRole : int;
struct RoomCharPlacement
{
    CharPlaceInfo* Info;
    CCharacterObject* Character;
};

class CObjectProp;

// SnapCamera, TrackCamera and TrackScriptCamera move the camera of the room to the cameras of its
// ini file. This function is called when a movement ends.
typedef void(__cdecl* RoomCameraDoneCallback)(void* context, bool aborted);

// The player's ship plays the landing script in the next room that starts its scenes.
void RoomControlSetLandingPending(bool value);

// The objects are not deleted.
void ClearRoomObjectList();

// A pad of the room and the ship on it.
struct RoomShipPad
{
    // Puts the player's ship on the pad.
    void CreatePlayerShip();
    // Puts the ship of the package goodID on the pad.
    void CreateForSaleShip(TradeGoodID goodID);

    CRoomRuntime* Room = nullptr;
    ShipPlaceInfo* Place = nullptr;
    std::unique_ptr<CObjectShip> Ship;
    std::unique_ptr<CDealerShipObject> ForSale;
};

struct RoomShipPadTable
{
    RoomShipPadTable();
    // Deletes the ships.
    ~RoomShipPadTable();

    void Init();
    // Creates the pads, then puts the player's ship and the ships that the dealer sells on them.
    void Build(CRoomRuntime* runtime, const ClientMarket* market);
    bool HasLandingScript() const;
    // Plays the landing script of the player's ship when RoomControlSetLandingPending asked for it.
    // Returns true when it did.
    bool PlayLanding();

    std::vector<RoomShipPad> Pads;
    int Count;
    int PlayerPad;                  // -1 = none

private:
    RoomShipPadTable(const RoomShipPadTable&) = delete;
    RoomShipPadTable& operator=(const RoomShipPadTable&) = delete;
};

enum RoomSceneFlag
{
    // The start script was looked for. This happens once per room.
    ROOM_START_SCRIPT_CHECKED = 0,
    // Another script plays first; the start script waits for ROOM_START_SCRIPT_REQUESTED.
    ROOM_ENTRY_SCRIPT_STARTED = 1,
    // Set by RequestCharacterScripts.
    ROOM_START_SCRIPT_REQUESTED = 2,
    // A start script was played, so the text on arrival is not shown.
    ROOM_START_SCRIPT_RAN = 3,
};

// Owner is null, so that no room draws the runtime itself.
struct CRoomRuntime : public CRoomObject, public CEventHandler
{
    CRoomRuntime();
    ~CRoomRuntime() override;

    void Update(double deltaSeconds) override;

    // USER_CANCEL ends a camera movement at once.
    bool OnEvent(unsigned msgID) override;

    // Loads the room.
    static CRoomRuntime* Create(RoomData* room);

    UniverseBaseID GetBaseID() const { return m_BaseID; }
    BaseRoomID GetRoomID() const { return m_RoomID; }
    RoomData* GetRoom() const { return m_Room; }
    CRoomCamera* GetCamera() const { return m_Camera; }
    // Allows the player to skip the camera movement.
    void SetCameraMoveSkippable(bool value) { m_CameraMoveSkippable = value; }
    bool HasStartScriptRan() const { return m_SceneFlags[ROOM_START_SCRIPT_RAN]; }

private:
    static const int CHARACTER_SLOTS = 64;

    UniverseBaseID m_BaseID;
    BaseRoomID m_RoomID;
    RoomData* m_Room;
    // The room's main prop; set by LoadProps.
    InstanceIndex m_MainInstance{};
    unsigned long m_MainScript{};
    AnimScriptSet m_Scripts;
    unsigned long m_AnimationPlaybacks[RoomData::ANIMATION_SLOTS]; // ANIM_PLAYBACK_NONE = none
    // Lights of the ini file.
    std::vector<GFLightWrapper*> m_RoomLights;
    // Lights of the current frame, with those of scripts.
    std::vector<GFLightWrapper*> m_FrameLights;
    ColorRGB m_FrameAmbient;
    CRoomCamera* m_Camera;
    std::vector<RoomCharPlacement> m_Placements;
    // Indexed by RoomSceneFlag.
    bool m_SceneFlags[4];
    std::unique_ptr<CCharacterObject> m_Characters[CHARACTER_SLOTS];
    std::vector<std::unique_ptr<CObjectProp>> m_Props;
    std::vector<FlashLight*> m_Flashlights;
    RoomShipPadTable m_ShipPads;
    // The scene scripts by type.
    std::vector<RoomSceneScript> m_SceneAmbient;
    std::vector<RoomSceneScript> m_SceneTraffic;
    std::vector<RoomSceneScript> m_SceneOnce;
    std::vector<std::unique_ptr<CRoomButton>> m_Controllers;
    // The camera movement in progress, in seconds: from the camera at its start to a camera of the
    // ini file.
    bool m_CameraMoving;
    float m_CameraMoveDuration{};
    // The player can end the movement.
    bool m_CameraMoveSkippable;
    float m_CameraMoveElapsed{};
    RoomCameraView m_CameraFrom{};
    RoomCameraView m_CameraTo{};
    RoomCameraDoneCallback m_CameraDone{};
    void* m_CameraDoneContext{};
    // Number of the last Camera_Track_<n> of TrackScriptCamera.
    int m_TrackCameraIndex;

public:
    // Draws the object with its lights, in the way that RenderMode says.
    void DrawObject(const CRoomObject* object);

    // Draws the shadow of instance on the plane at height, when shadows are enabled and the room
    // has a shadow light.
    void DrawShadow(unsigned long instance, float height, bool fixedShadow);

    // Sets the fog, the ambient light and the lights for object.
    void LightObject(const CRoomObject* object);

    CCharacterObject* FindCharacterByKey(unsigned key);

    // The character on the place of the player, or null.
    CCharacterObject* PlayerCharacter();

    CCharacterObject* FindCharacterByRole(CharacterRole role);

    // name is the segment of the setpoint name of the character's place.
    CCharacterObject* FindCharacterByName(const char* name);

    // Creates the character, or updates it when the room already has it. Ignores characters of
    // other rooms and those without a costume.
    void UpdateCharacter(const CharacterProperties& props);

    CObjectProp* FindProp(const char* name);

    // The room deletes the prop.
    void AddProp(CObjectProp* prop);

    bool IsCameraMoving() const;

    void ClearCameraMoving();

    // Activates every button with this location or behaviour.
    void NotifyControllers(int buttonType);
    bool SnapCamera(const char* cameraName);
    bool TrackCamera(const char* cameraName, RoomCameraDoneCallback done, void* doneContext);
    void UpdateCameraMove(float delta);
    bool TrackScriptCamera(bool stepForward, RoomCameraDoneCallback done, void* doneContext,
                           bool repeatIfThere);

    // The next Update looks for a start script.
    void RequestCharacterScripts();

    // Starts the scripts of the room.
    void PlayScenes();

    void Draw();

    void LoadProps();
    void DeleteCharacter(int slot);

    // Looks for a character with an autoplay behaviour; the last one is used.
    bool FindStartScript(int* outCharacterKey, int* outBehaviorKey);

    // A start script replaces the scripts of the landing, the goods cart and the characters.
    void StartScenes();
    void UpdateButtons(float delta);
    void StartAnimations();
    void BuildButtons();
    void LoadFlashlights();
    void CollectLights(ICamera* /*Camera*/);

    bool HasLandingScript() const;

private:
    // The camera already stands at this camera of the ini file.
    bool IsCameraAt(const char* cameraName) const;

    const RoomCameraInfo* FindRoomDataCamera(const char* cameraName) const;
    // Jumps to the end of the movement and calls m_CameraDone.
    void FinishCameraMove();
    void RunStartScript(int characterKey, int behaviorKey);
    // Runs the start script unless the room has already looked for one.
    void CheckStartScript();
    // type is an AmbientScriptType.
    void AddSceneScript(int type, const char* path, bool soundsUseFade);
};
