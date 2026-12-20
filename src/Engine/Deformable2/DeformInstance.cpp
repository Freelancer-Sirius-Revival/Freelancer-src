// CDeformInstance, one deformable character: its parts and LODs, the queue of animation and IK
// events (play, aim, channel callbacks), and drawing of the parts through the camera.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformableObject.cpp.

#include "Deformable2Internal.h"
#include "DeformMath.h"
#include "Decomp/BitCast.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Decomp/MsvcrtCompat.h"
#include "Math/X87Trig.h"

#include <cstddef>
#include <cstdarg>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

// Helpers local to this file.
namespace
{
    void AxisAngleToQuat(Quaternion* quat, const Vector& axis, float angle);

} // namespace

// Types and helpers local to this file.
namespace
{
    // Pair bone instances by hardpoint-name CRC for connection.
    struct HardpointInstancePair
    {
        InstanceIndex First;
        InstanceIndex Second;
    };

    struct HardpointConnectContext
    {
        std::map<unsigned long, HardpointInstancePair> Pairs;
        IHardpoint* Hardpoint;
    };

    // Pairs the two bones that carry the same hardpoint name and connects them.
    // Retail: 0x065f3540
    void __cdecl HardpointConnectCallback(InstanceIndex boneInst, char const* name, void* context)
    {
        HardpointConnectContext* ctx = static_cast<HardpointConnectContext*>(context);
        HardpointInstancePair unset;
        unset.First = INVALID_INSTANCE_INDEX;
        unset.Second = INVALID_INSTANCE_INDEX;
        std::pair<std::map<unsigned long, HardpointInstancePair>::iterator, bool> inserted =
            ctx->Pairs.insert(std::make_pair(DACOM_CRC::GetCRC32(name), unset));
        HardpointInstancePair* pair = &inserted.first->second;
        if (pair->First == INVALID_INSTANCE_INDEX)
        {
            pair->First = boneInst;
            return;
        }
        pair->Second = boneInst;
        NameKey keyA;
        keyA.Name = name;
        keyA.CRC = DACOM_CRC::GetCRC32(name);
        NameKey keyB;
        keyB.Name = name;
        keyB.CRC = DACOM_CRC::GetCRC32(name);
        if (ctx->Hardpoint->ConnectHardpoints(pair->First, &keyA, pair->Second, &keyB) == 0)
            return;

        char message[0x2000];
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
              FormatFdumpText(message, "Deformable: create: cannot connect parts %s<->%s",
                                  name, name));
    }

    const float RAND_TO_UNIT = 3.051851e-05f;

    // The error line of a part that makes Create fail, with the part's file name.
    void LogPartFailure(const char* path, const char* reason)
    {
        char message[0x2000];
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
              FormatFdumpText(message, "Deformable: create: part %s: %s; the character is not created",
                                  path, reason));
    }
} // namespace

// Stagger the first skin update across characters when a deformation rate is configured.
// Retail: 0x065f3650
CDeformInstance::CDeformInstance()
    : m_PartCount(0),
      m_Parts(nullptr),
      m_ListHead(nullptr),
      m_ListTail(nullptr),
      m_ListCount(0),
      m_ForwardSink(nullptr),
      m_DefaultScript(nullptr),
      m_BaseHeight(0.0f),
      m_RootHeightOffset(0.0f)
{
    if (g_DeformRate > 0.0f)
        m_TimeUntilSkin = (float)(rand()) * g_DeformRate * RAND_TO_UNIT;
    else
        m_TimeUntilSkin = g_DeformRate;
}

// Write the loaded LOD counts and fractions back to the caller, then join matching
// hardpoints and discard unattached non-root bones. A part that cannot be loaded frees every
// part and makes the result false.
// Retail: 0x065f36c0
bool CDeformInstance::ConnectParts(DeformPartTable* parts, void* forwardSink, void* defaultScript)
{
    m_ForwardSink = static_cast<IChannelSink*>(forwardSink);
    m_DefaultScript = defaultScript;
    m_PartCount = parts->Count;
    m_Parts = new DeformPart[(size_t)m_PartCount];

    DeformPartDesc* descs = parts->Entries;
    for (int partIndex = 0; partIndex < m_PartCount; ++partIndex)
    {
        if (!LoadPart(&descs[partIndex], m_Parts[partIndex]))
        {
            DestroyLoadedParts();
            return false;
        }
    }

    HardpointConnectContext context;
    context.Hardpoint = nullptr;
    if (g_Engine->QueryInterface(IID_IHardpoint, (void**)(&context.Hardpoint)) < 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
              "Deform: Unable to acquire IID_IHardpoint, unable to continue");
    }
    WalkHardpoints(&HardpointConnectCallback, &context);

    DestroyUnattachedBones();

    if (context.Hardpoint != nullptr)
    {
        context.Hardpoint->Release();
        context.Hardpoint = nullptr;
    }
    return true;
}

