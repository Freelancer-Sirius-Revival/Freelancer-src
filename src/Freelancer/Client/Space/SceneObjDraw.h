// Draws the scene in space, and lights its objects.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp and Gameobj.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"

struct CSpaceCamera;
struct ICamera;
struct CNebulaEffect;
struct CEngineLight;
struct IObjInspect;
class CClientGameobj;
class CClientEquippedObj;


double SpaceEffectPerfOneMinus();

// Sets the ambient light, the fog of nebula (can be null) and the nearby lights. fogFactor is the
// part of the nebula's ambient colour.
void SpaceApplyObjectLighting(Vector const* pos3, float radius, ICamera* camera, CNebulaEffect* nebula,
                              float fogFactor, bool includeDynamicLights);

// value is an environment map name or the bits of a cloak opacity. False when the engine has no
// IFLAppearance or refuses.
bool SetAppearanceInstanceValue(InstanceIndex instID, void* value);
bool GetAppearanceOverrideMaterial(unsigned long index, void** out);

// The layers of CGameCamera::DrawScene. Most also have an option of their own.
enum SceneLayer
{
    SCENE_LAYER_ALL = 0xffff,
    SCENE_LAYER_BACKGROUND = 0x1,   // star sphere
    SCENE_LAYER_SHIPS = 0x20,
    SCENE_LAYER_SOLARS = 0x40,      // planets, suns and other large solars
    SCENE_LAYER_PROJECTILES = 0x80, // missiles, mines and countermeasures
    SCENE_LAYER_EFFECTS = 0x100,
    SCENE_LAYER_DEBRIS = 0x400,
    SCENE_LAYER_LOOT = 0x800
};

// Up to maxSlots lights, the longest range first.
int SpaceCollectNearbyLights(CEngineLight** outSlots, int maxSlots, float const* pos3, float radius,
                             bool includeDynamicLights);

// Meters. Distant solars, the star sphere and asteroid bands are drawn up to here ([Space]
// distant_far_plane).
extern float g_DistantFarPlane;

// Sets the draw range of [Space] default_draw_range.
void SpaceResetFarClip();

// [SystemInfo] space_farclip, at least 1000. The draw range is 1000 less.
void SpaceSetFarClip(float farClip);

// How far the camera is inside the nebula that controls the scene.
enum FieldEnclosure
{
    FIELD_ENCLOSURE_NONE = 0,
    FIELD_ENCLOSURE_PARTIAL = 1,
    FIELD_ENCLOSURE_INSIDE = 2
};

// The nebula that controls the scene, null without one.
CNebulaEffect* GetSpaceFieldController();
FieldEnclosure GetSpaceFieldEnclosure();
float GetSpaceFieldRadiusSq();

void SpaceDrawQueueRelease();
