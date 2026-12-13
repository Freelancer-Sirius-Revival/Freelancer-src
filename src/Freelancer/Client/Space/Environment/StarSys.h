// The per-system hub: entering a system loads the system ini, keeps the preload lists that pin
// archetypes, sounds and voice lines for the stay, owns the nebula list, the [TexturePanels]
// shape DB and the background star sphere, and ticks nebulae, texture panels, asteroid fields,
// space dust and the music state every frame.
//
// Retail: freelancer.exe, Client\space\StarSys.cpp and StarSphere.h.

#pragma once

#include "Common/Archetype.h"
#include "Common/Universe.h"
#include "Common/Graphics/MeshHolder.h"

#include <list>

struct CNebulaEffect;
struct CSpaceCamera;
class Vector;
struct IObjRW;
struct DamageList;


namespace Universe
{
    struct ISystem;
}

// ------------------------------------------------------------------------ StarSphere.h

// One background layer: a mesh holder plus the name of its mesh. A bare object handle, not an
// Object3D: its destructor releases nothing.
struct StarSphereLayer
{
    CMeshHolder Holder;
    CacheString Name;

    // Load the layer's mesh when it is not bound yet.
    void Load();
};

// Mesh slots named by [Background]. The legacy file key also sets the complex stars.
enum StarSphereLayerIndex
{
    STAR_SPHERE_LAYER_NEBULAE,
    STAR_SPHERE_LAYER_BASIC_STARS,
    STAR_SPHERE_LAYER_COMPLEX_STARS,
    STAR_SPHERE_LAYER_COUNT
};

// StarSphereBackground::DesiredQuality / CurrentQuality: which of the three layers are loaded.
enum StarSphereQuality
{
    STAR_SPHERE_QUALITY_OFF = 0,          // no layer
    STAR_SPHERE_QUALITY_NEBULAE = 1,      // the nebulae layer
    STAR_SPHERE_QUALITY_BASIC_STARS = 2,   // nebulae and basic stars
    STAR_SPHERE_QUALITY_COMPLEX_STARS = 3  // nebulae and complex stars
};

struct StarSphereBackground
{
    StarSphereLayer Layers[STAR_SPHERE_LAYER_COUNT];
    int CurrentQuality;
    int DesiredQuality; // written by the star_sphere perf option

    StarSphereBackground();
    ~StarSphereBackground();

    // Load the layers the desired quality needs, then draw them.
    void Render(CSpaceCamera* camera);
};

extern StarSphereBackground g_StarSphereBackground;

// Draw the background when GAME_OPT_BACKGROUND_GROUP and GAME_OPT_STARS are on.
void StarSphereDraw(CSpaceCamera* camera);

// The `star_sphere` perf option (IDS 0x57b): pick the desired quality.
void StarSphereApplyDetail(float value);

// ------------------------------------------------------------------------ StarSys.cpp

// [Ambient] color, and the working copy StarSysAmbientColor computes from it.
extern unsigned char g_StarSysAmbientRGB[3];
extern unsigned char g_StarSysAmbientWorkRGB[3];

// The current system.
Universe::ISystem const* StarSysGetSystem();

// The current system's id, 0 when there is none.
unsigned StarSysGetActiveSystemID();

// The nebula list.
std::list<CNebulaEffect*>& StarSysNebulaList();

// The nebula whose ZoneExteriorFactor at pos is > 0; hint is tried first.
// outFactor (may be null) receives the factor, 0 when none.
CNebulaEffect* StarSysFindNebula(Vector const* pos, float* outFactor, CNebulaEffect* hint);

// The fog colour at pos: the nebula's fog colour * 255 when a nebula covers pos with a factor
// >= 1, else the system's space_color.
void StarSysGetFogColor(Vector const* pos, unsigned char* outRGB);

// The [System] space_color bytes.
unsigned char const* StarSysSpaceColor();

// Ambient bytes + GAME_OPT_AMBIENT, clamped at 0xff, in g_StarSysAmbientWorkRGB.
unsigned char const* StarSysAmbientColor();

// Enter the system: bind the current system, PhySys, the system INI and the preload lists.
void StarSysEnter(unsigned systemID);

// Per-frame tick.
void StarSysUpdate(float dt);

// Is (voice, msg) on the [Archetype] voice preload list?
bool StarSysHasVoiceMessage(unsigned voiceID, unsigned msgID);
// Acquire the voice message and append it to that list (the body is the file-local
// PreloadVoiceLine). Also called by the NN voice queue.
void StarSysPreloadVoiceMessage(unsigned voiceID, unsigned msgID);

// Set the scripted music override with its fade and no-fade flag.
void StarSysSetMusicOverride(unsigned spaceMusic, unsigned dangerMusic, unsigned battleMusic,
                             unsigned overrideMusic, float fade, bool noFadeFlag);
// Drop the music override.
void StarSysClearMusicOverride();

// A hit between victim and the object the damage record names; flags battle music when one
// side is the player and the other is hostile to it.
void StarSysNoteDamage(IObjRW* victim, DamageList const* damage);
// When shipID is the player ship, flag battle music if its current target is hostile.
void StarSysNoteTargetChange(unsigned shipID);

// Suppress player collision reporting for seconds from now.
void StarSysSuppressPlayerCollisions(double seconds);

// Leave the current system (StarSysLeaveWithoutPlayer passes a null player). Callers: the
// system-switch step and the space teardown (SpaceApp::Destroy), both in SpaceApp.cpp.
void StarSysLeave(IObjRW* player);
// StarSysLeave(nullptr). Retail caller: SpaceApp::Shutdown (SpaceApp.cpp).
void StarSysLeaveWithoutPlayer();

enum AttitudeClass
{
    ATTITUDE_HOSTILE = -1,
    ATTITUDE_NEUTRAL = 0,
    ATTITUDE_FRIENDLY = 1,
};

// The viewer's attitude towards the target. Pass (player, other) for the other object's
// attitude towards the player. A missing object or failed query counts as neutral.
struct IObjInspect;
int GetAttitudeClass(IObjInspect const* target, IObjInspect const* viewer);
// other is the ship of another player in the (multiplayer) group of playerShip.
bool IsPlayerGroupMember(IObjInspect const* playerShip, IObjInspect const* other);
// IsPlayerGroupMember with [Group] hostile_members_shown_neutral set: other counts as neutral
// where it would count as hostile. Callers: GetAttitudeClass, CClientShipGameobj::PickNextTarget.
bool IsGroupMemberShownNeutral(IObjInspect const* playerShip, IObjInspect const* other);