// Loads one part from entry into part: its file, skeleton, LOD holder, LOD fractions and
// meshes. Writes the loaded LOD count and fractions back to entry. A part whose file cannot be
// opened, whose skeleton cannot be loaded or that has no meshes fails: what was built for it is
// freed, the part keeps no holder and the result is false.
bool CDeformInstance::LoadPart(DeformPartDesc* entry, DeformPart& part)
{
    const char* path = entry->Path;
    IComponentFactory* factory = nullptr;
    if (path == nullptr)
    {
        factory = entry->LODs[0].FileSystem;
        path = entry->LODs[0].Name;
    }
    FileSystemDesc rootDesc;
    rootDesc.Init(path, FILE_SYSTEM_NAME);
    IFileSystem* rootFs = nullptr;
    Genresult created = 0;
    if (factory != nullptr)
        created = factory->CreateInstance(&rootDesc,
                                          (void**)(&rootFs));
    else
        created = DACOM_Acquire()->CreateInstance(&rootDesc,
                                                  (void**)(&rootFs));
    if (created < 0)
    {
        if (rootFs != nullptr)
        {
            rootFs->Release();
            rootFs = nullptr;
        }
        LogPartFailure(path, "cannot open the file");
        return false;
    }

    // A model path without a backslash (modded data) is the file name as a whole; a file
    // name without an extension stays intact here, but the mesh loop still writes through dot.
    char baseName[MAX_PATH];
    const char* const lastSlash = std::strrchr(path, '\\');
    std::strncpy(baseName, lastSlash != nullptr ? lastSlash + 1 : path, MAX_PATH);
    char* dot = std::strchr(baseName, '.');
    if (dot != nullptr)
    {
        dot[0] = '\0';
        dot[1] = '\0';
    }
    char skelName[0x100];
    _snprintf(skelName, 0x100, "skel_%s", baseName);

    Skeleton* skel = new Skeleton;
    FLODHolder* holder = nullptr;
    int loadedCount = 0;
    const char* failure = nullptr;
    if (!skel->Load(skelName, rootFs))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__, "couldnt load skeleton");
        failure = "cannot load the skeleton";
    }
    else
    {
        holder = new FLODHolder;
        if (!holder->AttachSkeleton(skel))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                  "couldnt create skeleton");
            failure = "cannot create the skeleton";
        }
        else
        {
            float fractions[8];
            int lodCap = 0;
            if (rootFs->OpenNode("MultiLevel") != 0)
            {
                unsigned int wanted = _countof(fractions);
                FileSystemDesc fractionDesc;
                fractionDesc.Init("Fractions", FILE_SYSTEM_NAME);
                const unsigned long handle = (unsigned long)rootFs->OpenByDesc(&fractionDesc);
                if (handle != NO_FILE_HANDLE)
                {
                    const unsigned int available =
                        rootFs->GetSize(handle, 0) >> 2;
                    if (available < wanted)
                        wanted = available;
                    unsigned long got = 0;
                    rootFs->Read(handle, fractions, wanted * sizeof(float), &got,
                                 0);
                    lodCap = (int)wanted;
                    rootFs->CloseFile(handle);
                }
            }
            else
            {
                lodCap = 1;
                fractions[0] = 1.0f;
            }
            if (lodCap > entry->LODCount)
                lodCap = entry->LODCount;

            if (lodCap <= 0)
            {
                entry->LODCount = 0;
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__, "no meshes found");
            }
            else
            {
                CDeformMesh* loaded[_countof(fractions)];
                WIN32_FIND_DATAA findData;
                const unsigned long finder =
                    (unsigned long)rootFs->FindFirst("Mesh*", &findData);
                if (finder != NO_FILE_HANDLE)
                {
                    unsigned int lodIndex = 0;
                    for (;;)
                    {
                        bool skip = false;
                        if (lodIndex == 0)
                            skip = (entry->Flags & 2) == 2;
                        else if ((entry->Flags & 1) == 1)
                            break;
                        if (!skip)
                        {
                            FileSystemDesc meshDesc;
                            meshDesc.Init(findData.cFileName, FILE_SYSTEM_NAME);
                            meshDesc.FindHandle = finder;
                            IFileSystem* meshFs = nullptr;
                            bool full = false;
                            if (rootFs->CreateInstance(&meshDesc,
                                                       (void**)(&meshFs)) >= 0)
                            {
                                dot[0] = (char)('0' + lodIndex);
                                const unsigned char skinned =
                                    (lodIndex < entry->LODLimit) ? 1 : 0;
                                CDeformMesh* mesh = LoadDeformMesh(holder, meshFs, baseName, skinned);
                                if (mesh != nullptr)
                                {
                                    loaded[loadedCount] = mesh;
                                    entry->LODs[loadedCount].Fraction = fractions[lodIndex];
                                    loadedCount += 1;
                                    full = loadedCount >= lodCap;
                                }
                            }
                            if (meshFs != nullptr)
                                meshFs->Release();
                            if (full)
                                break;
                        }
                        lodIndex += 1;
                        if (lodIndex == 0)
                            break;
                        if (rootFs->FindNext(finder, &findData) == 0)
                            break;
                    }
                    rootFs->FindClose(finder);
                }
                entry->LODCount = loadedCount;
                if (loadedCount > 0 && !part.BindMeshes(holder, loaded, loadedCount))
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                          __FILE__, __LINE__, "warning: couldnt create part.");
                }
            }
            if (loadedCount == 0)
                failure = "no meshes";
        }
    }
    // The skeleton reference taken at construction, then the root file system.
    skel->Release();
    if (rootFs != nullptr)
    {
        rootFs->Release();
        rootFs = nullptr;
    }
    if (failure == nullptr)
        return true;

    // The holder's bone instances go before its own reference, which frees the bone slots
    // the engine instances point at.
    if (holder != nullptr)
    {
        holder->DestroyBoneInstances();
        holder->Release();
    }
    LogPartFailure(path, failure);
    return false;
}

// Frees the parts of a Create that fails. The parts are not connected yet, so the bone instances
// of each loaded part go first, then the parts, last to first.
void CDeformInstance::DestroyLoadedParts()
{
    for (int partIndex = 0; partIndex < m_PartCount; ++partIndex)
    {
        if (m_Parts[partIndex].LOD != nullptr)
            m_Parts[partIndex].LOD->DestroyBoneInstances();
    }
    int index = m_PartCount;
    while (index > 0)
    {
        index -= 1;
        m_Parts[index].Reset();
    }
    delete[] m_Parts;
    m_Parts = nullptr;
    m_PartCount = 0;
}

