// The Thorn entity class: the monitor-link list (ThornMonitorLinks) and the entity itself with
// its user properties, hardpoint resolution, pose and property updates, scene blob, fog, audio,
// camera, light and particle properties, the captures the events read, and its monitor links.
//
// CThornEntity and ThornMonitorLinks are declared in ThornScene.h. Helpers shared with the event
// and scene code are in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the entity class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

#include "ThornSceneInternal.h"

// Types and helpers local to this file.
namespace
{
    // Releases a non-null interface and clears the slot.
    template <class ControlType>
    void ReleaseControl(ControlType*& control)
    {
        IDAComponent* const asComponent = control;
        if (asComponent != nullptr)
            asComponent->Release();
        control = nullptr;
    }

    template <class ControlType>
    class ThornControlReleaseStage
    {
    public:
        explicit ThornControlReleaseStage(ControlType*& control) : m_Control(control) {}
        ~ThornControlReleaseStage() noexcept(false) { ReleaseControl(m_Control); }
        ThornControlReleaseStage(const ThornControlReleaseStage&) = delete;
        ThornControlReleaseStage& operator=(const ThornControlReleaseStage&) = delete;
    private:
        ControlType*& m_Control;
    };

    // Releases and clears slot, then QIs straight into it (a failed QI leaves
    // whatever the callee wrote).
    template <class ControlType>
    void BindQi(void* engineObj, const char* iid, ControlType*& slot, int& result)
    {
        if (slot != nullptr)
        {
            ControlType* previous = slot;
            previous->Release();
            slot = nullptr;
        }
        IDAComponent* engineObject = static_cast<IDAComponent*>(engineObj);
        const Genresult hr = engineObject->QueryInterface(iid, reinterpret_cast<void**>(&slot));
        if (hr >= 0)
            result = 0;
    }

    // Leave both names clear until the entity has copied their text.
    // Retail: 0x06f40380
    void PackEntitySnapCommon(ThornEntitySnap* destination,
                              const ThornEntitySnap& snapshot)
    {
        destination->Type = snapshot.Type;
        destination->Orient = snapshot.Orient;
        destination->Pos = snapshot.Pos;
        destination->LtGrp = snapshot.LtGrp;
        destination->SrtGrp = snapshot.SrtGrp;
        destination->Flags = snapshot.Flags;
        destination->UsrFlg = snapshot.UsrFlg;
        destination->Name = nullptr;
        destination->TemplateName = nullptr;
    }

    void CopyMotionPathBytesForward(char* destination, const char* source, std::size_t length)
    {
        std::size_t offset = 0;
        for (; offset + sizeof(unsigned int) <= length; offset += sizeof(unsigned int))
        {
            unsigned int word;
            std::memcpy(&word, source + offset, sizeof(word));
            std::memcpy(destination + offset, &word, sizeof(word));
        }
        for (; offset < length; ++offset)
            destination[offset] = source[offset];
    }
} // namespace

// Owns the motion-path type string.
const char* CThornEntity::AssignMotionPathType(const char* source, bool constructionCopy)
{
    static const char empty[] = "";
    const std::size_t length = std::strlen(source);
    if (length > 0xfffffffd)
        throw std::length_error("Thorn descriptor string too long");
    if (length == 0)
    {
        delete[] m_PathType;
        m_PathType = nullptr;
        m_PathTypeCapacity = 0;
        return empty;
    }
    // Enough capacity is reused only while it is at most 31.
    if (m_PathTypeCapacity < length ||
        (!constructionCopy && m_PathTypeCapacity > 31))
    {
        std::unique_ptr<char[]> aliasedData;
        const UINT_PTR sourceAddress = reinterpret_cast<UINT_PTR>(source);
        const UINT_PTR dataAddress = reinterpret_cast<UINT_PTR>(m_PathType);
        if (m_PathType != nullptr && sourceAddress >= dataAddress &&
            sourceAddress - dataAddress <= m_PathTypeCapacity)
            aliasedData.reset(m_PathType);
        else
            delete[] m_PathType;
        m_PathType = nullptr;
        m_PathTypeCapacity = 0;
        // An aliased source stays alive until copied.
        const std::size_t capacity = length | std::size_t(31);
        char* replacement = new char[capacity + 1];
        CopyMotionPathBytesForward(replacement, source, length);
        replacement[length] = 0;
        m_PathType = replacement;
        m_PathTypeCapacity = capacity;
    }
    else
    {
        CopyMotionPathBytesForward(m_PathType, source, length);
        m_PathType[length] = 0;
    }
    return m_PathType;
}

void CThornEntity::ApplyMotionPathDesc(const ThornMotionPathDesc* desc)
{
    // One string owner (m_PathType) and a separate descriptor pointer
    // (m_Snap.MotionPath.PathType). A null input clears only the pointer, keeping the owner.
    const char* source = desc->PathType;
    if (source != nullptr)
    {
        m_Snap.MotionPath.PathType = AssignMotionPathType(source, false);
    }
    else
        m_Snap.MotionPath.PathType = nullptr;

    // desc may alias the entity's own packet, so desc->MotionPath is read again
    // after the Release.
    if (m_Snap.MotionPath.MotionPath != nullptr)
        m_Snap.MotionPath.MotionPath->Release();
    m_Snap.MotionPath.MotionPath = desc->MotionPath;
    if (m_Snap.MotionPath.MotionPath != nullptr)
        m_Snap.MotionPath.MotionPath->AddRef();
}


ThornMonitorLinks::ThornMonitorLinks()
    : Sentinel(&m_InactiveSentinel), Count(0)
{
    Sentinel->Next = Sentinel;
    Sentinel->Previous = Sentinel;
    Sentinel->Entity = nullptr;
}

ThornMonitorLinks::~ThornMonitorLinks()
{
    Reset();
}

void ThornMonitorLinks::Initialize()
{
    // Allocated only after the common entity construction.
    m_OwnedSentinel.reset(new ThornMonitorLinkNode);
    Sentinel = m_OwnedSentinel.get();
    Sentinel->Next = Sentinel;
    Sentinel->Previous = Sentinel;
    Sentinel->Entity = nullptr;
    Count = 0;
}

void ThornMonitorLinks::Reset()
{
    Clear();
    m_OwnedSentinel.reset();
    Sentinel = &m_InactiveSentinel;
    Sentinel->Next = Sentinel;
    Sentinel->Previous = Sentinel;
    Sentinel->Entity = nullptr;
    Count = 0;
}

void ThornMonitorLinks::Erase(ThornMonitorLinkNode* node)
{
    node->Previous->Next = node->Next;
    node->Next->Previous = node->Previous;
    delete node;
    --Count;
}

