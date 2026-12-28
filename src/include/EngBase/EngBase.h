// The interfaces of the engine: archetypes and instances, animation, channels and hardpoints.
//
// Retail: EngBase.dll and Deformable2.dll.

#pragma once


#include "DACOM/DACOM.h"
#include "EngBase/HardpointInfo.h"
#include "EngBase/IEngineInstance.h"
#include "Decomp/BitCast.h"

struct IFileSystem;
struct IChannelArchetype;

#include <cstddef>
#include <cstring>

// The joint types. The hardpoint files name them Fix, Pris, Rev, Cyl, Sphere, Trans and Loose.
enum EngineJointType
{
    JOINT_TYPE_FIX = 0,
    JOINT_TYPE_PRIS = 1,
    JOINT_TYPE_REV = 2,
    JOINT_TYPE_CYL = 3,
    JOINT_TYPE_SPHERE = 4,
    JOINT_TYPE_TRANS = 5,
    JOINT_TYPE_LOOSE = 6,
};

// The joint between an instance and its parent. A fixed joint takes its translation from ChildPos.
struct EngineJointBlock
{
    unsigned long Type;   // or 0xFFFFFFFF without a joint
    Vector ParentPos;     // the hardpoint of the parent
    Vector ChildPos;      // the hardpoint of the child
    Matrix Orient;        // parent * child hardpoint orientation
    // The second form is used by the inverse kinematics of characters.
    union
    {
        struct
        {
            Vector Axis;
            float Minimum;    // radians or metres
            float Maximum;
            // The second limits: the slide of a cylindrical joint. The other joints leave them
            // unset.
            unsigned long Min2;
            unsigned long Max2;
        };
        struct
        {
            float RollMin;   // of a sphere joint
            float RollMax;
            float UnusedZero; // 0; not read
            float YawMin;
            float YawMax;
            float PitchMin;
            float PitchMax;
        };
    };
};

enum RelatedInstanceFlags : unsigned long
{
    RELATED_DESCENDANTS = 0,
    RELATED_CHILDREN = 1,
};

// The extent of one part or of the part with all its children.
enum InstanceExtentFlags : unsigned long
{
    INSTANCE_EXTENT_SUBTREE = 0,
    INSTANCE_EXTENT_SELF = 1,
};

// Normally the parents are updated first and then all children.
enum InstanceUpdateFlags : unsigned long
{
    INSTANCE_UPDATE_SELF_ONLY = 0x1,
    INSTANCE_UPDATE_COMPONENTS = 0x2,
    INSTANCE_UPDATE_SKIP_ANCESTORS = 0x8,
};

using ConstraintEnumProc = bool(__cdecl*)(ArchetypeIndex, ArchetypeIndex, const EngineJointBlock*, void*);

