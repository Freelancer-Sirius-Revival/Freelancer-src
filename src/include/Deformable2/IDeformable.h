// IDeformable, the DACOM contract of Deformable2.dll, with its aim, level-of-detail and part
// records.
//
// Retail: Deformable2.dll.

#pragma once

#include "EngBase/EngBase.h"

// DeformAimDesc::Flags, which become CIkEvent::m_AimFlags (bit 0 and the axis bits steer
// IkLookAt, 0x20 / 0x40 / 0x80 the solver).
enum IkAimFlag
{
    IK_AIM_TARGET_IS_POINT = 0x1,      // TargetPos is a point (else a direction)
    IK_AIM_AXIS_X = 0x4,              // the aim direction becomes column 0 of the look matrix
    IK_AIM_AXIS_Y = 0x8,              // ... column 1
    IK_AIM_AXIS_Z = 0x10,             // ... column 2
    IK_AIM_POSITION_TARGET = 0x20,    // position target
    IK_AIM_ORIENTATION_TARGET = 0x40, // orientation target (TargetOrient is a matrix)
    IK_AIM_NO_CLAMP = 0x80,           // no rest pull and no joint-limit clamp
    IK_AIM_KEEP_OUTGOING = 0x100,     // preserve the outgoing animation during the aim
};

// The event borrows the target position and orientation until StopAim. LockCount joint IDs
// follow this record in memory. The game passes zero and leaves all joints unlocked.
struct DeformAimDesc
{
    char const* Name;
    long RootPart;       // the chain's root (end effector's count_to_root-th ancestor)
    long EndPart;        // the end effector
    unsigned long Flags;
    Vector* TargetPos;   // the point or direction the aim follows
    Matrix* TargetOrient; // the orientation target
    float Damping;
    int LockCount;       // number of locked joint ids that follow the struct (freelancer passes 0)
};

// One level of detail of a DeformPartDesc; IDeformable::Create / CreateAlias read it and write
// Fraction back.
struct DeformLODDesc
{
    // Used only when the entry's Path is null: the part file is then Name opened through
    // FileSystem (DACOM_Acquire() when FileSystem is null too).
    IComponentFactory* FileSystem;
    char const* Name;
    float Fraction;                // written back: the "Fractions" value of each LOD loaded
};

struct DeformPartDesc
{
    int LODCount;           // in: the most LODs to load; out: how many were loaded
    DeformLODDesc* LODs;
    int Field_0x08;         // not read by Create / CreateAlias
    char const* Path;       // the part file, opened through DACOM_Acquire()
    unsigned long Flags;    // bit 1 (2): skip LOD 0; bit 0 (1): stop after LOD 0
    // A LOD whose index is below this (unsigned compare) has its bones skinned; the others keep
    // identity bones.
    unsigned long LODLimit;
};

// What the Parts argument of IDeformable::Create / CreateAlias points at (Create reads the
// count, then the entries; the client builds it at the head of EngineCharacterBodyDesc).
struct DeformPartTable
{
    int Count;
    DeformPartDesc* Entries;  // Count entries
};