void ThornMonitorLinks::Clear()
{
    ThornMonitorLinkNode* node = Sentinel->Next;
    while (node != Sentinel)
    {
        ThornMonitorLinkNode* next = node->Next;
        Erase(node);
        node = next;
    }
}

// Unsigned minimum length, _memicmp, then length tie-break.
// Retail: 0x06f3fcc0
bool ThornUserPropLess::operator()(const std::string& left, const std::string& right) const
{
    const size_t length = left.size() < right.size() ? left.size() : right.size();
    const int comparison = _memicmp(left.data(), right.data(), length);
    if (comparison != 0)
        return comparison < 0;
    return left.size() < right.size();
}

// Every member from m_Snap on starts at zero (value-initialised), apart from the ones set here.
CThornEntity::CThornEntity()
    : m_NameStorage(std::in_place), m_TemplateStorage(std::in_place), m_UserProps(std::in_place),
      m_Snap(), m_LoadPos(), m_LoadOrient(), m_ParentCsys(), m_GeoControl(), m_CameraControl(),
      m_CompoundControl(), m_IkControl(), m_LightControl(), m_D3DLightControl(),
      m_SoundControl(), m_UserEventControl(), m_SubtitleControl(), m_FogControl(),
      m_ReverbControl(), m_PsysControl(), m_MotionPath(), m_MotionPathBoundObject(),
      m_MotionPathDescriptorOwner(false), m_MotionPathConstructionComplete(false),
      m_ScriptControl(), m_DescriptorOwnerType(), m_CameraRuntimeProps(), m_FloorHeight(),
      m_LightEntityDescriptor(), m_Audio(), m_PsysRuntimeSparam(), m_PathType(),
      m_PathTypeCapacity(), m_SceneAmbient(), m_LiveSceneBlob(), m_UpAxisSink(),
      m_FrontAxisSink()
{
    MatrixSetIdentity(m_Snap.Orient);
    m_Snap.Camera.Fovh = 60.0f;
    m_Snap.Camera.NearPlane = 0.1f;
    m_Snap.Camera.FarPlane = 100000.0f;
    m_Snap.Camera.Aspect = 4.0f / 3.0f;
    ThornInitLightEntityDefaults(&m_LightEntityDescriptor);
}

