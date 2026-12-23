// IDeformable: characters whose skin follows a skeleton. See docs/re/deformable2.md.
//
// Retail: Deformable2.dll.

#pragma once

#include "EngBase/EngBase.h"

// DeformAimDesc::Flags.
enum IkAimFlag
{
    IK_AIM_TARGET_IS_POINT = 0x1,      // TargetPos is a point, otherwise a direction
    IK_AIM_AXIS_X = 0x4,              // this axis of the joint points to the target
    IK_AIM_AXIS_Y = 0x8,
    IK_AIM_AXIS_Z = 0x10,
    IK_AIM_POSITION_TARGET = 0x20,
    IK_AIM_ORIENTATION_TARGET = 0x40,
    IK_AIM_NO_CLAMP = 0x80,           // no joint limits, no pull to the start rotation
    IK_AIM_KEEP_OUTGOING = 0x100,     // the present animation goes on during the aim
};

// Turns a chain of joints to a target. The target is borrowed until StopAim. The LockCount numbers
// of the joints that must not turn follow this struct in memory.
struct DeformAimDesc
{
    char const* Name;
    long RootPart;       // the joint above the first one that turns
    long EndPart;        // the last joint of the chain
    unsigned long Flags;
    Vector* TargetPos;
    Matrix* TargetOrient;
    float Damping;
    int LockCount;
};

struct DeformLODDesc
{
    // Only used when DeformPartDesc::Path is null: the file system and the name of the part file.
    // The file system can be null too.
    IComponentFactory* FileSystem;
    char const* Name;
    float Fraction;                // written by Create
};

struct DeformPartDesc
{
    int LODCount;           // in: largest number to load, out: number loaded
    DeformLODDesc* LODs;
    int UnusedZero;         // 0; not read
    char const* Path;       // can be null
    unsigned long Flags;    // 2: leave out LOD 0, 1: only LOD 0
    // The skin of a LOD with a number below this follows the bones.
    unsigned long LODLimit;
};

struct DeformPartTable
{
    int Count;
    DeformPartDesc* Entries;
};

typedef void(__cdecl* HardpointUserFn)(InstanceIndex, char const*, void*);

struct IDeformable : IDAComponent
{
    // Writes the number of the loaded LODs and their fractions to parts. sinkContext is used for
    // each Play without one.
    virtual Genresult DACOM_API Create(void** outInstance, DeformPartTable* parts, void* forwardSink,
                                       void* sinkContext, void* unused) = 0;
    virtual Genresult DACOM_API CreateAlias(void** outInstance, DeformPartTable* parts,
                                            void* forwardSink, void* sinkContext,
                                            void* unused) = 0;
    virtual Genresult DACOM_API Destroy(void* instance) = 0;
    // Starts an animation on the root bone. *out is its handle or -1. The numbers are passed as
    // the bits of a float. A negative heading keeps the present one.
    virtual Genresult DACOM_API Play(void* instance, int* out, void* animScript, const char* animName,
                                     void* startTime, void* blendDuration, void* speed,
                                     void* weight, void* eventFlags, void* heading,
                                     void* sinkContext) = 0;
    // Like Play, but the given joint stays where it is.
    virtual Genresult DACOM_API PlayAlt(void* instance, int* out, void* animScript, const char* animName,
                                        void* startTime, void* blendDuration, void* speed,
                                        void* weight, void* eventFlags, void* heading,
                                        InstanceIndex joint) = 0;
    virtual Genresult DACOM_API DestroyAll(void* instance) = 0;
    virtual Genresult DACOM_API DestroyHandle(void* instance, int handle) = 0;
    // *out is for StopAim.
    virtual Genresult DACOM_API StartAim(void* instance, void** out, const DeformAimDesc* aimDesc,
                                          float blendDuration) = 0;
    virtual Genresult DACOM_API StopAim(void* instance, void* node) = 0;
    // lodIDs has one number for each part. After a change all parts are skinned again.
    virtual Genresult DACOM_API SetLOD(void* instance, float dt, int* lodIDs) = 0;
    virtual Genresult DACOM_API Draw(void* instance, void* camera, void* lodIDs, void* renderArg,
                                       int* outLOD, unsigned int flags) = 0;
    virtual Genresult DACOM_API GetFirstBone(void* instance, int* out) = 0;
    virtual Genresult DACOM_API SetPosePos(void* instance, const Vector* pos) = 0;
    virtual Genresult DACOM_API SetPoseOri(void* instance, const Matrix* ori) = 0;
    virtual Genresult DACOM_API SetHeight(void* instance, float height) = 0;
    // Animations and aims that have not ended.
    virtual Genresult DACOM_API GetListCount(void* instance, int* out) = 0;
    // out has the handle of each animation and aim.
    virtual Genresult DACOM_API CopyList(void* instance, int* out) = 0;
    virtual Genresult DACOM_API GetOffset(void* instance, float* out) = 0;
    virtual Genresult DACOM_API WalkHardpoints(void* instance, HardpointUserFn userFn,
                                               void* userData) = 0;
    // out has nine numbers; see MESH_STAT_PART_COUNT and the following.
    virtual Genresult DACOM_API GetMeshStats(void* instance, unsigned int* out) = 0;
    virtual Genresult DACOM_API GetBoundSphere(void* instance, float* outRadius,
                                                 Vector* outCenter) = 0;
};