struct IEngine : IDAComponent
{
    virtual Genresult DACOM_API LoadEngineComponents(IDAComponent* systemContainer) = 0;
    // Null returns the number of components. The callback returns 0 to stop.
    virtual unsigned long DACOM_API EnumerateEngineComponents(
        int(__cdecl* callback)(const char*, void*)) = 0;
    virtual Genresult DACOM_API NotifyEngineComponents(float deltaSeconds) = 0;
    virtual Genresult DACOM_API SetSearchPath(const char* path) = 0;
    virtual Genresult DACOM_API QuerySearchPath(char* dest, unsigned long maxChars) = 0;
    virtual Genresult DACOM_API SetFilesystem(IDAComponent* newPath) = 0;
    // The caller releases it. It is the component manager when no search path is set.
    virtual Genresult DACOM_API GetSearchPath(IDAComponent** out) const = 0;
    // Without a factory, DACOM opens an absolute path and the search path any other.
    virtual Genresult DACOM_API CreateFileSystem(const char* path, IFileSystem** out,
                                                IComponentFactory* factory) = 0;
    // A name without a CRC receives a new, unused one.
    virtual ArchetypeIndex DACOM_API CreateCompoundArchetype(NameKey const* name) = 0;
    // Returns an existing archetype with this name, or loads it.
    virtual ArchetypeIndex DACOM_API CreateArchetypeHandle(NameKey const* name,
                                                           IFileSystem* fileSystem) = 0;
    virtual ArchetypeIndex DACOM_API DuplicateArchetype(ArchetypeIndex archIn,
                                                  NameKey const* name) = 0;
    virtual unsigned long DACOM_API AddRefHandle(ArchetypeIndex handle) = 0;
    virtual unsigned long DACOM_API ReleaseHandle(ArchetypeIndex handle) = 0;
    virtual NameKey* DACOM_API GetArchetypeName(NameKey* out,
                                                    ArchetypeIndex handle) = 0;
    // The caller releases the handle.
    virtual ArchetypeIndex DACOM_API FindArchetype(NameKey const* name) = 0;
    // Returns the answer of the first component that has one.
    virtual Genresult DACOM_API QueryEngineComponent(ArchetypeIndex archetype, const char* iid,
                                                     void** out) = 0;
    virtual bool DACOM_API IsCompoundArchetype(ArchetypeIndex handle) const = 0;
    // The callback returns false to stop.
    virtual Genresult DACOM_API EnumerateArchetypeConstraints(
        ArchetypeIndex handle, ConstraintEnumProc callback, void* context) = 0;
    // The callback receives the parent, the child, 0 and context.
    virtual Genresult DACOM_API EnumerateArchetypeChildren(
        ArchetypeIndex handle,
        int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, int, void*),
        void* context) = 0;
    // Without callbacks the engine gives the instance its own transform. The caller keeps the
    // ownership of callbacks.
    virtual InstanceIndex DACOM_API CreateInstanceFromName(NameKey const* name,
                                                           IFileSystem* fileSystem,
                                                           IEngineInstance* callbacks) = 0;
    virtual InstanceIndex DACOM_API CreateInstance(ArchetypeIndex handle,
                                                   IEngineInstance* callbacks) = 0;
    virtual Genresult DACOM_API DestroyInstance(InstanceIndex instance) = 0;
    // The caller releases the handle.
    virtual ArchetypeIndex DACOM_API GetInstanceArchetype(InstanceIndex instance) = 0;
    // The name of the part in its parent; a root has none.
    virtual NameKey* DACOM_API GetInstanceName(NameKey* out,
                                                   InstanceIndex instance) = 0;
    // flags: InstanceUpdateFlags.
    virtual Genresult DACOM_API UpdateInstance(InstanceIndex instance, unsigned long flags,
                                              float deltaSeconds) = 0;
    // callbacks is borrowed. Null gives the instance a transform of the engine with the present
    // state.
    virtual Genresult DACOM_API SetInstanceTransform(InstanceIndex instance,
                                                     IEngineInstance* callbacks) = 0;
    virtual Genresult DACOM_API GetInstanceTransformObject(InstanceIndex instance,
                                                           IEngineInstance** out) const = 0;
    virtual Genresult DACOM_API QueryInstance(InstanceIndex instance, const char* iid,
                                              void** out) = 0;
    virtual Genresult DACOM_API SetInstanceUserData(InstanceIndex instance,
                                                    void* value) = 0;
    virtual void* DACOM_API GetInstanceUserData(InstanceIndex instance) const = 0;
    // flags: InstanceExtentFlags. The centre is in the space of the instance.
    virtual Genresult DACOM_API SetInstanceExtent(InstanceIndex instance, unsigned long flags,
                                                 float extent, const Vector* center) = 0;
    virtual Genresult DACOM_API GetInstanceExtent(InstanceIndex instance, unsigned long flags,
                                                 float* outExtent, Vector* outCenter) = 0;
    // These functions call the IEngineInstance of the instance.
    virtual void DACOM_API SetInstancePosition(InstanceIndex instance,
                                               const Vector* position) = 0;
    virtual const Vector* DACOM_API GetInstancePosition(InstanceIndex instance) const = 0;
    virtual void DACOM_API SetInstanceOrientation(InstanceIndex instance,
                                                  const Matrix* orient) = 0;
    virtual const Matrix* DACOM_API GetInstanceOrientation(InstanceIndex instance) const = 0;
    virtual void DACOM_API SetInstanceMatrix(InstanceIndex instance,
                                             const Transform* xform) = 0;
    virtual const Transform* DACOM_API GetInstanceTransform(InstanceIndex instance) const = 0;
    // Return a zero vector.
    virtual float* DACOM_API GetIdentityMatrix(void* unused) const = 0;
    virtual float* DACOM_API GetIdentityMatrix2(void* unused) const = 0;
    virtual void DACOM_API SetTransformUser(InstanceIndex instance, unsigned long user) = 0;
    virtual unsigned long DACOM_API GetTransformUser(InstanceIndex instance) const = 0;
    virtual bool DACOM_API CreateJoint(InstanceIndex parent, InstanceIndex child,
                                       const EngineJointBlock* joint) = 0;
    virtual bool DACOM_API DestroyJoint(InstanceIndex parent,
                                        InstanceIndex child) = 0;
    virtual EngineJointBlock* DACOM_API GetInstanceRelative(InstanceIndex instance) = 0;
    virtual bool DACOM_API SetJointParams(InstanceIndex instance, unsigned long index,
                                          const float* values) = 0;
    virtual bool DACOM_API GetJointParams(InstanceIndex instance, unsigned long index,
                                          float* out) = 0;
    // Iterates over the instances without a parent. -1 gives the first one and marks the end.
    virtual InstanceIndex DACOM_API FindMappedInstance(InstanceIndex instance) = 0;
    virtual InstanceIndex DACOM_API GetInstanceParent(InstanceIndex instance) const = 0;
    // INVALID_INSTANCE_INDEX as the cursor gives the first instance and marks the end. flags:
    // RelatedInstanceFlags.
    virtual InstanceIndex DACOM_API GetRelatedInstance(InstanceIndex from, unsigned long flags,
                                                       InstanceIndex cursor) const = 0;
    virtual InstanceIndex DACOM_API GetInstanceRoot(InstanceIndex instance) = 0;
    // The name belongs to the archetype. Null when there is no such child.
    virtual const char* DACOM_API FindArchetypeChild(ArchetypeIndex handle,
                                                     ArchetypeIndex childHandle) const = 0;
};