// Destroys the engine instance of every non-root bone that ended up without a parent.
void CDeformInstance::DestroyUnattachedBones()
{
    for (int partIndex = 0; partIndex < m_PartCount; ++partIndex)
    {
        FLODHolder* lod = m_Parts[partIndex].LOD;
        int bone = 1;
        while (bone < lod->GetBindCursor())
        {
            CBoneRuntime* slot = &lod->GetBoneSlots()[bone];
            if (g_Engine->GetInstanceParent(slot->Instance) == INVALID_INSTANCE_INDEX)
            {
                g_Engine->DestroyInstance(slot->Instance);
                slot->Instance = INVALID_INSTANCE_INDEX;
            }
            bone += 1;
        }
    }
}

void CDeformInstance::UnlinkListNode(IkListNode* node)
{
    if (node->Prev == nullptr)
        m_ListHead = node->Next;
    else
        node->Prev->Next = node->Next;
    if (node->Next == nullptr)
        m_ListTail = node->Prev;
    else
        node->Next->Prev = node->Prev;
    m_ListCount -= 1;
}

namespace
{
    // Aim nodes own their event. Animation nodes hold an ID owned by the playback map.
    void DestroyNodePayload(IkListNode* node)
    {
        if (node->Kind != IK_NODE_ANIMATION)
        {
            delete node->Event;
            node->Event = nullptr;
            return;
        }
        g_Animation->DestroyScript(node->PlaybackID);
        node->PlaybackID = NO_IK_PLAYBACK;
    }
} // namespace

// Destroy all playback payloads before unlinking any nodes, then release parts in reverse order.
// Retail: 0x065f3ed0
void CDeformInstance::Teardown()
{
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        DestroyNodePayload(node);
        node = node->Next;
    }
    while (m_ListCount != 0)
    {
        IkListNode* head = m_ListHead;
        UnlinkListNode(head);
        delete head;
    }

    if (m_Parts != nullptr)
    {
        InstanceIndex root = RootBone().Instance;
        if (root != INVALID_INSTANCE_INDEX)
            g_Engine->DestroyInstance(root);
        // Last to first.
        int index = m_PartCount;
        while (index > 0)
        {
            index -= 1;
            m_Parts[index].Reset();
        }
        delete[] m_Parts;
        m_Parts = nullptr;
    }
    m_PartCount = 0;
}

InstanceIndex CDeformInstance::RootBoneInstance() const
{
    if (m_Parts == nullptr)
        return INVALID_INSTANCE_INDEX;
    return RootBone().Instance;
}


// Draw visible parts and combine their sphere classifications with the root's renderer result.
// Different visible classifications collapse to SPHERE_STRADDLING.
// Retail: 0x065f4070
void CDeformInstance::DrawParts(void* /*lodIDs*/, ICamera* camera, int* outLOD, void* renderArg,
                                unsigned long flags)
{
    *outLOD = 0;
    if (m_PartCount <= 0)
        return;
    static_assert(sizeof(ICamera*) == sizeof(float), "the radius shares the camera's slot");
    float radius;
    BitCopy(radius, camera);
    Vector center = {0.0f, 0.0f, 0.0f};
    int index = 0;
    do
    {
        DeformPart* const part = &m_Parts[index];
        part->BoundSphere(&radius, &center);
        const Transform* const view = camera->GetViewTransform();
        Vector viewCenter;
        AcquireMathEngine()->TransformXform(viewCenter,
                                            *view,
                                            center);
        Vector probe = viewCenter;
        const int rank = camera->ClassifySphere(&probe, radius);
        if (rank > SPHERE_TOO_SMALL)
            part->DrawLive(camera, renderArg);
        if (index == 0)
            *outLOD = rank;
        else if (*outLOD != rank)
        {
            if (*outLOD < rank)
                *outLOD = rank;
            if (*outLOD >= SPHERE_STRADDLING)
                *outLOD = SPHERE_STRADDLING;
        }
        index += 1;
    } while (index < m_PartCount);

    if (*outLOD < SPHERE_STRADDLING)
        return;
    const InstanceIndex bone = RootBoneInstance();
    // Submit the root instance and merge its renderer rank into the LOD result.
    const int rank = g_Renderer->RenderInstance(
        camera, bone, 1.0f, flags | DRAW_NO_CULL | DRAW_PICK_SWITCH, nullptr, renderArg);
    if (*outLOD == rank)
        return;

    if (*outLOD < rank)
        *outLOD = rank;
    if (*outLOD >= SPHERE_STRADDLING)
        *outLOD = SPHERE_STRADDLING;
}


void CDeformInstance::LinkListNode(IkListNode* node)
{
    IkListNode* oldTail = m_ListTail;
    m_ListTail = node;
    if (oldTail == nullptr)
        m_ListHead = node;
    else
        oldTail->Next = node;
    node->Prev = oldTail;
    node->Next = nullptr;
    m_ListCount += 1;
}