// Construction completes before AddEntityFromDesc binds or publishes the entity.
CThornEntity::CThornEntity(int type, const ThornEntitySnap* desc)
    : CThornEntity()
{
    m_DescriptorOwnerType = type;
    // Common construction reads strings before the original descriptor pose.
    AssignEntityName(desc->Name);
    AssignEntityTemplate(desc->TemplateName);
    m_LoadPos = desc->Pos;
    m_LoadOrient = desc->Orient;
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
        m_Snap.FloorHeight = 0.0f;
    else if (type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_MONITOR)
    {
        m_MonitorLinks.Initialize();
        m_Snap.Camera.Fovh = 60.0f;
        m_Snap.Camera.NearPlane = 0.1f;
        m_Snap.Camera.FarPlane = 100000.0f;
        m_Snap.Camera.Aspect = 4.0f / 3.0f;
    }
    else if (type == THORN_ENTITY_LIGHT)
        ThornInitLightEntityDefaults(&m_Snap.Light);
    else if (type == THORN_ENTITY_SOUND)
        InitializeSoundDefaults();
    else if (type == THORN_ENTITY_SCENE || type == THORN_ENTITY_SUB_SCENE)
    {
        std::memset(m_Snap.SceneBlob, 0, sizeof(m_Snap.SceneBlob));
        m_Snap.SceneBlob[THORN_SCENE_WORD_UP] = THORN_AXIS_UNSET;
        m_Snap.SceneBlob[THORN_SCENE_WORD_FRONT] = THORN_AXIS_UNSET;
    }
    else if (type == THORN_ENTITY_MOTION_PATH)
    {
        m_Snap.MotionPath = {nullptr, nullptr};
        m_MotionPathDescriptorOwner = true;
    }
    else if (type == THORN_ENTITY_PSYS)
        m_Snap.PsysSparam = 0.0f;
    ApplyDesc(desc);
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
    {
        // The typed constructors replay floor and pose after ApplyDesc.
        m_FloorHeight = m_Snap.FloorHeight;
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_MONITOR)
    {
        ApplyCameraProps(&m_Snap.Camera.Fovh);
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_LIGHT)
    {
        ApplyLightProps(&m_Snap.Light);
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_MARKER || type == THORN_ENTITY_HARDPOINT)
    {
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_SOUND)
    {
        ApplyAudioProps(m_Snap.Audio);
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_SCENE || type == THORN_ENTITY_SUB_SCENE)
    {
        ApplySceneBlob(m_Snap.SceneBlob, 0xFF);
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_PSYS)
    {
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    // The MOTION_PATH constructor follows its ApplyDesc with
    // BindMotionPathFromDescObject; UpdateEntityFromDesc only re-applies the
    // descriptor, so this binding belongs to construction alone.
    if (type != THORN_ENTITY_MOTION_PATH)
        return;

    BindMotionPathFromDescObject();
    InnerSetPos(&m_LoadPos);
    InnerSetOrient(&m_LoadOrient);
    m_MotionPathConstructionComplete = true;
}

// Releases the type-specific controls first. The common cleanup runs last, even if a control
// throws during Release.
CThornEntity::~CThornEntity() noexcept(false)
{
    struct CommonTeardownStage
    {
        CThornEntity* Entity;
        ~CommonTeardownStage() noexcept(false) { Entity->ReleaseCommonEntityState(); }
    };
    CommonTeardownStage commonTeardown{this};
    // The specialised controls are released before the common entity state. MOTION_PATH
    // releases m_MotionPathBoundObject and the descriptor's path object before the path-type
    // string and m_MotionPath.
    if (m_MotionPathDescriptorOwner)
    {
        ThornControlReleaseStage<IMotionPath> runtimeTeardown(m_MotionPath);
        struct PathTypeTeardownStage
        {
            CThornEntity* Entity;
            ~PathTypeTeardownStage()
            {
                delete[] Entity->m_PathType;
                Entity->m_PathType = nullptr;
                Entity->m_PathTypeCapacity = 0;
            }
        };
        PathTypeTeardownStage pathTypeTeardown{this};
        // Each pointer is read after the preceding Release. A constructor
        // unwind has only the string, runtime and common stages.
        if (m_MotionPathConstructionComplete)
        {
            if (m_MotionPathBoundObject != nullptr)
                m_MotionPathBoundObject->Release();
            if (m_Snap.MotionPath.MotionPath != nullptr)
                m_Snap.MotionPath.MotionPath->Release();
        }
        // The stages above free the string, then m_MotionPath, even if a Release throws.
    }
    else
        ReleaseControl(m_MotionPathBoundObject);
    const bool cameraOwner = m_DescriptorOwnerType == THORN_ENTITY_CAMERA ||
                              m_DescriptorOwnerType == THORN_ENTITY_MONITOR;
    const bool psysOwner = m_DescriptorOwnerType == THORN_ENTITY_PSYS;
    const bool sceneOwner = m_DescriptorOwnerType == THORN_ENTITY_SCENE ||
                             m_DescriptorOwnerType == THORN_ENTITY_SUB_SCENE;
    if (sceneOwner)
    {
        ThornControlReleaseStage<ILightControl> lightTeardown(m_LightControl);
        ThornControlReleaseStage<IScriptControl> scriptTeardown(m_ScriptControl);
        ThornControlReleaseStage<IFogControl> fogTeardown(m_FogControl);
        ThornControlReleaseStage<IReverbControl> reverbTeardown(m_ReverbControl);
        ReleaseControl(m_SubtitleControl);
    }
    else if (psysOwner)
    {
        // PSYS adds only m_PsysControl; the common teardown frees the strings and
        // m_UserProps before m_UserEventControl and m_GeoControl.
        ReleaseControl(m_PsysControl);
    }
    else if (cameraOwner)
    {
        // Unlike Detach: no reciprocal UnbindMonitorChildren, and m_SubtitleControl is
        // released before m_CameraControl.
        struct MonitorTeardownStage
        {
            ThornMonitorLinks& Links;
            ~MonitorTeardownStage() { Links.Reset(); }
        };
        MonitorTeardownStage monitorTeardown{m_MonitorLinks};
        ThornControlReleaseStage<ICameraControl> cameraTeardown(m_CameraControl);
        ReleaseControl(m_SubtitleControl);
    }
    else
        ReleaseDerivedControls();
    // Deletes each node without touching the linked entity.
    m_MonitorLinks.Clear();

}

// Retail: 0x06f405e0
void CThornEntity::ReleaseCommonEntityState()
{
    // The common entity teardown: frees the ref-counted strings and the m_UserProps tree,
    // then releases the two bound controls.
    m_UserProps.reset();
    m_TemplateStorage.reset();
    m_NameStorage.reset();
    delete[] m_PathType;
    m_PathType = nullptr;
    // User is released before Geo.
    {
        // Geo is read when this stage runs, also when the User Release throws.
        ThornControlReleaseStage<IGeoTransformControl> geoTeardown(m_GeoControl);
        ReleaseControl(m_UserEventControl);
    }
    // Borrowed; not deleted.
    m_ParentCsys = nullptr;
}

char* CThornEntity::AssignEntityName(const char* source)
{
    if (source == nullptr)
        return nullptr;
    const std::size_t length = std::strlen(source);
    const std::size_t snapshotSize = (length + 4) & ~std::size_t(3);
    char* snapshot = static_cast<char*>(_alloca(snapshotSize));
    std::memcpy(snapshot, source, length + 1);
    m_NameStorage->assign(snapshot, length);
    return m_NameStorage->data();
}

char* CThornEntity::AssignEntityTemplate(const char* source)
{
    if (source == nullptr)
        return nullptr;
    const std::size_t length = std::strlen(source);
    const std::size_t snapshotSize = (length + 4) & ~std::size_t(3);
    char* snapshot = static_cast<char*>(_alloca(snapshotSize));
    std::memcpy(snapshot, source, length + 1);
    m_TemplateStorage->assign(snapshot, length);
    return m_TemplateStorage->data();
}

// SOUND copies its names after the audio data. Other types copy them before the tail.
void CThornEntity::ApplyDesc(const ThornEntitySnap* snap)
{
    // A 17-word snapshot of the common part is passed on; Name/Template are
    // read from the input again afterwards.
    ThornEntitySnap commonSnapshot;
    commonSnapshot.Type = snap->Type;
    commonSnapshot.Flags = snap->Flags;
    commonSnapshot.Pos = snap->Pos;
    commonSnapshot.Orient = snap->Orient;
    commonSnapshot.Name = snap->Name;
    commonSnapshot.TemplateName = snap->TemplateName;
    commonSnapshot.LtGrp = snap->LtGrp;
    commonSnapshot.SrtGrp = snap->SrtGrp;
    commonSnapshot.UsrFlg = snap->UsrFlg;
    PackEntitySnapCommon(&m_Snap, commonSnapshot);
    if (m_DescriptorOwnerType != THORN_ENTITY_SOUND)
    {
        m_Snap.Name = AssignEntityName(snap->Name);
        m_Snap.TemplateName = AssignEntityTemplate(snap->TemplateName);
    }
    InnerApplyDesc(snap);
}

void CThornEntity::InnerApplyDesc(const ThornEntitySnap* snapIn)
{
    // The type-specific tail. The common descriptor was already copied by ApplyDesc.
    // With a parent csys bound, the incoming world pose is first converted into the parent
    // frame in place (parent inverse, then the math engine's TransformXform for Pos and
    // MulMatrix for Orient).
    if (m_ParentCsys != nullptr)
    {
        Transform inv;
        InvertEventParentCsys(&inv, m_ParentCsys);
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        Vector localPos;
        SceneMathTransform(math, &localPos, &inv, &m_Snap.Pos);
        CopyPoseWordsForward(&m_Snap.Pos, &localPos);
        Matrix localOrient;
        SceneMathMulMatrix(math, &localOrient, &inv.rotation, &m_Snap.Orient);
        CopyPoseWordsForward(&m_Snap.Orient, &localOrient);
    }

    // Every per-type ApplyDesc ends with a plain copy of the m_Snap pose into m_LoadPos /
    // m_LoadOrient, with no control publish (InnerSetPos / InnerSetOrient are called by the
    // constructors only). m_LoadPos and m_LoadOrient are what GetEntityPos and
    // GetEntityOrient report.
    CopyPoseWordsForward(&m_LoadPos, &m_Snap.Pos);
    CopyPoseWordsForward(&m_LoadOrient, &m_Snap.Orient);

    if (m_DescriptorOwnerType == THORN_ENTITY_PSYS &&
        (snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 && snapIn->Type == THORN_ENTITY_PSYS)
        m_Snap.PsysSparam = snapIn->PsysSparam;

    if ((m_DescriptorOwnerType == THORN_ENTITY_SCENE || m_DescriptorOwnerType == THORN_ENTITY_SUB_SCENE) &&
        (snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 && snapIn->Type == THORN_ENTITY_SCENE)
    {
        for (int index = 0; index < THORN_SCENE_WORD_COUNT; ++index)
        {
            unsigned int word;
            word = snapIn->SceneBlob[index];
            m_Snap.SceneBlob[index] = word;
        }
        ApplySceneBlob(m_Snap.SceneBlob, 0xFF);
    }

    if (m_DescriptorOwnerType == THORN_ENTITY_SOUND)
    {
        if ((snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 && snapIn->Type == THORN_ENTITY_SOUND)
            CopyPoseWordsForward(m_Snap.Audio, snapIn->Audio, THORN_AUDIO_SLOT_COUNT);
        // Name/Template are read after the pose and tail.
        m_Snap.Name = AssignEntityName(snapIn->Name);
        m_Snap.TemplateName = AssignEntityTemplate(snapIn->TemplateName);
    }

    if (m_DescriptorOwnerType == THORN_ENTITY_MOTION_PATH &&
        (snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 && snapIn->Type == THORN_ENTITY_MOTION_PATH)
        ApplyMotionPathDesc(&snapIn->MotionPath);

    if (m_DescriptorOwnerType == THORN_ENTITY_LIGHT &&
        (snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 && snapIn->Type == THORN_ENTITY_LIGHT)
    {
        // Raw 36-word tail copy.
        for (int index = 0; index < 36; ++index)
        {
            unsigned int word;
            std::memcpy(&word, reinterpret_cast<const unsigned char*>(&snapIn->Light) +
                                   index * sizeof(word), sizeof(word));
            std::memcpy(reinterpret_cast<unsigned char*>(&m_Snap.Light) +
                            index * sizeof(word), &word, sizeof(word));
        }
    }

    if ((m_DescriptorOwnerType == THORN_ENTITY_COMPOUND || m_DescriptorOwnerType == THORN_ENTITY_DEFORMABLE) &&
        (snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 &&
        (snapIn->Type == THORN_ENTITY_COMPOUND || snapIn->Type == THORN_ENTITY_DEFORMABLE))
    {
        // Only the descriptor copy; the runtime value m_FloorHeight is set separately.
        m_Snap.FloorHeight = snapIn->FloorHeight;
    }

    if (m_DescriptorOwnerType != THORN_ENTITY_CAMERA && m_DescriptorOwnerType != THORN_ENTITY_MONITOR)
        return;

    // The input flags/type/tail are read only after the unlink.
    UnbindMonitorChildren();
    if ((snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) != 0 || snapIn->Type != THORN_ENTITY_CAMERA)
        return;

    // Raw stores in Near/Far/Fov/Aspect order.
    const int STORE_ORDER[4] = {THORN_CAMERA_NEAR, THORN_CAMERA_FAR, THORN_CAMERA_FOVH, THORN_CAMERA_ASPECT};
    for (int index = 0; index < 4; ++index)
    {
        const int field = STORE_ORDER[index];
        unsigned int word;
        std::memcpy(&word, reinterpret_cast<const unsigned char*>(&snapIn->Camera) +
                           field * sizeof(word), sizeof(word));
        std::memcpy(reinterpret_cast<unsigned char*>(&m_Snap.Camera) +
                    field * sizeof(word), &word, sizeof(word));
    }
}

const Vector* CThornEntity::InnerGetPos()
{
    GetRelativePosition(&m_Snap.Pos);
    return &m_Snap.Pos;
}

const Matrix* CThornEntity::InnerGetOrient()
{
    GetRelativeOrientation(&m_Snap.Orient);
    return &m_Snap.Orient;
}

// Retail: 0x06f40900
void CThornEntity::InnerSetPos(const Vector* pos)
{
    // After the store, a CAMERA entity that is not a MONITOR passes the position on to each
    // entity in m_MonitorLinks through its InnerSetPos.
    m_Snap.Pos = *pos;
    if (m_GeoControl != nullptr)
    {
        Vector world = *pos;
        if (m_ParentCsys != nullptr)
        {
            const ThornCsys* parent = m_ParentCsys;
            CI3DMathEngine* math = AcquireSceneEventMathEngine();
            Vector out;
            SceneMathTransform(math, &out, parent, pos);
            world = out;
        }
        m_GeoControl->SetPosition(&world);
    }
    // Only CAMERA/MONITOR entities fan out.
    if (!((m_DescriptorOwnerType == THORN_ENTITY_CAMERA || m_DescriptorOwnerType == THORN_ENTITY_MONITOR) &&
        m_Snap.Type != THORN_ENTITY_MONITOR))
        return;

    ThornMonitorLinkNode* node = m_MonitorLinks.Sentinel->Next;
    while (node != m_MonitorLinks.Sentinel)
    {
        node->Entity->InnerSetPos(pos);
        node = node->Next; // Read after the child callback.
    }
}

// Retail: 0x06f40ab0
void CThornEntity::InnerSetOrient(const Matrix* orient)
{
    // After the store, a CAMERA entity passes the orientation on to each entity in
    // m_MonitorLinks through its InnerSetOrient; MONITOR nodes are terminal. The copy goes
    // forward one word at a time, which is defined for overlap.
    for (int index = 0; index < 9; ++index)
        BitCopy((&m_Snap.Orient.e[0][0])[index], (&orient->e[0][0])[index]);
    if (m_GeoControl != nullptr)
    {
        Matrix world = *orient;
        if (m_ParentCsys != nullptr)
        {
            const ThornCsys* parent = m_ParentCsys;
            CI3DMathEngine* math = AcquireSceneEventMathEngine();
            Matrix out9;
            SceneMathMulMatrix(math, &out9, &parent->rotation, orient);
            world = out9;
        }
        m_GeoControl->SetOrientation(&world);
    }
    // Only CAMERA/MONITOR entities fan out.
    if (!((m_DescriptorOwnerType == THORN_ENTITY_CAMERA || m_DescriptorOwnerType == THORN_ENTITY_MONITOR) &&
        m_Snap.Type != THORN_ENTITY_MONITOR))
        return;

    ThornMonitorLinkNode* node = m_MonitorLinks.Sentinel->Next;
    while (node != m_MonitorLinks.Sentinel)
    {
        node->Entity->InnerSetOrient(orient);
        node = node->Next; // Read after the child callback.
    }
}

// Retail: 0x06f423d0
void CThornEntity::CaptureAudioProps(float* out8)
{
    // Optional GET (result ignored), then a raw forward 8-word copy.
    ISoundControl* control = m_SoundControl;
    if (control != nullptr)
        control->GetAudioProps(m_Audio, -1);
    CopyPoseWordsForward(out8, m_Audio, THORN_AUDIO_SLOT_COUNT);
}

// Retail: 0x06f42210
void CThornEntity::InitializeSoundDefaults()
{
    // The sound descriptor defaults: dmin=1, dmax=1e9, integer cones=360.
    // The constructor copies them to the runtime cache after ApplyDesc.
    std::memset(m_Audio, 0, sizeof(m_Audio));
    m_Audio[THORN_AUDIO_SLOT_DMIN] = 1.0f;
    m_Audio[THORN_AUDIO_SLOT_DMAX] = 1000000000.0f;
    const int DEFAULT_CONE_ANGLE = 360;
    BitCopy(m_Audio[THORN_AUDIO_SLOT_AIN], DEFAULT_CONE_ANGLE); // integer cone angles in float slots
    BitCopy(m_Audio[THORN_AUDIO_SLOT_AOUT], DEFAULT_CONE_ANGLE);
    std::memcpy(m_Snap.Audio, m_Audio, sizeof(m_Snap.Audio));
}

// Retail: 0x06f41a20
void CThornEntity::ReleaseLightControls()
{
    // The ID3DLightControl, then the ILightControl.
    ThornControlReleaseStage<ILightControl> lightTeardown(m_LightControl);
    ReleaseControl(m_D3DLightControl);
}

// A single successful query suffices. Later failures leave that success in effect.
int CThornEntity::InnerBindControls(void* engineObj)
{
    // Keyed on the constructed type, even if ApplyDesc changed the descriptor Type.
    const int type = m_DescriptorOwnerType;
    int result = -1;
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
    {
        BindQi(engineObj, IID_ICompoundControl, m_CompoundControl, result);
        BindQi(engineObj, IID_IIKControl, m_IkControl, result);
        BindQi(engineObj, IID_IGeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, IID_IUserEventControl, m_UserEventControl, result);
        BindQi(engineObj, IID_ISubtitleControl, m_SubtitleControl, result);
    }
    else if (type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_MONITOR)
    {
        // Geo, Camera, UserEvent, Subtitle, in this order.
        BindQi(engineObj, IID_IGeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, IID_ICameraControl, m_CameraControl, result);
        BindQi(engineObj, IID_IUserEventControl, m_UserEventControl, result);
        BindQi(engineObj, IID_ISubtitleControl, m_SubtitleControl, result);
    }
    else if (type == THORN_ENTITY_LIGHT)
    {
        BindQi(engineObj, IID_IGeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, IID_ILightControl, m_LightControl, result);
        BindQi(engineObj, IID_ID3DLightControl, m_D3DLightControl, result);
        BindQi(engineObj, IID_IUserEventControl, m_UserEventControl, result);
    }
    else if (type == THORN_ENTITY_SOUND)
    {
        BindQi(engineObj, IID_ISoundControl, m_SoundControl, result);
        BindQi(engineObj, IID_IGeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, IID_IUserEventControl, m_UserEventControl, result);
        BindQi(engineObj, IID_ISubtitleControl, m_SubtitleControl, result);
    }
    else if (type == THORN_ENTITY_MARKER || type == THORN_ENTITY_HARDPOINT)
    {
        BindQi(engineObj, IID_IGeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, IID_IUserEventControl, m_UserEventControl, result);
    }
    else if (type == THORN_ENTITY_SCENE || type == THORN_ENTITY_SUB_SCENE)
    {
        BindQi(engineObj, IID_IGeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, IID_ILightControl, m_LightControl, result);
        BindQi(engineObj, IID_IUserEventControl, m_UserEventControl, result);
        BindQi(engineObj, IID_IScriptControl, m_ScriptControl, result);
        BindQi(engineObj, IID_IFogControl, m_FogControl, result);
        BindQi(engineObj, IID_IReverbControl, m_ReverbControl, result);
        BindQi(engineObj, IID_ISubtitleControl, m_SubtitleControl, result);
        // An unset axis is replaced in descriptor and live blob alike.
        if (m_Snap.SceneBlob[THORN_SCENE_WORD_FRONT] == THORN_AXIS_UNSET)
        {
            m_Snap.SceneBlob[THORN_SCENE_WORD_FRONT] = THORN_AXIS_NEG_Z;
            m_LiveSceneBlob[THORN_SCENE_WORD_FRONT] = THORN_AXIS_NEG_Z;
        }
        if (m_Snap.SceneBlob[THORN_SCENE_WORD_UP] == THORN_AXIS_UNSET)
        {
            m_Snap.SceneBlob[THORN_SCENE_WORD_UP] = THORN_AXIS_Y;
            m_LiveSceneBlob[THORN_SCENE_WORD_UP] = THORN_AXIS_Y;
        }
    }
    else if (type == THORN_ENTITY_MOTION_PATH)
    {
        BindQi(engineObj, IID_IGeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, IID_IMotionPath, m_MotionPath, result);
        BindQi(engineObj, IID_IUserEventControl, m_UserEventControl, result);
    }
    else if (type == THORN_ENTITY_PSYS)
    {
        BindQi(engineObj, IID_IGeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, IID_IPSysControl, m_PsysControl, result);
        BindQi(engineObj, IID_IUserEventControl, m_UserEventControl, result);
    }
    else
    {
        BindQi(engineObj, IID_IGeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, IID_IUserEventControl, m_UserEventControl, result);
    }
    return result;
}

void CThornEntity::BindSceneFrame(ThornCsys* parentCsys, unsigned int* upAxisSink,
                                  unsigned int* frontAxisSink)
{
    m_ParentCsys = parentCsys;
    m_UpAxisSink = upAxisSink;
    m_FrontAxisSink = frontAxisSink;
}

// The temporary key is destroyed before the end() test.
char* CThornEntity::FindUserProp(const char* key)
{
    ThornUserProps::iterator prop;
    {
        const std::string keyOwner(key, std::strlen(key));
        prop = m_UserProps->find(keyOwner);
    }
    if (prop == m_UserProps->end())
        return nullptr;
    return prop->second.data();
}

// Value string, key string, pair copy, then a unique insert.
void CThornEntity::SetUserProp(const char* key, const char* value)
{
    ThornUserProps::iterator prop;
    {
        const std::string keyOwner(key, std::strlen(key));
        prop = m_UserProps->find(keyOwner);
    }
    if (prop != m_UserProps->end())
    {
        prop->second.assign(value, std::strlen(value));
        return;
    }
    const std::string valueOwner(value, std::strlen(value));
    const std::string keyOwner(key, std::strlen(key));
    const std::pair<std::string, std::string> property(keyOwner, valueOwner);
    m_UserProps->insert(property);
}

void CThornEntity::InnerUnbindControls()
{
    // The release orders differ from the destructors'.
    // Keyed on the constructed type, even if ApplyDesc changed m_Snap.Type.
    const int type = m_DescriptorOwnerType;
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
    {
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_IkControl);
        ReleaseControl(m_CompoundControl);
        ReleaseControl(m_UserEventControl);
        ReleaseControl(m_SubtitleControl);
    }
    else if (type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_MONITOR)
    {
        // Child unlink, then Camera, Geo, UserEvent, Subtitle.
        UnbindMonitorChildren();
        ReleaseControl(m_CameraControl);
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_UserEventControl);
        ReleaseControl(m_SubtitleControl);
    }
    else if (type == THORN_ENTITY_LIGHT)
    {
        // ILightControl before ID3DLightControl, unlike ReleaseLightControls.
        ReleaseControl(m_LightControl);
        ReleaseControl(m_D3DLightControl);
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_UserEventControl);
    }
    else if (type == THORN_ENTITY_SOUND)
    {
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_SoundControl);
        ReleaseControl(m_UserEventControl);
        ReleaseControl(m_SubtitleControl);
    }
    else if (type == THORN_ENTITY_SCENE || type == THORN_ENTITY_SUB_SCENE)
    {
        ReleaseSceneBoundControls();
    }
    else if (type == THORN_ENTITY_MOTION_PATH)
    {
        ReleaseMotionPathControls();
    }
    else if (type == THORN_ENTITY_PSYS)
    {
        // Geo, Psys, then UserEvent.
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_PsysControl);
        ReleaseControl(m_UserEventControl);
    }
    else
    {
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_UserEventControl);
    }
}

void CThornEntity::ReleaseDerivedControls()
{
    // Keyed on the constructed type. The common User/Geo controls are released
    // later, after the common data teardown.
    const int type = m_DescriptorOwnerType;
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
    {
        // Each field is read only when its stage runs.
        ThornControlReleaseStage<ICompoundControl> compoundTeardown(m_CompoundControl);
        ThornControlReleaseStage<IIKControl> ikTeardown(m_IkControl);
        ReleaseControl(m_SubtitleControl);
        return;
    }
    else if (type == THORN_ENTITY_LIGHT)
        ReleaseLightControls();
    else if (type == THORN_ENTITY_SOUND)
    {
        ThornControlReleaseStage<ISoundControl> soundTeardown(m_SoundControl);
        ReleaseControl(m_SubtitleControl);
    }
    else if (type == THORN_ENTITY_MOTION_PATH)
        ReleaseControl(m_MotionPath);
}

// Retail: 0x06f433c0
void CThornEntity::ReleaseSceneBoundControls()
{
    // Geo, Light, UserEvent, Script, Fog, Subtitle. m_ReverbControl is not released on this
    // unbind path; the scene destructor releases it later.
    ReleaseControl(m_GeoControl);
    ReleaseControl(m_LightControl);
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_ScriptControl);
    ReleaseControl(m_FogControl);
    ReleaseControl(m_SubtitleControl);
}