#ifndef FREELANCER_IENGINECOMPONENT
#define FREELANCER_IENGINECOMPONENT
// A component of the engine. It is told of every archetype and instance.
struct IEngineComponent : IDAComponent
{
    virtual int DACOM_API Initialize() = 0;
    virtual int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) = 0;
    // The first argument is the new archetype.
    virtual int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype,
                                             ArchetypeIndex oldArchetype) = 0;
    virtual int DACOM_API DestroyArchetype(ArchetypeIndex archetype) = 0;
    virtual int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* name, void** out) = 0;
    virtual int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) = 0;
    virtual int DACOM_API DestroyInstance(InstanceIndex instance) = 0;
    virtual int DACOM_API UpdateInstance(InstanceIndex instance, float deltaSeconds) = 0;
    virtual int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) = 0;
    virtual int DACOM_API Notify(float deltaSeconds) = 0;
};
#endif

// A float in an argument that is declared as a pointer.
inline void* AsOpaqueDword(float value)
{
    return BitCast<void*>(value);
}

inline void* AsOpaqueDword(int value)
{
    return (void*)((ptrdiff_t)value);
}

inline void* AsOpaqueDword(unsigned long value)
{
    return (void*)value;
}

struct ChannelBinding;

// The name of a script or an animation.
typedef void(__cdecl* AnimNameProc)(const char* name, void* context);
// The callback releases the channel.
typedef void(__cdecl* AnimChannelProc)(IChannelArchetype* channel, void* context);
// Returns 0 to stop.
typedef unsigned char(__cdecl* AnimObjectProc)(void* channel, void* context);

// Special values for a start time.
constexpr float CHANNEL_TIME_END = -1.0f;
constexpr float CHANNEL_TIME_RESUME = -2.0f;
constexpr unsigned long PLAY_FLAG_REVERSE = 0x1;
constexpr unsigned long PLAY_FLAG_LOOP = 0x2;