// Start playback on the root bone. A negative twist takes the heading from the current pose.
// Retail: 0x065f41d0
int CDeformInstance::PlayAnim(void* name, void* extra, void* startTime, void* blendDuration,
                              void* speed, void* weight, void* eventFlags, void* heading,
                              void* scriptOrNull)
{
    SweepExpiredList();
    int boneHandle = -1;
    if (m_Parts != nullptr)
        boneHandle = (int)(
            (ptrdiff_t)(RootBone().Instance));
    void* script = scriptOrNull;
    if (script == nullptr)
        script = m_DefaultScript;
    const int handle = (int)(g_Animation->PlayScript(
        name, boneHandle, (const char*)extra,
        this, script));
    if (handle == -1)
        return -1;

    CBoneRuntime* bone = m_Parts[0].LOD->GetBoneSlots();
    const Vector* bonePos =
        &bone->LocalTransform.translation;
    Vector vec = {0.0f, 0.0f, 0.0f};
    const float sampleTime = FloatFromOpaqueDword(startTime);
    if (sampleTime > 0.0f)
    {
        IRootData* root = nullptr;
        if (g_Animation->QueryInterface(IID_IRootData, (void**)&root) == 0)
        {
            const unsigned char touched = root->Eval(
                (unsigned long)handle, &vec,
                (unsigned long)((ptrdiff_t)eventFlags), sampleTime,
                FloatFromOpaqueDword(speed), blendDuration, weight, 1.0f);
            if (touched != 0)
            {
                vec.z = 0.0f;
                vec.x = 0.0f;
            }
        }
        if (root != nullptr)
            root->Release();
    }
    float rootHeight = 0.0f;
    float y = 0.0f;
    if (g_Animation->GetNamedRootHeight(name, (const char*)extra, &rootHeight) != 0)
        y = rootHeight + m_BaseHeight;
    else
        y = m_RootHeightOffset + m_BaseHeight;
    Vector pos;
    pos.x = bonePos->x + vec.x;
    pos.y = vec.y + y;
    pos.z = bonePos->z + vec.z;

    Quaternion quat;
    const Vector upAxis = {0.0f, 1.0f, 0.0f};
    const float twist = FloatFromOpaqueDword(heading);
    if (twist < 0.0f)
    {
        // The bone's Z axis, turned about Y.
        const float angle = X87Atan2F((double)bone->LocalTransform.rotation.e[0][2],
                                      (double)bone->LocalTransform.rotation.e[2][2]);
        AxisAngleToQuat(&quat, upAxis, angle);
    }
    else
    {
        const double half = (double)twist * 0.5;
        quat.w = X87CosF(half);
        const float scale = (float)(X87Sin(half) / std::sqrt(1.0));
        quat.x = upAxis.x * scale;
        quat.y = upAxis.y * scale;
        quat.z = upAxis.z * scale;
    }

    Transform xform;
    CI3DMathEngine* math = AcquireMathEngine();
    math->QuaternionToMatrix(xform.rotation,
                             quat);
    xform.translation = pos;
    const long applied = (long)(g_Animation->EvalPlayback(
        (unsigned long)handle,
        (unsigned long)((ptrdiff_t)eventFlags), sampleTime,
        FloatFromOpaqueDword(speed), blendDuration, weight, AsOpaqueDword(1.0f), &xform));
    if (applied < 0)
    {
        g_Animation->DestroyScript(handle);
        return -1;
    }

    IkListNode* node = new IkListNode;
    node->Kind = IK_NODE_ANIMATION;
    LinkListNode(node);
    node->PlaybackID = handle;
    node->StartHeight = y;
    return handle;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x065f45d0
    void AxisAngleToQuat(Quaternion* quat, const Vector& axis, float angle)
    {
        const double half = (double)angle * 0.5;
        const double length = std::sqrt((double)axis.x * axis.x +
                                        (double)axis.y * axis.y +
                                        (double)axis.z * axis.z);
        const float scale = (float)(X87Sin(half) / length);
        quat->w = X87CosF(half);
        quat->x = scale * axis.x;
        quat->y = scale * axis.y;
        quat->z = scale * axis.z;
    }
} // namespace

// Sample the chain at startTime and offset playback to keep the specified joint in place.
// Retail: 0x065f4660
int CDeformInstance::PlayAnimChain(void* name, void* extra, void* startTime, void* blendDuration,
                                   void* speed, void* weight, void* eventFlags, void* heading,
                                   InstanceIndex joint)
{
    const Vector* jointPos = g_Engine->GetInstancePosition(joint);
    float startPos[3];
    startPos[0] = jointPos->x;
    startPos[1] = jointPos->y;
    startPos[2] = jointPos->z;

    const int playHandle =
        PlayAnim(name, extra, startTime, blendDuration, speed, weight, eventFlags, heading,
                 nullptr);
    const unsigned long play = (unsigned long)playHandle;
    const float time = FloatFromOpaqueDword(startTime);

    const InstanceIndex stop = RootBoneInstance();

    ChannelBinding query = {BIND_KIND_JOINT, nullptr, nullptr, INVALID_INSTANCE_INDEX};
    std::vector<const EngineJointBlock*> relatives;
    std::vector<Quaternion> chainQuats;
    InstanceIndex cursor = joint;
    while (cursor != stop)
    {
        const InstanceIndex parent = g_Engine->GetInstanceParent(cursor);
        relatives.push_back(g_Engine->GetInstanceRelative(cursor));
        query.Instance = cursor;
        const unsigned long channel = g_Animation->FindObject(play, &query);
        IChannelArchetype* archetype = nullptr;
        g_Channel->GetObject(channel, (void**)(&archetype));
        unsigned long flags = 0;
        archetype->GetFlags(&flags);
        const unsigned char* keyA = nullptr;
        const unsigned char* keyB = nullptr;
        float alpha = 0.0f;
        archetype->Sample(time, &keyA, &keyB, &alpha);
        archetype->Release();
        Quaternion quat;
        AcquireMathEngine()->QuatSlerp(quat, *reinterpret_cast<const Quaternion*>(keyA),
                                       *reinterpret_cast<const Quaternion*>(keyB), alpha);
        chainQuats.push_back(quat);
        cursor = parent;
    }
    const int chainCount = (int)(chainQuats.size());

    query.Instance = stop;
    query.Kind = BIND_KIND_OBJECT;
    const unsigned long rootChannel = g_Animation->FindObject(play, &query);
    IChannelArchetype* rootArchetype = nullptr;
    g_Channel->GetObject(rootChannel, (void**)(&rootArchetype));
    unsigned long rootFlags = 0;
    rootArchetype->GetFlags(&rootFlags);
    const unsigned char* rootA = nullptr;
    const unsigned char* rootB = nullptr;
    float rootAlpha = 0.0f;
    rootArchetype->Sample(time, &rootA, &rootB, &rootAlpha);
    const Vector& posA = *reinterpret_cast<const Vector*>(rootA);
    const Vector& posB = *reinterpret_cast<const Vector*>(rootB);

    // posA + (posB - posA) * rootAlpha, each step rounded to float. The joint loop below
    // continues the sum in accum and leaves the last one in tail.
    const Vector diff = {posB.x - posA.x, posB.y - posA.y, posB.z - posA.z};
    Vector tail = {diff.x * rootAlpha, diff.y * rootAlpha, diff.z * rootAlpha};
    Vector accum = {tail.x + posA.x, tail.y + posA.y, tail.z + posA.z};

    Quaternion rootQuat;
    AcquireMathEngine()->QuatSlerp(rootQuat, reinterpret_cast<const PosQuatSample*>(rootA)->Quat,
                                   reinterpret_cast<const PosQuatSample*>(rootB)->Quat, rootAlpha);
    rootArchetype->Release();

    Matrix rot;
    AcquireMathEngine()->QuaternionToMatrix(rot, rootQuat);
    Matrix running = rot;
    int index = chainCount - 1;
    while (index >= 0)
    {
        Matrix step;
        AcquireMathEngine()->QuaternionToMatrix(step, chainQuats[index]);
        const EngineJointBlock* const relative = relatives[index];
        Matrix mul;
        AcquireMathEngine()->MulMatrix(mul, running, step);
        AcquireMathEngine()->MulMatrix(rot, mul,
                                       relative->Orient);
        Vector xfA;
        AcquireMathEngine()->TransformMatrix(xfA, rot,
                                             relative->ChildPos);
        Vector xfB;
        AcquireMathEngine()->TransformMatrix(xfB, running,
                                             relative->ParentPos);
        const float sumZ =
            (float)((double)xfB.z + (double)accum.z);
        const float x = (float)(
            (double)xfB.x + (double)accum.x - (double)xfA.x);
        const float y = (float)(
            (double)xfB.y + (double)accum.y - (double)xfA.y);
        const float z = (float)((double)sumZ - (double)xfA.z);
        accum = {x, y, z};
        tail = accum;
        running = rot;
        index -= 1;
    }

    const Vector& bonePos = RootBone().LocalTransform.translation;
    const float diffZ = (float)((double)startPos[2] - bonePos.z);
    Vector delta;
    delta.x = (float)((double)startPos[0] - bonePos.x - (double)tail.x);
    delta.y = (float)((double)startPos[1] - bonePos.y - (double)tail.y);
    delta.z = (float)((double)diffZ - (double)tail.z);
    g_Animation->AddOverlayPos(play, &delta);
    return playHandle;
}