// Retail: 0x06f42c60
void CThornEntity::ReleaseMotionPathControls()
{
    // IMotionPath, Geo, UserEvent: not the reverse of the bind sequence.
    ReleaseControl(m_MotionPath);
    ReleaseControl(m_GeoControl);
    ReleaseControl(m_UserEventControl);
}

// Retail: 0x06f427d0
void CThornEntity::BindMotionPathFromDescObject()
{
    // The path type text is copied into m_PathType again before any interface call.
    const char* source = m_Snap.MotionPath.PathType;
    if (source != nullptr)
        AssignMotionPathType(source, true);
    // Releases the old m_MotionPathBoundObject, takes the descriptor's path object (AddRef),
    // releases m_MotionPath, then queries IMotionPath from the bound object straight into
    // m_MotionPath.
    if (m_MotionPathBoundObject != nullptr)
        m_MotionPathBoundObject->Release();
    // The descriptor's path object is read after the Release.
    m_MotionPathBoundObject = m_Snap.MotionPath.MotionPath;
    if (m_MotionPathBoundObject == nullptr)
        return;
    m_MotionPathBoundObject->AddRef();
    ReleaseControl(m_MotionPath);
    m_MotionPathBoundObject->QueryInterface(IID_IMotionPath,
                                          reinterpret_cast<void**>(&m_MotionPath));
}

