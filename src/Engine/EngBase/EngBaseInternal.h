// Internal declarations of the engine and animation core: the Engine, Animation, Hardpoint and
// ChannelArchetype components, the archetype and instance tree, scripts, typed channels, the
// mixer nodes and playbacks.
//
// The public interfaces (IEngine, IAnimation2, IChannel, IHardpoint) are in
// src/include/EngBase/EngBase.h.
//
// Retail: EngBase.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "DACOM/AggregatedComponent.h"
#include "DACOM/CountedComponent.h"
#include "LuaProfile/LuaProfile.h"
#include "EngBase/EngBase.h"
#include "ChannelArch.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>

static const Genresult GR_E_FAIL = (Genresult)0x80004005;

static const char* const NAME_ENGINE = "Engine";
static const char* const NAME_ANIMATION = "Animation";
static const char* const NAME_HARDPOINT = "Hardpoint";
static const char* const NAME_CHANNEL_ARCHETYPE = "ChannelArchetype";
static const char* const NAME_SEARCH_PATH = "SearchPath";
static const char* const NAME_FILE_SYSTEM = "FileSystem";
static const char* const NAME_HARDPOINTS_FOLDER = "Hardpoints";
static const char* const NAME_CMPND = "Cmpnd";
static const char* const NAME_ROOT = "Root";
static const char* const NAME_PART_STAR = "Part*";
static const char* const NAME_CONS = "Cons";
static const char* const NAME_STAR = "*";
static const char* const NAME_FIX = "Fix";
static const char* const NAME_PRIS = "Pris";
static const char* const NAME_REV = "Rev";
static const char* const NAME_CYL = "Cyl";
static const char* const NAME_SPHERE = "Sphere";
static const char* const NAME_TRANS = "Trans";
static const char* const NAME_LOOSE = "Loose";
static const char* const NAME_POSITION = "Position";
static const char* const NAME_ORIENTATION = "Orientation";
static const char* const NAME_AXIS = "Axis";
static const char* const NAME_MIN = "Min";
static const char* const NAME_MAX = "Max";
static const char* const NAME_FIXED = "Fixed";
static const char* const NAME_REVOLUTE = "Revolute";
static const char* const NAME_PRISMATIC = "Prismatic";
static const char* const NAME_OBJECT_NAME = "Object name";
static const char* const NAME_FILE_NAME = "File name";
static const char* const NAME_SCRIPT = "Script";
static const char* const NAME_PARENT_DOT = "..";
static const char* const NAME_FRAMES = "Frames";
static const char* const NAME_CHANNEL = "Channel";
static const char* const NAME_HEADER = "Header";
// The type name in the open request of CChannelArchetypeObject::Load.
static const char* const NAME_DOS = "DOS";
static const char* const NAME_JOINT_MAP = "Joint map";
static const char* const NAME_OBJECT_MAP = "Object map";
static const char* const NAME_EVENT_MAP = "Event map";
static const char* const NAME_PARENT_NAME = "Parent name";
static const char* const NAME_CHILD_NAME = "Child name";
static const char* const NAME_ROOT_HEIGHT = "Root height";

// Flags in the channel Header file; they decide the frame stride.
static const unsigned long CHANNEL_FLAG_SCALAR = 0x1;
static const unsigned long CHANNEL_FLAG_POSITION = 0x2;
static const unsigned long CHANNEL_FLAG_QUAT = 0x4;
static const unsigned long CHANNEL_FLAG_SCALAR_ONLY = 0x8;
static const unsigned long CHANNEL_FLAG_ZERO_POS = 0x10;
static const unsigned long CHANNEL_FLAG_IDENT_QUAT = 0x20;
static const unsigned long CHANNEL_FLAG_COMP_QUAT3 = 0x40;
static const unsigned long CHANNEL_FLAG_COMP_AXIS = 0x80;
static const unsigned long CHANNEL_FLAG_COMP_QUAT4 = 0x100;
static const unsigned long CHANNEL_COMPRESS_MASK = 0x1F0;
static const unsigned long MIX_KIND_SCALAR = 1;
static const unsigned long MIX_KIND_VEC3 = 3;
static const unsigned long MIX_KIND_QUAT = 4;
static const unsigned long MIX_KIND_POS_QUAT = 7;
static const unsigned long CHANNEL_LOOP_FLAGS_MASK = 0xfe;

// Packed quaternion and rotation axis samples hold signed 16-bit components.
constexpr unsigned long PACKED_TRIPLE_BYTES = 3 * sizeof(short);
constexpr unsigned long PACKED_QUAT_BYTES = 4 * sizeof(short);