// Helpers local to this file.
// The payload teardown, then the unlink and delete.
void CDeformInstance::DeleteListNode(IkListNode* node)
{
    DestroyNodePayload(node);
    UnlinkListNode(node);
    delete node;
}

// No test of the instance.
// Retail: 0x065f4c80
void CDeformInstance::DestroyAllList()
{
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        IkListNode* next = node->Next;
        DeleteListNode(node);
        node = next;
    }
}

// Only the first node whose handle matches goes.
// Retail: 0x065f4d30
void CDeformInstance::DestroyListByHandle(int handle)
{
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        IkListNode* next = node->Next;
        const int stored = node->Handle();
        if (stored == handle)
        {
            DeleteListNode(node);
            return;
        }
        node = next;
    }
}

// Remove finished animations and stopped aims that have left the mixer. Once the list is
// empty, preserve the current root height relative to the base.
// Retail: 0x065f4de0
void CDeformInstance::SweepExpiredList()
{
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        IkListNode* next = node->Next;
        bool drop = false;
        if (node->Kind != IK_NODE_ANIMATION)
        {
            CIkEvent* event = node->Event;
            if ((event->m_StateFlags & IK_STATE_STOPPED) != 0 &&
                g_Channel->InMixer(event->m_ChannelKeys[0]) == 0)
                drop = true;
        }
        else if (g_Animation->FilterObjects(node->PlaybackID) != 0)
            drop = true;
        if (drop)
            DeleteListNode(node);
        node = next;
    }
    if (m_ListCount == 0)
    {
        m_RootHeightOffset = RootBone().LocalTransform.translation.y - m_BaseHeight;
    }
}

// Forward the animation name pointer in place of the channel key, or zero if unresolved.
// Retail: 0x065f5210
void DACOM_API CDeformInstance::OnKeys(unsigned long channelKey, void* context,
                                       ChannelKeyBatch* batch)
{
    if (m_ForwardSink == nullptr)
        return;
    unsigned long cookie = 0;
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        if (node->Kind == IK_NODE_ANIMATION)
        {
            const unsigned long handle = node->PlaybackID;
            if (g_Animation->HasObject(handle, AsOpaqueDword(channelKey)) != 0)
            {
                g_Animation->GetFirstInstanceField(handle, &cookie);
                break;
            }
        }
        node = node->Next;
    }
    m_ForwardSink->OnKeys(cookie, context, batch);
}

// Forwards to m_ForwardSink.
// Retail: 0x065f5290
void DACOM_API CDeformInstance::OnOpaqueNotification(void* param1, void* param2)
{
    if (m_ForwardSink == nullptr)
        return;
    m_ForwardSink->OnOpaqueNotification(param1, param2);
}

