// A room of a base: its objects, lights, camera and ship pads.
//
// Retail: freelancer.exe, Client\gf\RoomControl.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Interface/EventHandler.h"
#include "AnimScriptSet.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Math/Math3D.h"
#include <list>
#include <stdint.h>
#include <vector>
#include "Common/ColorRGB.h"
#include "Common/RoomData.h"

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

// An object that a room draws. All objects are in one global list. CRoomRuntime::Draw draws the
// objects whose Owner is the room, in the order of their layers; the tick of the base calls Update
// unless NoUpdate is set.
struct CRoomObject
{
    explicit CRoomObject(CRoomRuntime* owner);
    virtual ~CRoomObject();
    virtual bool UsesRoomAmbient();
    virtual void SetFloorHeight(float value);
    virtual float GetFloorHeight();
    virtual void Update(double deltaSeconds) = 0;
    virtual InstanceIndex GetEngineInstance();
    // The three passes of CRoomRuntime::Draw.
    virtual void DrawOpaque(ICamera* camera);
    virtual void DrawTranslucent(ICamera* camera);
    virtual void DrawEffects(ICamera* camera);
    // Sent by the hotspot of the object, with its cookie and the position of the cursor.
    virtual void OnHotspotEnter(unsigned long cookie, int const* point);
    virtual void OnHotspotLeave(unsigned long cookie, int const* point);
    virtual void OnHotspotClick(unsigned long cookie, int const* point);

    // The ambient colour of AmbientSource (0..255), or null.
    int const* GetAmbientOverride() const;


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
ICamera* GetRoomRuntimeCamera(CRoomRuntime* runtime);

class CRoomCamera;
CRoomCamera* GetRoomRuntimeRoomCamera(CRoomRuntime* runtime);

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
typedef void(__cdecl* RoomCameraDoneCallback)(void* context, void* param2, bool param3);

// The player's ship plays the landing script in the next room that starts its scenes.
void RoomControlSetLandingPending(bool value);

// The objects are not deleted.
void ClearRoomObjectList();

// A pad of the room and the ship on it.
struct RoomShipPad
{
    // Deletes the ships.
    void Clear();
    // Puts the player's ship on the pad.
    void CreatePlayerShip();
    // Puts the ship of the package goodID on the pad.
    void CreateForSaleShip(unsigned goodID);

    CRoomRuntime* Room;
    ShipPlaceInfo* Place;
    CObjectShip* Ship;
    CDealerShipObject* ForSale;
};

struct RoomShipPadTable
{
    RoomShipPadTable();
    // Deletes the ships.
    ~RoomShipPadTable();

    void Init();
    // Creates the pads, then puts the player's ship and the ships that the dealer sells on them.
    void Build(CRoomRuntime* runtime, ClientMarket* market);
    bool HasLandingScript() const;
    // Plays the landing script of the player's ship when RoomControlSetLandingPending asked for it.
    // Returns true when it did.
    bool PlayLanding();

    std::vector<RoomShipPad> Pads;
    int Count;
    int PlayerPad;                  // -1 = none

private:
    RoomShipPadTable(RoomShipPadTable const&) = delete;
    RoomShipPadTable& operator=(RoomShipPadTable const&) = delete;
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

    unsigned GetBaseID() const { return m_BaseID; }
    unsigned GetRoomID() const { return m_RoomID; }
    RoomData* GetRoom() const { return m_Room; }
    CRoomCamera* GetCamera() const { return m_Camera; }
    // Allows the player to skip the camera movement.
    void SetCameraMoveSkippable(bool value) { m_CameraMoveSkippable = value; }
    bool HasStartScriptRan() const { return m_SceneFlags[ROOM_START_SCRIPT_RAN]; }

private:
    static const int CHARACTER_SLOTS = 64;
    static const int PROP_SLOTS = 128;
    static const int LIGHT_SLOTS = 128;
    static const int FLASHLIGHT_SLOTS = 512;
    static const int CONTROLLER_SLOTS = 128;
    static const int ROOM_SCENE_SLOTS = 16;