// Copies 15 words, mirrors words 5/6 through the optional output pointers, and pushes the
// colour to the light control on mask bit 1.
// Retail: 0x06f431d0
void CThornEntity::ApplySceneBlob(const void* sceneBlob, unsigned char mask)
{
    const unsigned char* source = static_cast<const unsigned char*>(sceneBlob);
    for (int index = 0; index < THORN_SCENE_WORD_COUNT; ++index)
    {
        unsigned int word;
        std::memcpy(&word, source + index * sizeof(word), sizeof(word));
        m_LiveSceneBlob[index] = word;
    }
    if (m_UpAxisSink != nullptr)
        *m_UpAxisSink = m_LiveSceneBlob[THORN_SCENE_WORD_UP];
    if (m_FrontAxisSink != nullptr)
        *m_FrontAxisSink = m_LiveSceneBlob[THORN_SCENE_WORD_FRONT];
    if (m_LightControl != nullptr && (mask & 1) != 0)
    {
        // SetColor reads RGB words 0..2.
        m_LightControl->SetColor(reinterpret_cast<int*>(m_LiveSceneBlob));
    }
}

// m_GeoControl GetPosition, then the inline parent inverse and TransformXform through the
// scene math engine.
// Retail: 0x06f409a0
void CThornEntity::GetRelativePosition(Vector* position)
{
    if (m_GeoControl == nullptr)
        return;
    m_GeoControl->GetPosition(position);
    if (m_ParentCsys == nullptr)
        return;

    const ThornCsys* parent = m_ParentCsys;
    Transform inv;
    InvertEventParentCsys(&inv, parent, EventInverseNegateOrder::POSITION);
    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Vector result;
    SceneMathTransform(math, &result, &inv, position);
    *position = result;
}