// Restore root height and keep only the rotation about Y before forwarding the loop.
// Retail: 0x065f52b0
void DACOM_API CDeformInstance::OnLoop(unsigned long channelKey, Transform* xform, void* context)
{
    int handle = -1;
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        if (node->Kind == IK_NODE_ANIMATION)
        {
            const unsigned long stored = node->PlaybackID;
            if (g_Animation->HasObject(stored, AsOpaqueDword(channelKey)) != 0)
            {
                handle = (int)stored;
                break;
            }
        }
        node = node->Next;
    }
    if (node == nullptr)
        return;

    float rootHeight = 0.0f;
    float height = 0.0f;
    if (g_Animation->GetPlaybackRootHeight((unsigned long)handle, &rootHeight) != 0)
        height = rootHeight + m_BaseHeight;
    else
        height = m_RootHeightOffset + m_BaseHeight;
    xform->translation.y = height;
    const double half =
        X87Atan2((double)xform->rotation.e[0][2], (double)xform->rotation.e[2][2]) *
        0.5;
    const float sinScaled = (float)(X87Sin(half) / std::sqrt(1.0));
    Quaternion quat;
    quat.w = X87CosF(half);
    const float side = sinScaled * 0.0f;
    quat.x = side;
    quat.y = sinScaled;
    quat.z = side;
    Matrix mat;
    CI3DMathEngine* math = AcquireMathEngine();
    math->QuaternionToMatrix(mat,
                             quat);
    xform->rotation = mat;
    if (m_ForwardSink == nullptr)
        return;
    m_ForwardSink->OnLoop(channelKey, xform, context);
}

// Constants local to this file.
namespace
{
    const char* const START_AIM_BLOCKED = "deform::start_aim(): instance blocked -- exiting";
} // namespace

// Register joints from the end up to the excluded root, then create channels in reverse
// order. The event borrows the target pointers.
// Retail: 0x065f5400
IkListNode* CDeformInstance::AllocAimEvent(const DeformAimDesc* aim, float blendDuration)
{
    int rootInstance = -1;
    if (m_Parts != nullptr)
        rootInstance = (int)((ptrdiff_t)(RootBone().Instance));

    std::vector<int> chain;
    unsigned char sphereAxis = 0;
    int cursor = aim->EndPart;
    if (cursor != aim->RootPart)
    {
        int parent = 0;
        do
        {
            if (g_Animation != nullptr)
            {
                unsigned char blocked = 0;
                g_Animation->HasHandle((unsigned long)cursor, &blocked);
                if (blocked != 0)
                {
                    int walkBack = aim->EndPart;
                    while (walkBack != cursor)
                    {
                        g_Animation->UnregisterHandle((unsigned long)walkBack);
                        walkBack = (int)((ptrdiff_t)(
                            g_Engine->GetInstanceParent(walkBack)));
                    }
                    g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                          START_AIM_BLOCKED);
                    return INVALID_AIM_NODE;
                }
                g_Animation->RegisterHandle((unsigned long)cursor);
            }
            chain.push_back(cursor);
            const InstanceIndex cursorInstance = cursor;
            parent = (int)((ptrdiff_t)(g_Engine->GetInstanceParent(cursorInstance)));
            const EngineJointBlock* relative = g_Engine->GetInstanceRelative(cursorInstance);
            if (relative->Type == JOINT_TYPE_SPHERE)
            {
                const Vector* axis = &relative->ChildPos;
                sphereAxis = 1;
                const double x = (double)axis->x;
                const double y = (double)axis->y;
                const double z = (double)axis->z;
                const double length = std::sqrt(x * x + y * y + z * z);
                if (!(length > 1.0e-5))
                    sphereAxis = 0;
            }
            cursor = parent;
        } while (parent != aim->RootPart);
    }
    const int count = (int)(chain.size());
    std::vector<int> jointIDs(chain.size());
    for (int index = 0; index < count; ++index)
        jointIDs[index] = chain[count - 1 - index];

    IkListNode* node = new IkListNode;
    std::memset(node, 0, sizeof(IkListNode));
    node->Kind = IK_NODE_ANIMATION;
    node->PlaybackID = NO_IK_PLAYBACK;
    LinkListNode(node);
    node->Kind = IK_NODE_AIM;

    // The event is not cleared on allocation; these writes stand in for its constructor.
    CIkEvent* event = new CIkEvent;
    event->m_TargetOrientation = aim->TargetOrient;
    event->m_StateFlags = (unsigned char)(event->m_StateFlags & (unsigned char)~IK_STATE_STOPPED);
    event->m_TargetPosition = aim->TargetPos;
    event->m_ApplyTick = 0;
    node->Event = event;
    event->m_Owner = node;

    event->m_JointIDs = new int[(size_t)count];
    if (count > 0)
        std::memcpy(event->m_JointIDs, &jointIDs[0], (size_t)count * sizeof(int));
    event->m_ChannelKeys = new unsigned long[(size_t)count];
    event->m_Quats = new Quaternion[count];
    event->m_AimFlags = aim->Flags;
    event->m_StartJoint = aim->RootPart;
    event->m_EndJoint = aim->EndPart;
    event->m_BindMats = new Matrix[count];
    event->m_LockBytes = new unsigned char[(size_t)count];
    std::memset(event->m_LockBytes, 0, (size_t)count);
    event->m_Damping = aim->Damping;
    event->m_LockCount = aim->LockCount;

    if (!event->SetJointCount((unsigned int)count))
    {
        StopAimNode(node);
        return INVALID_AIM_NODE;
    }

    ChannelPlayHeader playHeader;
    playHeader.StartTime = 0.0f;
    playHeader.LoopFlags = (aim->Flags & IK_AIM_KEEP_OUTGOING) != 0 ? LOOP_FLAG_KEEP_OUTGOING : 0;
    playHeader.Rate = 1.0f;
    playHeader.BlendDuration = blendDuration;
    playHeader.Scale = 1.0f;
    playHeader.TranslationScale = 1.0f;
    playHeader.PlayTransform = nullptr;
    ChannelBinding binding = {BIND_KIND_JOINT, nullptr, nullptr, INVALID_INSTANCE_INDEX};
    for (int index = 0; index < count; ++index)
    {
        const int jointID = jointIDs[index];
        const InstanceIndex jointInstance = jointID;
        binding.Instance = jointInstance;
        const unsigned long key = g_Channel->CreateTyped(event, TYPED_TYPE_QUAT, &binding, rootInstance);
        event->m_ChannelKeys[index] = key;
        g_Channel->Play(key, &playHeader);

        const EngineJointBlock* relative = g_Engine->GetInstanceRelative(jointInstance);
        // (hi + lo) * 0.5 in double, rounded to float once.
        const float yaw = (float)(
            ((double)relative->YawMax + (double)relative->YawMin) * 0.5);
        const float pitch = (float)(
            ((double)relative->PitchMax + (double)relative->PitchMin) * 0.5);
        const float roll = (float)(
            ((double)relative->RollMax + (double)relative->RollMin) * 0.5);
        // Written into m_BindMats[i], then overwritten whole below before anything reads it.
        IkEulerRebuild(&event->m_BindMats[index], yaw, pitch, roll);

        // A loose joint gets seven floats from EngBase's GetJointParams, so the buffer holds
        // seven.
        float jointQuat[7];
        g_Engine->GetJointParams(jointInstance, 0, jointQuat);
        Matrix liveMat;
        IkMathQuatToMatrix(&liveMat, reinterpret_cast<const Quaternion*>(jointQuat));
        event->m_BindMats[index] = liveMat;

        const int lockCount = aim->LockCount;
        const int* lockIDs = reinterpret_cast<const int*>(aim + 1);
        for (int lock = 0; lock < lockCount; ++lock)
        {
            if (lockIDs[lock] == jointID)
            {
                event->m_LockBytes[index] = 1;
                break;
            }
        }
    }
    event->m_StateFlags = (unsigned char)((((sphereAxis << 1) ^ event->m_StateFlags) & IK_STATE_SPHERE_AXIS) ^
                                                event->m_StateFlags);
    return node;
}