// IDeformable, the interface of Deformable2.dll's deformable meshes (docs/re/deformable2.md).
struct IDeformable : IDAComponent
{
    // Load the parts and write the loaded LOD counts and fractions back to the table. Playbacks
    // started without a sink context get sinkContext.
    virtual Genresult DACOM_API Create(void** outInstance, DeformPartTable* parts, void* forwardSink,
                                       void* sinkContext, void* param5) = 0;
    // Always returns -1.
    virtual Genresult DACOM_API CreateUnused(void* param1, void* param2, void* param3, void* param4,
                                             void* param5, void* param6, void* param7) = 0;
    // Forward to Create with the same arguments.
    virtual Genresult DACOM_API CreateAlias(void** outInstance, DeformPartTable* parts,
                                            void* forwardSink, void* sinkContext,
                                            void* param5) = 0;
    virtual Genresult DACOM_API Destroy(void* instance) = 0;
    // Start animName of animScript on the root bone and write the animation handle to out. A
    // handle of -1 indicates failure. The floats go through as their bit patterns; a negative
    // heading keeps the current one; a null sinkContext takes the one given to Create.
    virtual Genresult DACOM_API Play(void* instance, int* out, void* animScript, const char* animName,
                                     void* startTime, void* blendDuration, void* speed,
                                     void* weight, void* eventFlags, void* heading,
                                     void* sinkContext) = 0;
    // Start a chain animation for the specified joint and return its handle through out.
    virtual Genresult DACOM_API PlayAlt(void* instance, int* out, void* animScript, const char* animName,
                                        void* startTime, void* blendDuration, void* speed,
                                        void* weight, void* eventFlags, void* heading,
                                        InstanceIndex joint) = 0;
    virtual Genresult DACOM_API DestroyAll(void* instance) = 0;
    virtual Genresult DACOM_API DestroyHandle(void* instance, int handle) = 0;
    // Read a DeformAimDesc and its trailing joint IDs. Pass the returned node to StopAim.
    virtual Genresult DACOM_API StartAim(void* instance, void** out, const DeformAimDesc* aimDesc,
                                          float blendDuration) = 0;
    virtual Genresult DACOM_API StopAim(void* instance, void* node) = 0;
    virtual Genresult DACOM_API Slot13(void* param1) = 0;
    virtual Genresult DACOM_API Slot14(void* param1) = 0;
    // Select one LOD per part. A change or an expired timer marks every part for skinning.
    virtual Genresult DACOM_API SetLOD(void* instance, float dt, int* lodIDs) = 0;
    virtual Genresult DACOM_API Draw(void* instance, void* camera, void* lodIDs, void* renderArg,
                                       int* outLOD, unsigned int flags) = 0;
    virtual Genresult DACOM_API Slot17(void* param1, void* param2, void* param3, void* param4) = 0;
    virtual Genresult DACOM_API GetFirstBone(void* instance, int* out) = 0;
    virtual Genresult DACOM_API SetPosePos(void* instance, const Vector* pos) = 0;
    virtual Genresult DACOM_API SetPoseOri(void* instance, const Matrix* ori) = 0;
    virtual Genresult DACOM_API Slot21(void* param1, void* param2) = 0;
    virtual Genresult DACOM_API Slot22(void* param1, void* param2) = 0;
    virtual Genresult DACOM_API Slot23(void* param1, void* param2) = 0;
    virtual Genresult DACOM_API SetHeight(void* instance, float height) = 0;
    virtual Genresult DACOM_API Slot25(void* param1, void* param2, void* param3, void* param4) = 0;
    // Remove expired events before counting the remaining entries.
    virtual Genresult DACOM_API GetListCount(void* instance, int* out) = 0;
    // Copy one event pointer per entry as an int, in list order.
    virtual Genresult DACOM_API CopyList(void* instance, int* out) = 0;
    virtual Genresult DACOM_API Slot28(void* param1, void* param2) = 0;
    virtual Genresult DACOM_API Slot29(void* param1, void* param2, void* param3, void* param4,
                                       void* param5, void* param6, void* param7, void* param8,
                                       void* param9) = 0;
    virtual Genresult DACOM_API Slot30(void* param1, void* param2) = 0;
    virtual Genresult DACOM_API Slot31(void* param1, void* param2) = 0;
    virtual Genresult DACOM_API Slot32(void* param1, void* param2) = 0;
    virtual Genresult DACOM_API Slot33(void* param1, void* param2, void* param3) = 0;
    virtual Genresult DACOM_API Slot34(void* param1, void* param2, void* param3, void* param4) = 0;
    // Read the instance's base height.
    virtual Genresult DACOM_API GetOffset(void* instance, float* out) = 0;
    virtual Genresult DACOM_API WalkHardpoints(void* instance, void* userFn,
                                               void* userData) = 0;
    // Fill nine words of mesh statistics, starting with the part count.
    virtual Genresult DACOM_API GetMeshStats(void* instance, unsigned int* out) = 0;
    virtual Genresult DACOM_API GetBoundSphere(void* instance, float* outRadius,
                                                 Vector* outCenter) = 0;
};