// m_GeoControl GetOrientation, then the inline parent inverse and MulMatrix through the
// scene math engine. The inverse translation is computed although only the rotation is
// used.
// Retail: 0x06f40b30
void CThornEntity::GetRelativeOrientation(Matrix* orientation)
{
    if (m_GeoControl == nullptr)
        return;
    m_GeoControl->GetOrientation(orientation);
    if (m_ParentCsys == nullptr)
        return;

    const ThornCsys* parent = m_ParentCsys;
    Transform inv;
    InvertEventParentCsys(&inv, parent, EventInverseNegateOrder::ORIENTATION);
    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Matrix result;
    SceneMathMulMatrix(math, &result, &inv.rotation, orientation);
    *orientation = result;
}

// Copies 8 words into m_Audio, then calls SetAudioProps.
// Retail: 0x06f423a0
void CThornEntity::ApplyAudioProps(const float* props8)
{
    // The control is read before the copy.
    ISoundControl* control = m_SoundControl;
    CopyPoseWordsForward(m_Audio, props8, THORN_AUDIO_SLOT_COUNT);
    if (control != nullptr)
        control->SetAudioProps(m_Audio, -1);
}

// Publish the runtime values to the camera before forwarding them to its monitors.
// Retail: 0x06f41540
void CThornEntity::ApplyCameraProps(const float* fovNearFarAspect)
{
    // Raw writes in near/far/fov/aspect order, before the setters.
    const int STORE_ORDER[4] = {THORN_CAMERA_NEAR, THORN_CAMERA_FAR, THORN_CAMERA_FOVH, THORN_CAMERA_ASPECT};
    for (int index = 0; index < 4; ++index)
    {
        const int field = STORE_ORDER[index];
        BitCopy(m_CameraRuntimeProps[field], fovNearFarAspect[field]);
    }
    if (m_CameraControl != nullptr)
    {
        // Every argument and receiver is reread after the preceding callback.
        m_CameraControl->SetFov(&m_CameraRuntimeProps[THORN_CAMERA_FOVH]);
        m_CameraControl->SetAspect(&m_CameraRuntimeProps[THORN_CAMERA_ASPECT]);
        m_CameraControl->SetNear(&m_CameraRuntimeProps[THORN_CAMERA_NEAR]);
        m_CameraControl->SetFar(&m_CameraRuntimeProps[THORN_CAMERA_FAR]);
    }
    if (m_Snap.Type == THORN_ENTITY_MONITOR)
        return;

    ThornMonitorLinkNode* node = m_MonitorLinks.Sentinel->Next;
    while (node != m_MonitorLinks.Sentinel)
    {
        node->Entity->ApplyCameraProps(m_CameraRuntimeProps);
        // Next is read after the child callback, not before.
        node = node->Next;
    }
}

