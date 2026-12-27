// The current system on the client: entering and leaving it, its file, its nebulae, its background,
// its music and the update of everything around the ships.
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

// A mesh of the background. It is not released with the layer.
struct StarSphereLayer
{
    CMeshHolder Holder;
    CacheString Name;

    // On the first call.
    void Load();
};

// [Background]. The old key file also sets the complex stars.
enum StarSphereLayerIndex
{
    STAR_SPHERE_LAYER_NEBULAE,
    STAR_SPHERE_LAYER_BASIC_STARS,
    STAR_SPHERE_LAYER_COMPLEX_STARS,
    STAR_SPHERE_LAYER_COUNT
};

// The layers that are drawn.
enum StarSphereQuality
{
    STAR_SPHERE_QUALITY_OFF = 0,
    STAR_SPHERE_QUALITY_NEBULAE = 1,
    STAR_SPHERE_QUALITY_BASIC_STARS = 2,   // nebulae and basic stars
    STAR_SPHERE_QUALITY_COMPLEX_STARS = 3  // nebulae and complex stars
};

struct StarSphereBackground
{
    StarSphereLayer Layers[STAR_SPHERE_LAYER_COUNT];
    StarSphereQuality CurrentQuality;
    StarSphereQuality DesiredQuality; // from the option for the background

    StarSphereBackground();
    ~StarSphereBackground();

    // Loads what the quality needs.
    void Render(CSpaceCamera* camera);
};

extern StarSphereBackground g_StarSphereBackground;

// Only with the options for the background and the stars.
void StarSphereDraw(CSpaceCamera* camera);

// 0 to 1.
void StarSphereApplyDetail(float value);

// [Ambient] color, and the result of StarSysAmbientColor.
extern unsigned char g_StarSysAmbientRGB[3];
extern unsigned char g_StarSysAmbientWorkRGB[3];

Universe::ISystem const* StarSysGetSystem();

// 0 without a system.
StarSystemID StarSysGetActiveSystemID();

std::list<CNebulaEffect*>& StarSysNebulaList();

// The nebula at pos, or null. outFactor: 0 to 1, how deep pos is inside; may be null. hint is
// tested first.
CNebulaEffect* StarSysFindNebula(Vector const* pos, float* outFactor, CNebulaEffect* hint);

// The fog colour of the nebula when pos is fully inside one, otherwise space_color.
void StarSysGetFogColor(Vector const* pos, unsigned char* outRGB);

// [System] space_color
unsigned char const* StarSysSpaceColor();

// [Ambient] color and the option for ambient light. The next call overwrites the result.
unsigned char const* StarSysAmbientColor();

// Loads the system.
void StarSysEnter(StarSystemID systemID);

void StarSysUpdate(float dt);

// The message is loaded for this system.
bool StarSysHasVoiceMessage(unsigned voiceID, unsigned msgID);
// Holds the message until the system is left.
void StarSysPreloadVoiceMessage(unsigned voiceID, unsigned msgID);

// Music set by a mission. fade in seconds.
void StarSysSetMusicOverride(unsigned spaceMusic, unsigned dangerMusic, unsigned battleMusic,
                             unsigned overrideMusic, float fade, bool playOnce);
void StarSysClearMusicOverride();

// Starts the battle music when the player and a hostile object hit each other.
void StarSysNoteDamage(IObjRW const* victim, DamageList const* damage);
// Starts the battle music when the player selects a hostile target.
void StarSysNoteTargetChange(unsigned shipID);

// Seconds from now.
void StarSysSuppressPlayerCollisions(double seconds);

// The player's ship stays. Null is allowed.
void StarSysLeave(IObjRW* player);
void StarSysLeaveWithoutPlayer();

enum AttitudeClass : int
{
    ATTITUDE_HOSTILE = -1,
    ATTITUDE_NEUTRAL = 0,
    ATTITUDE_FRIENDLY = 1,
};

// The attitude of viewer toward target, so pass (player, other) for the attitude of another ship
// toward the player. Neutral for a missing object or a failed query.
struct IObjInspect;
AttitudeClass GetAttitudeClass(IObjInspect const* target, IObjInspect const* viewer);
// Members of the player's group count as neutral when their reputation is hostile.
bool IsPlayerGroupMember(IObjInspect const* playerShip, IObjInspect const* other);