// Unregister the joints now. SweepExpiredList waits for the mixer before deleting the event.
// Retail: 0x065f5950
void CDeformInstance::StopAimNode(IkListNode* node)
{
    if (node == INVALID_AIM_NODE)
        return;
    node->Event->m_StateFlags = (unsigned char)(node->Event->m_StateFlags | IK_STATE_STOPPED);
    if (g_Animation == nullptr)
        return;
    int cursor = node->Event->m_EndJoint;
    while (cursor != node->Event->m_StartJoint)
    {
        g_Animation->UnregisterHandle((unsigned long)cursor);
        cursor = (int)((ptrdiff_t)(
            g_Engine->GetInstanceParent(cursor)));
    }
}

// Types and helpers local to this file.
namespace
{
    // Context for HardpointWalkCallback.
    struct HardpointWalkCtx
    {
        HardpointUserFn UserFn;
        void* UserData;
        InstanceIndex BoneInst;
    };

    // Calls userFn(bone instance, hardpoint name, user data).
    // Retail: 0x065f59b0
    void __cdecl HardpointWalkCallback(char const* name, void* context)
    {
        HardpointWalkCtx* ctx = static_cast<HardpointWalkCtx*>(context);
        ctx->UserFn(ctx->BoneInst, name, ctx->UserData);
    }
} // namespace

// Enumerate each bound bone's archetype and pass its instance to the callback.
// Retail: 0x065f59d0
bool CDeformInstance::WalkHardpoints(HardpointUserFn userFn, void* userData)
{
    IHardpoint* hardpoint = nullptr;
    if (g_Engine->QueryInterface(IID_IHardpoint, (void**)(&hardpoint)) < 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
              "Deform: Unable to acquire IID_IHardpoint, unable to continue");
        if (hardpoint != nullptr)
            hardpoint->Release();
        return false;
    }

    int partIndex = 0;
    while (partIndex < m_PartCount)
    {
        FLODHolder* lod = m_Parts[partIndex].LOD;
        int bone = 0;
        while (bone < lod->GetBindCursor())
        {
            HardpointWalkCtx ctx;
            ctx.UserFn = userFn;
            ctx.UserData = userData;
            ctx.BoneInst = lod->GetBoneSlots()[bone].Instance;
            hardpoint->EnumerateHardpoints(
                &HardpointWalkCallback,
                (ptrdiff_t)(lod->GetSkeleton()->Bones[bone].Archetype),
                &ctx);
            bone += 1;
        }
        partIndex += 1;
    }
    if (hardpoint != nullptr)
        hardpoint->Release();
    return true;
}

// Select each part's mesh and advance the shared skin timer. A mesh change brings the
// next skin update forward for every part.
void CDeformInstance::SelectLODs(float dt, const int* lodIDs)
{
    unsigned char changed = 0;
    int index = 0;
    while (index < m_PartCount)
    {
        changed = (unsigned char)(
            changed | m_Parts[index].SelectLOD(lodIDs[index]));
        index += 1;
    }
    if (changed != 0)
        m_TimeUntilSkin = -1.0f;
    const double remaining = (double)m_TimeUntilSkin - (double)dt;
    m_TimeUntilSkin = (float)remaining;
    if (!(remaining < 0.0) && remaining != 0.0)
        return;
    m_TimeUntilSkin = g_DeformRate;
    int part = 0;
    while (part < m_PartCount)
    {
        m_Parts[part].MarkSkinDirty();
        part += 1;
    }
}