// Erases the first link to other.
// Retail: 0x06f41660
unsigned char CThornEntity::RemoveMonitorLink(CThornEntity* other)
{
    ThornMonitorLinkNode* sentinel = m_MonitorLinks.Sentinel;
    ThornMonitorLinkNode* node = sentinel->Next;
    while (node != sentinel)
    {
        if (node->Entity == other)
        {
            m_MonitorLinks.Erase(node);
            return 1;
        }
        node = node->Next;
    }
    return 0;
}

// Retail: 0x06f416b0
unsigned char CThornEntity::UnbindMonitorChildren()
{
    ThornMonitorLinkNode* node = m_MonitorLinks.Sentinel->Next;
    while (node != m_MonitorLinks.Sentinel)
    {
        node->Entity->RemoveMonitorLink(this);
        // Next is read after the reciprocal removal. The loop continues at savedNext and
        // unbinds every link. The original continues at savedNext->Next and skips every other
        // link. StartSetCamera links no entity to itself, so the reciprocal removal never frees
        // node.
        ThornMonitorLinkNode* savedNext = node->Next;
        m_MonitorLinks.Erase(node);
        node = savedNext;
    }
    return 1; // Also for an empty list.
}

// Pushes the packed fog words of the live scene blob to the IFogControl, one setter per
// group of mask bits.
// Retail: 0x06f43140
void CThornEntity::ApplySceneFog(unsigned char mask)
{
    if (m_FogControl == nullptr)
        return;
    const unsigned char* fogBytes = reinterpret_cast<const unsigned char*>(&m_LiveSceneBlob[THORN_SCENE_WORD_FOG]);
    if ((mask & THORN_FOG_BIT_ON) != 0)
        m_FogControl->SetOn(fogBytes[0]);
    if ((mask & (THORN_FOG_BIT_TABLE | THORN_FOG_BIT_MODE)) != 0)
        m_FogControl->SetTableMode(fogBytes[1], m_LiveSceneBlob[THORN_SCENE_WORD_FOG_MODE]);
    if ((mask & (THORN_FOG_BIT_START | THORN_FOG_BIT_END | THORN_FOG_BIT_DENSITY)) != 0)
    {
        float rangeValues[3];
        std::memcpy(rangeValues, &m_LiveSceneBlob[THORN_SCENE_WORD_FOG_START], sizeof(rangeValues));
        m_FogControl->SetRangeValue(&rangeValues[0], &rangeValues[1], &rangeValues[2]);
    }
    if ((mask & THORN_FOG_BIT_COLOR) != 0)
    {
        // The packed block's int colour, not a float copy.
        m_FogControl->SetColor(reinterpret_cast<const int*>(&m_LiveSceneBlob[THORN_SCENE_WORD_FOG_COLOR]));
    }
}

// The descriptor's m_Snap.PsysSparam is untouched; m_PsysRuntimeSparam is runtime state.
// The value is read once and passed on unchanged.
// Retail: 0x06f43560
void CThornEntity::ApplyPsysSparam(const float* value)
{
    const float argument = *value;
    m_PsysRuntimeSparam = argument;
    // The control is read after the runtime float is stored.
    IPSysControl* control = m_PsysControl;
    if (control != nullptr)
    {
        control->SetSparam(argument);
    }
}

// Appends other unless already linked; returns 1 if added.
// Retail: 0x06f415f0
unsigned char CThornEntity::AddMonitorLink(CThornEntity* other)
{
    ThornMonitorLinkNode* sentinel = m_MonitorLinks.Sentinel;
    ThornMonitorLinkNode* node = sentinel->Next;
    while (node != sentinel)
    {
        if (node->Entity == other)
            return 0;
        node = node->Next;
    }
    ThornMonitorLinkNode* previous = sentinel->Previous;
    node = new ThornMonitorLinkNode;
    node->Next = sentinel;
    // A null tail falls back to node itself.
    if (previous == nullptr)
        previous = node;
    node->Previous = previous;
    sentinel->Previous = node;
    previous->Next = node;
    node->Entity = other;
    ++m_MonitorLinks.Count;
    return 1;
}

void CThornEntity::UnpackLightProps(const ThornLightProps* in)
{
    if (in == nullptr)
        return;
    if (m_Snap.Type != THORN_ENTITY_SCENE && m_Snap.Type != THORN_ENTITY_SUB_SCENE)
        return;
    m_SceneAmbient[0] = in->Color[0];
    m_SceneAmbient[1] = in->Color[1];
    m_SceneAmbient[2] = in->Color[2];
}