struct IAnimation2 : IDAComponent
{
    virtual void* DACOM_API OpenScript(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API CloseScript(void* script) = 0;
    // The longest channel, bound or not; 0 for an unknown playback.
    virtual float DACOM_API GetPlaybackDuration(unsigned long playbackID) = 0;
    // The longest channel of the animation; -1 when there is none with this name.
    virtual float DACOM_API GetNamedDuration(void* script, const char* name) = 0;
    virtual Genresult DACOM_API EnumScriptNames(AnimNameProc callback, void* script,
                                                void* context) = 0;
    // -2 when there is no animation with this name. The callback releases each channel.
    virtual Genresult DACOM_API EnumChannels(AnimChannelProc callback, void* script,
                                              const char* name, void* context) = 0;
    // Binds the channels; StartPlayback starts them. 0xffffffff for an unknown name. sink is an
    // IChannelSink. An animation with an event channel on the root needs one.
    virtual unsigned long DACOM_API CreatePlayback(void* script, InstanceIndex root, const char* name,
                                               void* sink, void* sinkContext) = 0;
    virtual Genresult DACOM_API DestroyPlayback(unsigned long playbackID) = 0;
    // flags: PLAY_FLAG_*. xform is the reference frame of a pose.
    virtual unsigned long DACOM_API StartPlayback(unsigned long playbackID, unsigned long flags,
                                                  float time, float speed, float blendDuration,
                                                  float scale, float translationScale,
                                                  const Transform* xform) = 0;
    // All channels continue with the state of the longest one.
    virtual unsigned long DACOM_API ResumePlayback(unsigned long playbackID) = 0;
    virtual unsigned long DACOM_API ApplyChannels(unsigned long playbackID) = 0;
    // The channels take their pose before they stop.
    virtual unsigned long DACOM_API StopPlayback(unsigned long playbackID) = 0;
    // Moves the channels to the time. They do not stop.
    virtual unsigned long DACOM_API SetPlaybackTime(unsigned long playbackID, float time) = 0;
    // The current time of the longest channel.
    virtual float DACOM_API GetPlaybackTime(unsigned long playbackID) = 0;
    // True when no channel of the playback is active.
    virtual bool DACOM_API IsPlaybackFinished(unsigned long playbackID) = 0;
    virtual unsigned long DACOM_API SetPlaybackPosition(unsigned long playbackID, const Vector* pos) = 0;
    virtual unsigned long DACOM_API SetPlaybackOrientation(unsigned long playbackID,
                                                           const Matrix* extra) = 0;
    virtual bool DACOM_API HasObject(unsigned long playbackID, void const* object) = 0;
    // Reads the first position channel.
    virtual bool DACOM_API GetSampledPosition(unsigned long playbackID, Vector* outPos,
                                              Vector* outSampledPos) = 0;
    virtual unsigned long DACOM_API AddPlaybackPosition(unsigned long playbackID,
                                                        const Vector* delta) = 0;
    // The name of the animation, which belongs to the script, or null.
    virtual const char* DACOM_API GetPlaybackName(unsigned long playbackID) = 0;
    // False, without writing out, when the animation has no root height.
    virtual bool DACOM_API GetPlaybackRootHeight(unsigned long playbackID,
                                                 float* out) = 0;
    virtual bool DACOM_API GetNamedRootHeight(void* script, const char* name,
                                              float* out) = 0;
    // Returns the pointer of the channel.
    virtual unsigned long DACOM_API FindObject(unsigned long playbackID, const ChannelBinding* binding) = 0;
    // key is the playback root or the cookie of a channel.
    virtual void DACOM_API MixerWalk(unsigned long key, float dt) = 0;
    virtual unsigned long DACOM_API MixerWalkAll(float time) = 0;
    virtual void* DACOM_API CreateEmptyScript() = 0;
    virtual unsigned long DACOM_API AddScriptNames(void* script, IFileSystem* fileSystem,
                                                   const char** names, int count) = 0;
    virtual unsigned long DACOM_API RemoveScriptNames(void* script, const char** names,
                                                    int count) = 0;
    virtual unsigned long DACOM_API EnumFsScripts(AnimNameProc callback, IFileSystem* fileSystem,
                                                  void* context) = 0;
    virtual unsigned long DACOM_API HasScriptName(void* script, const char* name) = 0;
    virtual unsigned long DACOM_API GetScriptNameCount(void* script, unsigned long* out) = 0;
    virtual unsigned long DACOM_API EnumObjects(AnimObjectProc callback, unsigned long playbackID,
                                                 void* context) = 0;
    virtual unsigned long DACOM_API RegisterHandle(unsigned long key) = 0;
    virtual unsigned long DACOM_API HasHandle(unsigned long key, bool* out) = 0;
    // 0, or 0xffffffff for an unknown key.
    virtual unsigned long DACOM_API UnregisterHandle(unsigned long key) = 0;
    // The instance that CreatePlayback got, or INVALID_INSTANCE_INDEX for an unknown playback.
    virtual InstanceIndex DACOM_API GetPlaybackRoot(unsigned long playbackID) = 0;
};

using CIAnimation = IAnimation2;

static const unsigned long TYPED_TYPE_SCALAR = 1;
static const unsigned long TYPED_TYPE_VECTOR = 2;
static const unsigned long TYPED_TYPE_QUAT = 4;
static const unsigned long TYPED_TYPE_POS_QUAT = 6;
static const unsigned long TYPED_TYPE_BASE = 8;

static const unsigned long BIND_KIND_JOINT = 0;
static const unsigned long BIND_KIND_OBJECT = 1;
static const unsigned long BIND_KIND_ROOT = 2;

// ChannelPlayHeader::LoopFlags.
static const unsigned long LOOP_FLAG_LOOP = 0x2;
static const unsigned long LOOP_FLAG_PING_PONG = 0x4;
static const unsigned long LOOP_FLAG_POSE_AXIS_X = 0x8;
static const unsigned long LOOP_FLAG_POSE_AXIS_Y = 0x10;
static const unsigned long LOOP_FLAG_POSE_AXIS_Z = 0x20;
static const unsigned long LOOP_FLAG_BIND_AS_AT_START = 0x40; // use the first reference frame
static const unsigned long LOOP_FLAG_KEEP_OUTGOING = 0x80;

struct IChannelSink;

// The sink and its context belong to the caller.
struct ChannelBinding
{
    unsigned long Kind;
    IChannelSink* Sink;
    void* SinkContext;
    InstanceIndex Instance;
};

struct ChannelPlayHeader
{
    float StartTime;         // or CHANNEL_TIME_END or CHANNEL_TIME_RESUME
    unsigned long LoopFlags;
    float Rate;              // negative for reverse
    float BlendDuration;     // seconds
    float Scale;
    float TranslationScale;
    const Transform* PlayTransform; // optional reference frame
};

// Receives the sample of a channel.
struct IChannelOwner
{
    virtual bool Apply(float* sampled, unsigned long channelKey, const ChannelBinding* binding,
                                float time) = 0;
};
// The payload belongs to the channel.
struct ChannelEventKey
{
    float Time;
    const unsigned char* Payload;
};

// The keys passed since the last update, in playback order. Keys after the 64th are lost.
struct ChannelKeyBatch
{
    ChannelEventKey Keys[64];
    unsigned long Count;
};
// context is ChannelBinding::SinkContext.
struct IChannelSink
{
    virtual void DACOM_API OnKeys(unsigned long channelKey, void const* context,
                                  ChannelKeyBatch const* batch) = 0;
    // The meaning of the arguments is not known.
    virtual void DACOM_API OnOpaqueNotification(void const* argumentA, void const* argumentB) = 0;
    virtual void DACOM_API OnLoop(unsigned long channelKey, Transform* xform,
                                  void const* context) = 0;
};

struct IChannel : IDAComponent
{
    virtual unsigned long DACOM_API CreateTyped(void* owner, unsigned long type,
                                           const ChannelBinding* binding, long mixerKey) = 0;
    virtual unsigned long DACOM_API CreateFromObject(void* object, const ChannelBinding* binding, long mixerKey) = 0;
    virtual unsigned long DACOM_API Destroy(unsigned long key) = 0;
    // The caller releases the object. An unknown key leaves *out unchanged.
    virtual unsigned long DACOM_API GetObject(unsigned long key, void** out) = 0;
    virtual bool DACOM_API Play(unsigned long key, const ChannelPlayHeader* header) = 0;
    // Applies the pose of the present time first.
    virtual bool DACOM_API Stop(unsigned long key) = 0;
    // Seconds; -1 for an unknown key.
    virtual float DACOM_API GetTime(unsigned long key) = 0;
    virtual bool DACOM_API SetTime(unsigned long key, float time) = 0;
    virtual Genresult DACOM_API SetScale(unsigned long key, float scale) = 0;
    virtual float DACOM_API GetScale(unsigned long key) = 0;
    virtual Genresult DACOM_API SetPosition(unsigned long key, const Vector* pos) = 0;
    virtual Genresult DACOM_API SetOrientation(unsigned long key, const Matrix* extra) = 0;
    virtual bool DACOM_API InMixer(unsigned long key) = 0;
    // An unknown key gives a binding without an object.
    virtual ChannelBinding* DACOM_API GetBinding(ChannelBinding* out, unsigned long key) = 0;
    virtual Genresult DACOM_API AddPosition(unsigned long key, const Vector* delta) = 0;
    // False for reverse playback and for an unknown key.
    virtual bool DACOM_API IsPlayingForward(unsigned long key) = 0;
};

struct IRootData : IDAComponent
{
    // Applies one pose and stops the playback. False when the animation has no position channel.
    virtual bool DACOM_API ApplyPose(unsigned long playbackID, Vector* outSampledPos,
                                     unsigned long flags, float time, float speed,
                                     float blendDuration, float scale,
                                     float translationScale) = 0;
};

// In the order in which they were added, in lower case.
typedef void(__cdecl* HardpointEnumProc)(char const* name, void* context);

struct IHardpoint : IDAComponent
{
    // An unknown name leaves *out unchanged.
    virtual bool DACOM_API GetHardpoint(ArchetypeIndex handle, NameKey const* key,
                                        HardpointInfo* out) = 0;
    virtual bool DACOM_API AddHardpoint(ArchetypeIndex handle, NameKey const* key,
                                        const HardpointInfo* data) = 0;
    virtual Genresult DACOM_API EnumerateHardpoints(HardpointEnumProc callback,
                                                    ArchetypeIndex handle,
                                                    void* context) = 0;
    // Returns 0 on success.
    virtual unsigned long DACOM_API ConnectHardpoints(InstanceIndex instA, NameKey const* keyA,
                                                      InstanceIndex instB,
                                                      NameKey const* keyB) = 0;
    // The name in lower case, or null.
    virtual char const* DACOM_API FindHardpoint(ArchetypeIndex handle,
                                                unsigned long const* crc) = 0;
};

// A key of a position and orientation channel.
struct PosQuatSample
{
    Vector Pos;
    Quaternion Quat;
};
static_assert(offsetof(PosQuatSample, Quat) == 0xC, "pos/quat sample Quat");
static_assert(sizeof(PosQuatSample) == 7 * sizeof(float), "pos/quat sample is seven floats");

// The keys of one channel.
struct IChannelArchetype : IDAComponent
{
    virtual Genresult DACOM_API Load(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API GetDuration(float* out) = 0;
    virtual Genresult DACOM_API GetFlags(unsigned long* out) = 0;
    virtual Genresult DACOM_API Sample(float time, const unsigned char** outA,
                                        const unsigned char** outB, float* alpha) = 0;
    virtual Genresult DACOM_API SamplePair(float time, const unsigned char** outLo,
                                            const unsigned char** outHi, float* timeLo,
                                            float* timeHi, float* alpha) = 0;
    // The first or the last frame; it belongs to the channel.
    virtual Genresult DACOM_API GetFrame(bool last, const unsigned char** out) const = 0;
    // The keys between the two times, without the ends, in playback order. *count includes the
    // keys that did not fit.
    virtual Genresult DACOM_API CollectRange(float time0, float time1, ChannelEventKey* outKeys,
                                                unsigned long capacity, unsigned long* count) = 0;
    // As CollectRange, for the keys at exactly this time.
    virtual Genresult DACOM_API CollectAt(float time, ChannelEventKey* outKeys, unsigned long capacity,
                                             unsigned long* count) = 0;
};