// Without the key time.
inline unsigned long ChannelFrameBytes(unsigned long flags)
{
    unsigned long bytes = 0;
    if ((flags & CHANNEL_FLAG_SCALAR) != 0)
        bytes = sizeof(float);
    if ((flags & CHANNEL_FLAG_POSITION) != 0)
        bytes += sizeof(Vector);
    if ((flags & CHANNEL_FLAG_QUAT) != 0)
        bytes += sizeof(Quaternion);
    if ((flags & CHANNEL_FLAG_SCALAR_ONLY) != 0)
        bytes = sizeof(float);
    if ((flags & CHANNEL_FLAG_COMP_QUAT3) != 0)
        bytes += PACKED_TRIPLE_BYTES;
    if ((flags & CHANNEL_FLAG_COMP_AXIS) != 0)
        bytes += PACKED_TRIPLE_BYTES;
    if ((flags & CHANNEL_FLAG_COMP_QUAT4) != 0)
        bytes += PACKED_QUAT_BYTES;
    return bytes;
}

// Order of a full joint state: translation, then a quaternion.
constexpr unsigned long JOINT_QUAT_OFFSET = 3;
constexpr unsigned long JOINT_STATE_FLOATS = JOINT_QUAT_OFFSET + 4;

// Position and number of the floats a joint type uses in EngineInstance::JointState and in the
// samples of a joint channel.
struct JointStateRange
{
    unsigned long First;
    unsigned long Count;
};

inline JointStateRange JointStateOf(unsigned long jointType)
{
    switch (jointType)
    {
    case JOINT_TYPE_PRIS:
    case JOINT_TYPE_REV:
        return {0, 1};
    case JOINT_TYPE_CYL:
        return {0, 2};
    case JOINT_TYPE_TRANS:
        return {0, 3};
    case JOINT_TYPE_SPHERE:
        return {JOINT_QUAT_OFFSET, 4};
    case JOINT_TYPE_LOOSE:
        return {0, JOINT_STATE_FLOATS};
    default:
        return {0, 0};  // FIX and no joint
    }
}

// A bit of CTypedChannel::PlayState.
static const unsigned long PLAY_STATE_PLAYING = 0x1;
static const float SHORT_TO_UNIT = 3.051851e-05f;
static const unsigned long MIXER_FLAG_DROP_OUTGOING = 0x1;
static const unsigned long MIXER_FLAG_POSE = 0x2;

// Bits of CTypedChannel::PlayFlags.
static const unsigned long CHANNEL_STATE_POSE_APPLIED = 0x1; // the pose was set by ApplyFromArchetype
static const unsigned long CHANNEL_STATE_AT_END = 0x2;       // sample the endpoint in the direction of play
static const unsigned long CHANNEL_STATE_TICKED = 0x4;       // the mixer already advanced the channel this frame

static const unsigned long ANIM_FIRST_PLAYBACK_ID = 0xED;

static const unsigned long INSTANCE_FLAG_OWNED_TRANSFORM = 2;

constexpr int FREE_BLOCK_LIMIT = 64;
constexpr float INVALID_EXTENT = -1.0f;
constexpr float NO_ANIMATION_TIME = -1.0f;

struct CAnimationObject;
struct CEngineObject;

// An entry of the engine's component lists.
struct EngineComponentEntry
{
    std::string Name;      // the [Engine] key name
    // An inner unknown (component list) or an IEngineComponent facet (engine-component list).
    IDAComponent* Object;
};

inline IEngineComponent* AsEngineComponent(IDAComponent* object)
{
    return static_cast<IEngineComponent*>(object);
}

// EngineObject.h and AnimationObject.h include this header and need the declarations above.
#include "EngineObject.h"
#include "AnimationObject.h"


void RegisterEngBaseComponents();

// ---- File-scope helpers shared between the EngBase source files ---------------------------

struct IFileSystem;


const unsigned long ANIM_FAILED = 0xFFFFFFFF;
const unsigned long INVALID_CHANNEL_KEY = 0xFFFFFFFF;
// EngineJointBlock::Type without a joint, and the type for an unknown joint name.
const unsigned long JOINT_TYPE_NONE = 0xFFFFFFFF;

// TypedChannel.cpp
bool IsTypedChannelType(unsigned long type);
void MixerBlendPosQuat(float* out, const float* left, const float* right, double alpha);
CTypedChannel* NewTypedChannelWithOwner(unsigned long type, IChannelOwner* owner);
CTypedChannel* NewTypedChannelWithArchetype(unsigned long type, CChannelArchetypeObject* archetype);

// Anim.cpp
unsigned long LoadAnimScriptNames(CAnimScript* script, IFileSystem* fileSystem);
unsigned long LoadAnimScriptsByNameList(CAnimScript* script, IFileSystem* fileSystem,
                                       const char** names, int count);
AnimNameEntry* FindAnimName(CAnimScript* script, unsigned long crc);
bool FindAnimHandle(unsigned long key);
unsigned long RegisterAnimHandle(unsigned long key);
void UnregisterAnimHandle(unsigned long key);
void ClearAnimHandles();

extern IEngine* g_AnimEngine;