// Publish the live descriptor to the D3D control first. The second control
// receives integer colour channels derived from the live diffuse values.
// Retail: 0x06f41b00
void CThornEntity::ApplyLightProps(const ThornLightProps* props)
{
    ID3DLightControl* d3DLight = m_D3DLightControl;
    ThornLightProps& live = m_LightEntityDescriptor;
    for (int index = 0; index < 36; ++index)
    {
        unsigned int word;
        std::memcpy(&word, reinterpret_cast<const unsigned char*>(props) +
                               index * sizeof(word), sizeof(word));
        std::memcpy(reinterpret_cast<unsigned char*>(&live) +
                        index * sizeof(word), &word, sizeof(word));
    }
    if (d3DLight != nullptr)
    {
        d3DLight->SetOn(live.On);
        m_D3DLightControl->SetDirection(&live.Direction);
        m_D3DLightControl->SetLight(&live.D3d);
    }
    ILightControl* light = m_LightControl;
    if (light == nullptr)
        return;

    int color[3];
    color[0] = LightColorToInteger(&live.D3d.Diffuse[0]);
    color[1] = LightColorToInteger(&live.D3d.Diffuse[1]);
    color[2] = LightColorToInteger(&live.D3d.Diffuse[2]);
    light->SetColor(color);
    m_LightControl->SetDirection(&live.Direction);
    m_LightControl->SetRange(live.D3d.Range);
    if (live.D3d.Type == THORN_LIGHT_POINT)
        m_LightControl->SetCutoff(-1.0f);
    else
        m_LightControl->SetCutoff(live.D3d.Phi * DEGREES_TO_RADIANS_FLOAT);
    m_LightControl->SetInfinite((live.D3d.Type == THORN_LIGHT_DIRECT) ? 1 : 0);
    m_LightControl->SetOn(live.On);
}

void CThornEntity::PackLightProps(ThornLightProps* out) const
{
    std::memset(out, 0, sizeof(*out));
    out->Color[0] = m_SceneAmbient[0];
    out->Color[1] = m_SceneAmbient[1];
    out->Color[2] = m_SceneAmbient[2];
}

// GETs into the entity's light descriptor, then copies it out.
void CThornEntity::CaptureLightProps(ThornLightProps* out)
{
    if (out == nullptr)
        return;
    if (m_Snap.Type == THORN_ENTITY_LIGHT)
    {
        // Seeding from m_LightEntityDescriptor keeps the ScriptRange/ScriptCutoff and D3d
        // Position/Direction/Falloff words that have no normalized field. With no control bound
        // the record is copied untouched.
        *out = m_LightEntityDescriptor;
        if (m_D3DLightControl != nullptr)
        {
            m_D3DLightControl->GetLight(&out->D3d);
            m_D3DLightControl->GetOn(&out->On);
            m_D3DLightControl->GetDirection(&out->Direction);
        }
        else if (m_LightControl != nullptr)
        {
            m_LightControl->GetColor(out->Color);
            m_LightControl->GetDirection(&out->Direction);
            m_LightControl->GetRange(&out->ScriptRange);
            m_LightControl->GetCutoff(&out->ScriptCutoff);
            m_LightControl->GetInfinite(&out->Infinite);
            m_LightControl->GetOn(&out->On);
            ConvertCompactLight(out);
        }
        m_LightEntityDescriptor = *out;
        return;
    }
    if (m_Snap.Type == THORN_ENTITY_SCENE)
    {
        // Only the three ambient words (ILightControl::GetColor) are read back. The tick's SCENE
        // sink copies only Color[0..2].
        PackLightProps(out);
        if (m_LightControl == nullptr)
            return;

        ThornLightProps live;
        CopyLightProps(&live, out);
        m_LightControl->GetColor(live.Color);
        m_SceneAmbient[0] = live.Color[0];
        m_SceneAmbient[1] = live.Color[1];
        m_SceneAmbient[2] = live.Color[2];
        out->Color[0] = live.Color[0];
        out->Color[1] = live.Color[1];
        out->Color[2] = live.Color[2];
        return;
    }
    // Other entity types: the output is zeroed.
    std::memset(out, 0, sizeof(*out));
}

// The LIGHT tick's secondary capture: GETs from the bound control into the entity's own light
// descriptor in place.
const ThornLightProps& CThornEntity::RefreshLightProps()
{
    ThornLightProps& live = m_LightEntityDescriptor;
    if (m_D3DLightControl != nullptr)
    {
        // The control is reread before each call.
        m_D3DLightControl->GetLight(&live.D3d);
        m_D3DLightControl->GetOn(&live.On);
        m_D3DLightControl->GetDirection(&live.Direction);
    }
    else if (m_LightControl != nullptr)
    {
        m_LightControl->GetColor(live.Color);
        m_LightControl->GetDirection(&live.Direction);
        m_LightControl->GetRange(&live.ScriptRange);
        m_LightControl->GetCutoff(&live.ScriptCutoff);
        m_LightControl->GetInfinite(&live.Infinite);
        m_LightControl->GetOn(&live.On);
        ConvertCompactLightToD3d(&live, &live.D3d);
    }
    return live;
}

void CThornEntity::GetLivePose(Vector* pos, Matrix* orient)
{
    Copy3(pos, &m_Snap.Pos);
    Copy9(orient, &m_Snap.Orient);
    if (m_GeoControl != nullptr)
    {
        m_GeoControl->GetPosition(pos);
        m_GeoControl->GetOrientation(orient);
    }
}

void CThornEntity::CaptureCameraProps(float* out4)
{
    if (m_CameraControl != nullptr)
    {
        // The GET results go into the runtime cache.
        m_CameraControl->GetFov(&m_CameraRuntimeProps[THORN_CAMERA_FOVH]);
        m_CameraControl->GetNear(&m_CameraRuntimeProps[THORN_CAMERA_NEAR]);
        m_CameraControl->GetFar(&m_CameraRuntimeProps[THORN_CAMERA_FAR]);
        m_CameraControl->GetAspect(&m_CameraRuntimeProps[THORN_CAMERA_ASPECT]);
    }
    // Forward raw copy, one word at a time.
    for (int index = 0; index < 4; ++index)
        BitCopy(out4[index], m_CameraRuntimeProps[index]);
}

void CThornEntity::CaptureSceneFog()
{
    IFogControl* control = m_FogControl;
    if (control != nullptr)
        control->GetPacked(reinterpret_cast<ThornFog8*>(&m_LiveSceneBlob[THORN_SCENE_WORD_FOG]));
}

// ILightControl::GetColor into the first three live blob words.
void CThornEntity::RefreshSceneAmbient()
{
    if (m_LightControl != nullptr)
        m_LightControl->GetColor(reinterpret_cast<int*>(m_LiveSceneBlob));
}

void CThornEntity::CapturePsysSparam()
{
    IPSysControl* control = m_PsysControl;
    if (control != nullptr)
        control->GetSparam(&m_PsysRuntimeSparam);
}