    unsigned m_BaseID;
    unsigned m_RoomID;
    RoomData* m_Room;
    // The room's main prop; set by LoadProps.
    InstanceIndex m_MainInstance{};
    unsigned long m_MainScript{};
    AnimScriptSet m_Scripts;
    unsigned long m_AnimationPlaybacks[RoomData::ANIMATION_SLOTS]; // ANIM_PLAYBACK_NONE = none
    // Lights of the ini file.
    GFLightWrapper* m_RoomLights[LIGHT_SLOTS];
    int m_RoomLightCount;
    // Lights of the current frame, with those of scripts.
    GFLightWrapper* m_FrameLights[LIGHT_SLOTS];
    int m_FrameLightCount;
    ColorRGB m_FrameAmbient;
    int m_SingleLightIndex;               // index into m_RoomLights
    bool m_SingleLight;
    CRoomCamera* m_Camera;
    std::vector<RoomCharPlacement> m_Placements;
    // Indexed by RoomSceneFlag.
    bool m_SceneFlags[4];
    CCharacterObject* m_Characters[CHARACTER_SLOTS];
    CObjectProp* m_Props[PROP_SLOTS];
    int m_PropCount;
    FlashLight* m_Flashlights[FLASHLIGHT_SLOTS];
    int m_FlashlightCount;
    RoomShipPadTable m_ShipPads;
    // Paths of the scene scripts by type, malloc'd, and whether their sounds follow the audio fade.
    char* m_SceneAmbient[ROOM_SCENE_SLOTS];
    bool m_SceneAmbientSoundsUseFade[ROOM_SCENE_SLOTS];
    int m_SceneAmbientCount;
    char* m_SceneTraffic[ROOM_SCENE_SLOTS];
    bool m_SceneTrafficSoundsUseFade[ROOM_SCENE_SLOTS];
    int m_SceneTrafficCount;
    char* m_SceneOnce[ROOM_SCENE_SLOTS];
    bool m_SceneOnceSoundsUseFade[ROOM_SCENE_SLOTS];
    int m_SceneOnceCount;
    CRoomButton* m_Controllers[CONTROLLER_SLOTS];
    int m_ControllerCount;
    // The camera movement in progress, in seconds: from the camera at its start to a camera of the
    // ini file.
    bool m_CameraMoving;
    float m_CameraMoveDuration{};
    // The player can end the movement.
    bool m_CameraMoveSkippable;
    float m_CameraMoveElapsed{};
    Quaternion m_CameraToQuat{};
    Vector m_CameraToPos{};
    float m_CameraToHalfFovX{};
    float m_CameraToZNear{};
    float m_CameraToZFar{};
    Quaternion m_CameraFromQuat{};
    Vector m_CameraFromPos{};
    float m_CameraFromHalfFovX{};
    float m_CameraFromZNear{};
    float m_CameraFromZFar{};
    RoomCameraDoneCallback m_CameraDone{};
    void* m_CameraDoneContext{};
    void* m_CameraDoneB{};
    // Number of the last Camera_Track_<n> of TrackScriptCamera.
    int m_TrackCameraIndex;

public:
    // Draws the object with its lights, in the way that RenderMode says.
    void DrawObject(CRoomObject* object);

    // Draws the shadow of instance on the plane at height, when shadows are enabled and the room
    // has a shadow light.
    void DrawShadow(unsigned long instance, float height, bool fixedShadow);

    // Sets the fog, the ambient light and the lights for object.
    void LightObject(CRoomObject* object);

    CCharacterObject* FindCharacterByKey(unsigned key);

    // The character on the place of the player, or null.
    CCharacterObject* PlayerCharacter();

    CCharacterObject* FindCharacterByRole(CharacterRole role);

    // name is the segment of the setpoint name of the character's place.
    CCharacterObject* FindCharacterByName(char const* name);

    // Creates the character, or updates it when the room already has it. Ignores characters of
    // other rooms and those without a costume.
    void UpdateCharacter(CharacterProperties const& props);

    CObjectProp* FindProp(char const* name);

    // Does nothing when the room is full.
    void AddProp(CObjectProp* prop);

    bool IsCameraMoving();

    void ClearCameraMoving();

    // Activates every button with this location or behaviour. Does nothing unless param2 is 3.
    void NotifyControllers(int param1, int param2, int buttonType);
    bool SnapCamera(char const* cameraName);
    bool TrackCamera(char const* cameraName, RoomCameraDoneCallback done, void* doneContext,
                     void* param4);
    void UpdateCameraMove(float delta);
    bool TrackScriptCamera(bool stepForward, RoomCameraDoneCallback done, void* doneContext,
                           void* param4, bool repeatIfThere);

    // The next Update looks for a start script.
    void RequestCharacterScripts();

    // Starts the scripts of the room.
    void PlayScenes();

    void Draw();

    void ClearButtons();
    void DeleteButtons();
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

    bool HasLandingScript();

private:
    // The camera already stands at this camera of the ini file.
    bool IsCameraAt(char const* cameraName);

    RoomCameraInfo const* FindRoomDataCamera(char const* cameraName);
    // Sets the start and the end of a movement. Returns the far plane at the start.
    float SetCameraMoveEnds(RoomCameraInfo const* info);
    void ApplyRoomCameraFrame(Matrix const& orient, Vector const* pos, float halfFovX,
                              float zNear, float zFar);
    void RunStartScript(int characterKey, int behaviorKey);
    // type is an AmbientScriptType.
    void AddSceneScript(int type, char const* path, bool soundsUseFade);
};