// Use the supplied X and Z for every animation. The last animation's height sets the root Y.
void CDeformInstance::SetPosePosition(const Vector& pos)
{
    SweepExpiredList();
    Vector vec = pos;
    unsigned char foundAnimation = 0;
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        if (node->Kind == IK_NODE_ANIMATION)
        {
            const unsigned long handle = node->PlaybackID;
            float rootHeight;
            Vector sampledPos;
            Vector mappedPos;
            sampledPos = {0.0f, 0.0f, 0.0f};
            mappedPos = {0.0f, 0.0f, 0.0f};
            double sum = 0.0;
            if (g_Animation->GetPlaybackRootHeight(handle, &rootHeight) != 0)
            {
                g_Animation->TouchMapped(handle, &mappedPos, &sampledPos);
                sum = (double)rootHeight + (double)sampledPos.y;
            }
            else
                sum = (double)m_RootHeightOffset + 0.0;
            const float y = (float)(sum + (double)m_BaseHeight);
            vec.y = y;
            Vector overlayPos;
            overlayPos.x = pos.x;
            overlayPos.y = y;
            overlayPos.z = pos.z;
            g_Animation->SetOverlayPos(handle, &overlayPos);
            foundAnimation = 1;
        }
        node = node->Next;
    }
    if (foundAnimation == 0)
        vec.y = m_RootHeightOffset + m_BaseHeight;
    g_Engine->SetInstancePosition(RootBoneInstance(), &vec);
}

// Update the animation overlays before setting the root orientation.
void CDeformInstance::SetPoseOrientation(const Matrix& orientation)
{
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        if (node->Kind == IK_NODE_ANIMATION)
            g_Animation->SetOverlayExtra(node->PlaybackID, &orientation);
        node = node->Next;
    }
    g_Engine->SetInstanceOrientation(RootBoneInstance(), &orientation);
}

// Adjust each animation overlay by the difference between the requested and current root Y.
void CDeformInstance::SetHeight(float height)
{
    m_BaseHeight = height;
    SweepExpiredList();
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        if (node->Kind == IK_NODE_ANIMATION)
        {
            const unsigned long handle = node->PlaybackID;
            float rootHeight = 0.0f;
            float base = 0.0f;
            float sampledY = 0.0f;
            float currentY = 0.0f;
            if (g_Animation->GetPlaybackRootHeight(handle, &rootHeight) != 0)
            {
                Vector mappedPos;
                Vector sampledPos;
                mappedPos = {0.0f, 0.0f, 0.0f};
                sampledPos = {0.0f, 0.0f, 0.0f};
                g_Animation->TouchMapped(handle, &mappedPos, &sampledPos);
                base = rootHeight;
                sampledY = sampledPos.y;
                currentY = mappedPos.y;
            }
            else
            {
                base = m_RootHeightOffset;
                sampledY = 0.0f;
                currentY = RootBone().LocalTransform.translation.y;
            }
            const double delta = (((double)base + (double)sampledY) +
                                  (double)m_BaseHeight) -
                                 (double)currentY;
            if (std::fabs(delta) > FLT_EPSILON)
            {
                Vector vec = {0.0f, (float)delta, 0.0f};
                g_Animation->AddOverlayPos(handle, &vec);
            }
        }
        node = node->Next;
    }
}

int CDeformInstance::CountList()
{
    SweepExpiredList();
    return m_ListCount;
}

void CDeformInstance::CopyList(int* out) const
{
    IkListNode* node = m_ListHead;
    int* cursor = out;
    while (node != nullptr)
    {
        *cursor = node->Handle();
        cursor += 1;
        node = node->Next;
    }
}

// Report the lowest LOD index and sum geometry, binding and skinning counts across parts.
bool CDeformInstance::GetMeshStats(unsigned int* out) const
{
    if (m_PartCount <= 0)
        return false;
    out[0] = (unsigned int)m_PartCount;
    out[1] = 0xFFFFFFFF;
    out[2] = 0;
    out[3] = 0;
    out[4] = 0;
    out[5] = 0;
    out[6] = 0;
    out[7] = 0;
    out[8] = 0;
    int index = 0;
    while (index < m_PartCount)
    {
        DeformPart* part = &m_Parts[index];
        const unsigned int lod = (unsigned int)part->LODIndex;
        if (lod < out[1])
            out[1] = lod;
        out[6] += (unsigned int)part->LOD->GetBindCursor();
        CDeformMesh* mesh = part->Current;
        if (mesh != nullptr)
        {
            out[2] += (unsigned int)(mesh->GetVertexCapacity());
            out[3] += (unsigned int)(mesh->GetIndexCount());
            // Every mesh is read as a CMeshArchetype; for a CVmeshWrapper these reads go past its
            // end.
            const CMeshArchetype* archetype = static_cast<const CMeshArchetype*>(mesh);
            out[4] += (unsigned int)archetype->m_VertexCount;
            out[5] += archetype->m_SkinnedVertexCount;
            out[7] += archetype->m_SkinnedBoneCount;
            out[8] += (unsigned int)archetype->m_EyeUVTransformCount;
        }
        index += 1;
    }
    return true;
}

// Keep the first part's center and extend its radius to enclose every part.
bool CDeformInstance::GetBoundSphere(float* outRadius, Vector* outCenter) const
{
    if (m_PartCount <= 0)
        return false;

    float bestRadius = 0.0f;
    Vector firstCenter = {0.0f, 0.0f, 0.0f};
    m_Parts[0].BoundSphere(&bestRadius, &firstCenter);

    int index = 0;
    while (index < m_PartCount)
    {
        float radius = 0.0f;
        Vector center = {0.0f, 0.0f, 0.0f};
        m_Parts[index].BoundSphere(&radius, &center);
        const double dx = (double)center.x - (double)firstCenter.x;
        const double dy = (double)center.y - (double)firstCenter.y;
        const double dz = (double)center.z - (double)firstCenter.z;
        const double reach = std::sqrt(dz * dz + dy * dy + dx * dx) + (double)radius;
        radius = (float)reach;
        if (reach > (double)bestRadius)
            bestRadius = radius;
        index += 1;
    }
    if (!(bestRadius > 0.0f))
        return false;
    *outCenter = firstCenter;
    *outRadius = bestRadius;
    return true;
}
