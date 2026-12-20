// The Thorn entities: the monitor-link list (ThornMonitorLinks), the base class with the user
// properties, the descriptor and the pose, one class per entity kind with its controls, its
// properties and the captures the events read, and the factory CreateThornEntity.
//
// The classes are declared in ThornEntity.h. Helpers shared with the event and scene code are in
// ThornSceneInternal.h.
//
// Retail: Thorn.dll, the entity class of Src\THORN\Thorn.cpp.

#include "ThornEntity.h"
#include "ThornScene.h"
#include "ReadFile/ReadFile.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <malloc.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <windows.h>

#include "ThornSceneInternal.h"

// Constants local to this file.
namespace
{
    constexpr int SNAPSHOT_ALIGNMENT = 4;
    constexpr int SCENE_BIT_AMBIENT = 1;
    constexpr float POINT_LIGHT_CUTOFF = -1.0f;
    constexpr int ALL_AUDIO_PROPS = -1;
    constexpr unsigned int MAX_PATH_TYPE_LENGTH = 0xfffffffdu;
    constexpr int PATH_TYPE_CAPACITY_MASK = 31;
} // namespace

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

    // Releases and clears slot, then QIs straight into it (a failed QI leaves whatever the callee
    // wrote). A successful query sets bound.
    template <class ControlType>
    void BindQi(IDAComponent* object, const char* iid, ControlType*& slot, bool& bound)
    {
        if (slot != nullptr)
        {
            ControlType* previous = slot;
            previous->Release();
            slot = nullptr;
        }
        const Genresult hr = object->QueryInterface(iid, reinterpret_cast<void**>(&slot));
        if (hr >= 0)
            bound = true;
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

// The entity class of type. Construction completes before AddEntityFromDesc binds or publishes
// the entity.
CThornEntity* CreateThornEntity(int type, const ThornEntitySnap* desc)
{
    switch (type)
    {
    case THORN_ENTITY_COMPOUND:
    case THORN_ENTITY_DEFORMABLE:
        return new CThornCompoundEntity(desc);
    case THORN_ENTITY_CAMERA:
    case THORN_ENTITY_MONITOR:
        return new CThornCameraEntity(desc);
    case THORN_ENTITY_LIGHT:
        return new CThornLightEntity(desc);
    case THORN_ENTITY_SOUND:
        return new CThornSoundEntity(desc);
    case THORN_ENTITY_MARKER:
    case THORN_ENTITY_HARDPOINT:
        return new CThornMarkerEntity(desc);
    case THORN_ENTITY_SCENE:
        return new CThornSceneEntity(desc, false);
    case THORN_ENTITY_SUB_SCENE:
        return new CThornSceneEntity(desc, true);
    case THORN_ENTITY_MOTION_PATH:
        return new CThornMotionPathEntity(desc);
    case THORN_ENTITY_PSYS:
        return new CThornPsysEntity(desc);
    }
    return nullptr;
}

// --- CThornEntity ---------------------------------------------------------------------------

// Every member starts at zero (value-initialised), apart from the ones set here. The name and
// template are copied before the descriptor pose is taken.
CThornEntity::CThornEntity(const ThornEntitySnap* desc)
    : m_Snap(), m_LoadPos(), m_LoadOrient(), m_GeoControl(), m_UserEventControl(),
      m_SubtitleControl(), m_NameStorage(std::in_place), m_TemplateStorage(std::in_place),
      m_UserProps(std::in_place), m_ParentCsys()
{
    MatrixSetIdentity(m_Snap.Orient);
    // Every kind's descriptor tail starts with the camera defaults; the kinds with a tail of
    // their own overwrite it.
    m_Snap.Camera.Fovh = 60.0f;
    m_Snap.Camera.NearPlane = 0.1f;
    m_Snap.Camera.FarPlane = 100000.0f;
    m_Snap.Camera.Aspect = 4.0f / 3.0f;
    AssignEntityName(desc->Name);
    AssignEntityTemplate(desc->TemplateName);
    m_LoadPos = desc->Pos;
    m_LoadOrient = desc->Orient;
}

// The subclass destructors release every control first; the common teardown then finds the geo
// and user-event slots empty.
CThornEntity::~CThornEntity()
{
    ReleaseCommonEntityState();
}

// Retail: 0x06f405e0
void CThornEntity::ReleaseCommonEntityState()
{
    m_UserProps.reset();
    m_TemplateStorage.reset();
    m_NameStorage.reset();
    // User is released before Geo.
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_GeoControl);
}

char* CThornEntity::AssignEntityName(const char* source)
{
    if (source == nullptr)
        return nullptr;
    const std::size_t length = std::strlen(source);
    const std::size_t snapshotSize =
        (length + SNAPSHOT_ALIGNMENT) & ~std::size_t(SNAPSHOT_ALIGNMENT - 1);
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
    const std::size_t snapshotSize =
        (length + SNAPSHOT_ALIGNMENT) & ~std::size_t(SNAPSHOT_ALIGNMENT - 1);
    char* snapshot = static_cast<char*>(_alloca(snapshotSize));
    std::memcpy(snapshot, source, length + 1);
    m_TemplateStorage->assign(snapshot, length);
    return m_TemplateStorage->data();
}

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
    m_Snap.Name = AssignEntityName(snap->Name);
    m_Snap.TemplateName = AssignEntityTemplate(snap->TemplateName);

    // With a parent csys bound, the incoming world pose is first converted into the parent
    // frame in place (parent inverse, then the math engine's TransformXform for Pos and
    // MulMatrix for Orient).
    if (m_ParentCsys != nullptr)
    {
        const Transform inv = InvertTransform(*m_ParentCsys);
        CI3DMathEngine* math = AcquireThornMathEngine();
        Vector localPos;
        SceneMathTransform(math, &localPos, &inv, &m_Snap.Pos);
        m_Snap.Pos = localPos;
        Matrix localOrient;
        SceneMathMulMatrix(math, &localOrient, &inv.rotation, &m_Snap.Orient);
        m_Snap.Orient = localOrient;
    }

    // A plain copy of the pose, with no control publish (InnerSetPos / InnerSetOrient are called
    // by the constructors only). m_LoadPos and m_LoadOrient are what GetEntityPos and
    // GetEntityOrient report.
    m_LoadPos = m_Snap.Pos;
    m_LoadOrient = m_Snap.Orient;

    ApplyTypeDesc(*snap);
}

void CThornEntity::BindSceneFrame(ThornCsys* parentCsys, unsigned int* upAxisSink,
                                  unsigned int* frontAxisSink)
{
    m_ParentCsys = parentCsys;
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
    m_Snap.Pos = *pos;
    if (m_GeoControl == nullptr)
        return;
    Vector world = *pos;
    if (m_ParentCsys != nullptr)
    {
        const ThornCsys* parent = m_ParentCsys;
        CI3DMathEngine* math = AcquireThornMathEngine();
        Vector out;
        SceneMathTransform(math, &out, parent, pos);
        world = out;
    }
    m_GeoControl->SetPosition(&world);
}

// Retail: 0x06f40ab0
void CThornEntity::InnerSetOrient(const Matrix* orient)
{
    m_Snap.Orient = *orient;
    if (m_GeoControl == nullptr)
        return;
    Matrix world = *orient;
    if (m_ParentCsys != nullptr)
    {
        const ThornCsys* parent = m_ParentCsys;
        CI3DMathEngine* math = AcquireThornMathEngine();
        Matrix out9;
        SceneMathMulMatrix(math, &out9, &parent->rotation, orient);
        world = out9;
    }
    m_GeoControl->SetOrientation(&world);
}

void CThornEntity::GetLivePose(Vector* pos, Matrix* orient)
{
    *pos = m_Snap.Pos;
    *orient = m_Snap.Orient;
    if (m_GeoControl != nullptr)
    {
        m_GeoControl->GetPosition(pos);
        m_GeoControl->GetOrientation(orient);
    }
}

// m_GeoControl GetPosition, then the parent csys inverse and TransformXform through the math
// engine.
// Retail: 0x06f409a0
void CThornEntity::GetRelativePosition(Vector* position)
{
    if (m_GeoControl == nullptr)
        return;
    m_GeoControl->GetPosition(position);
    if (m_ParentCsys == nullptr)
        return;

    const Transform inv = InvertTransform(*m_ParentCsys);
    CI3DMathEngine* math = AcquireThornMathEngine();
    Vector result;
    SceneMathTransform(math, &result, &inv, position);
    *position = result;
}

// m_GeoControl GetOrientation, then the parent csys inverse and MulMatrix through the math
// engine. The inverse translation is computed although only the rotation is used.
// Retail: 0x06f40b30
void CThornEntity::GetRelativeOrientation(Matrix* orientation)
{
    if (m_GeoControl == nullptr)
        return;
    m_GeoControl->GetOrientation(orientation);
    if (m_ParentCsys == nullptr)
        return;

    const Transform inv = InvertTransform(*m_ParentCsys);
    CI3DMathEngine* math = AcquireThornMathEngine();
    Matrix result;
    SceneMathMulMatrix(math, &result, &inv.rotation, orientation);
    *orientation = result;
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

// --- CThornCompoundEntity -------------------------------------------------------------------

CThornCompoundEntity::CThornCompoundEntity(const ThornEntitySnap* desc)
    : CThornEntity(desc), m_CompoundControl(), m_IkControl(), m_FloorHeight()
{
    m_Snap.FloorHeight = 0.0f;
    ApplyDesc(desc);
    // The runtime floor height and the pose are set after ApplyDesc.
    m_FloorHeight = m_Snap.FloorHeight;
    InnerSetPos(&m_LoadPos);
    InnerSetOrient(&m_LoadOrient);
}

CThornCompoundEntity::~CThornCompoundEntity()
{
    ReleaseControls();
}

void CThornCompoundEntity::ApplyTypeDesc(const ThornEntitySnap& snap)
{
    // Only the descriptor copy; the runtime value m_FloorHeight is set separately.
    if (!IsReference(snap) &&
        (snap.Type == THORN_ENTITY_COMPOUND || snap.Type == THORN_ENTITY_DEFORMABLE))
        m_Snap.FloorHeight = snap.FloorHeight;
}

bool CThornCompoundEntity::BindControls(IDAComponent* object)
{
    bool bound = false;
    BindQi(object, IID_ICompoundControl, m_CompoundControl, bound);
    BindQi(object, IID_IIKControl, m_IkControl, bound);
    BindQi(object, IID_IGeoTransformControl, m_GeoControl, bound);
    BindQi(object, IID_IUserEventControl, m_UserEventControl, bound);
    BindQi(object, IID_ISubtitleControl, m_SubtitleControl, bound);
    return bound;
}

void CThornCompoundEntity::UnbindControls()
{
    ReleaseControls();
}

// Subtitle, UserEvent, Geo, IK, Compound: the reverse of BindControls.
void CThornCompoundEntity::ReleaseControls()
{
    ReleaseControl(m_SubtitleControl);
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_GeoControl);
    ReleaseControl(m_IkControl);
    ReleaseControl(m_CompoundControl);
}

// --- CThornCameraEntity ---------------------------------------------------------------------

CThornCameraEntity::CThornCameraEntity(const ThornEntitySnap* desc)
    : CThornEntity(desc), m_CameraControl(), m_MonitorLinks(), m_CameraRuntimeProps()
{
    m_MonitorLinks.Initialize();
    ApplyDesc(desc);
    ApplyCameraProps(&m_Snap.Camera.Fovh);
    InnerSetPos(&m_LoadPos);
    InnerSetOrient(&m_LoadOrient);
}

// Unlike Detach, the linked entities keep their links to this one; m_MonitorLinks frees its own
// nodes after this, before the common teardown.
CThornCameraEntity::~CThornCameraEntity()
{
    ReleaseControls();
}

void CThornCameraEntity::ApplyTypeDesc(const ThornEntitySnap& snap)
{
    // The input flags/type/tail are read only after the unlink.
    UnbindMonitorChildren();
    if (IsReference(snap) || snap.Type != THORN_ENTITY_CAMERA)
        return;

    m_Snap.Camera = snap.Camera;
}

bool CThornCameraEntity::BindControls(IDAComponent* object)
{
    bool bound = false;
    BindQi(object, IID_IGeoTransformControl, m_GeoControl, bound);
    BindQi(object, IID_ICameraControl, m_CameraControl, bound);
    BindQi(object, IID_IUserEventControl, m_UserEventControl, bound);
    BindQi(object, IID_ISubtitleControl, m_SubtitleControl, bound);
    return bound;
}

void CThornCameraEntity::UnbindControls()
{
    // The linked entities are unlinked before the controls go.
    UnbindMonitorChildren();
    ReleaseControls();
}

// Subtitle, UserEvent, Camera, Geo: the reverse of BindControls.
void CThornCameraEntity::ReleaseControls()
{
    ReleaseControl(m_SubtitleControl);
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_CameraControl);
    ReleaseControl(m_GeoControl);
}

// After the store, a camera that is not a MONITOR passes the position on to each linked entity.
void CThornCameraEntity::InnerSetPos(const Vector* pos)
{
    CThornEntity::InnerSetPos(pos);
    if (m_Snap.Type == THORN_ENTITY_MONITOR)
        return;

    ThornMonitorLinkNode* node = m_MonitorLinks.Sentinel->Next;
    while (node != m_MonitorLinks.Sentinel)
    {
        node->Entity->InnerSetPos(pos);
        node = node->Next; // Read after the child callback.
    }
}

// After the store, a camera that is not a MONITOR passes the orientation on to each linked
// entity.
void CThornCameraEntity::InnerSetOrient(const Matrix* orient)
{
    CThornEntity::InnerSetOrient(orient);
    if (m_Snap.Type == THORN_ENTITY_MONITOR)
        return;

    ThornMonitorLinkNode* node = m_MonitorLinks.Sentinel->Next;
    while (node != m_MonitorLinks.Sentinel)
    {
        node->Entity->InnerSetOrient(orient);
        node = node->Next; // Read after the child callback.
    }
}

void CThornCameraEntity::CaptureCameraProps(float* out4)
{
    if (m_CameraControl != nullptr)
    {
        // The GET results go into the runtime cache.
        m_CameraControl->GetFov(&m_CameraRuntimeProps[THORN_CAMERA_FOVH]);
        m_CameraControl->GetNear(&m_CameraRuntimeProps[THORN_CAMERA_NEAR]);
        m_CameraControl->GetFar(&m_CameraRuntimeProps[THORN_CAMERA_FAR]);
        m_CameraControl->GetAspect(&m_CameraRuntimeProps[THORN_CAMERA_ASPECT]);
    }
    std::copy_n(m_CameraRuntimeProps, 4, out4);
}

// Publish the runtime values to the camera before forwarding them to its monitors.
// Retail: 0x06f41540
void CThornCameraEntity::ApplyCameraProps(const float* fovNearFarAspect)
{
    // The runtime values are written before the setters.
    std::copy_n(fovNearFarAspect, 4, m_CameraRuntimeProps);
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

// Appends other unless already linked; returns true if added.
// Retail: 0x06f415f0
bool CThornCameraEntity::AddMonitorLink(CThornCameraEntity* other)
{
    ThornMonitorLinkNode* sentinel = m_MonitorLinks.Sentinel;
    ThornMonitorLinkNode* node = sentinel->Next;
    while (node != sentinel)
    {
        if (node->Entity == other)
            return false;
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
    return true;
}

// Erases the first link to other.
// Retail: 0x06f41660
bool CThornCameraEntity::RemoveMonitorLink(CThornCameraEntity* other)
{
    ThornMonitorLinkNode* sentinel = m_MonitorLinks.Sentinel;
    ThornMonitorLinkNode* node = sentinel->Next;
    while (node != sentinel)
    {
        if (node->Entity == other)
        {
            m_MonitorLinks.Erase(node);
            return true;
        }
        node = node->Next;
    }
    return false;
}

// Retail: 0x06f416b0
void CThornCameraEntity::UnbindMonitorChildren()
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
}

// --- CThornLightEntity ----------------------------------------------------------------------

CThornLightEntity::CThornLightEntity(const ThornEntitySnap* desc)
    : CThornEntity(desc), m_LightControl(), m_D3DLightControl(), m_LightEntityDescriptor()
{
    ThornInitLightEntityDefaults(&m_LightEntityDescriptor);
    ThornInitLightEntityDefaults(&m_Snap.Light);
    ApplyDesc(desc);
    ApplyLightProps(&m_Snap.Light);
    InnerSetPos(&m_LoadPos);
    InnerSetOrient(&m_LoadOrient);
}

// Retail: 0x06f41a20
CThornLightEntity::~CThornLightEntity()
{
    ReleaseControls();
}

void CThornLightEntity::ApplyTypeDesc(const ThornEntitySnap& snap)
{
    if (!IsReference(snap) && snap.Type == THORN_ENTITY_LIGHT)
        m_Snap.Light = snap.Light;
}

bool CThornLightEntity::BindControls(IDAComponent* object)
{
    bool bound = false;
    BindQi(object, IID_IGeoTransformControl, m_GeoControl, bound);
    BindQi(object, IID_ILightControl, m_LightControl, bound);
    BindQi(object, IID_ID3DLightControl, m_D3DLightControl, bound);
    BindQi(object, IID_IUserEventControl, m_UserEventControl, bound);
    return bound;
}

void CThornLightEntity::UnbindControls()
{
    ReleaseControls();
}

// UserEvent, D3DLight, Light, Geo: the reverse of BindControls.
void CThornLightEntity::ReleaseControls()
{
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_D3DLightControl);
    ReleaseControl(m_LightControl);
    ReleaseControl(m_GeoControl);
}

// Publish the live descriptor to the D3D control first. The second control
// receives integer colour channels derived from the live diffuse values.
// Retail: 0x06f41b00
void CThornLightEntity::ApplyLightProps(const ThornLightProps* props)
{
    ID3DLightControl* d3DLight = m_D3DLightControl;
    m_LightEntityDescriptor = *props;
    ThornLightProps& live = m_LightEntityDescriptor;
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
        m_LightControl->SetCutoff(POINT_LIGHT_CUTOFF);
    else
        m_LightControl->SetCutoff(live.D3d.Phi * DEGREES_TO_RADIANS_FLOAT);
    m_LightControl->SetInfinite((live.D3d.Type == THORN_LIGHT_DIRECT) ? 1 : 0);
    m_LightControl->SetOn(live.On);
}

void CThornLightEntity::CaptureLightProps(ThornLightProps* out)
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
}

// The LIGHT tick's secondary capture: GETs from the bound control into the entity's own light
// descriptor in place.
const ThornLightProps& CThornLightEntity::RefreshLightProps()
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

// --- CThornSoundEntity ----------------------------------------------------------------------

CThornSoundEntity::CThornSoundEntity(const ThornEntitySnap* desc)
    : CThornEntity(desc), m_SoundControl(), m_Audio()
{
    InitializeSoundDefaults();
    ApplyDesc(desc);
    ApplyAudioProps(&m_Snap.Audio);
    InnerSetPos(&m_LoadPos);
    InnerSetOrient(&m_LoadOrient);
}

CThornSoundEntity::~CThornSoundEntity()
{
    ReleaseControls();
}

void CThornSoundEntity::ApplyTypeDesc(const ThornEntitySnap& snap)
{
    if (!IsReference(snap) && snap.Type == THORN_ENTITY_SOUND)
        m_Snap.Audio = snap.Audio;
}

bool CThornSoundEntity::BindControls(IDAComponent* object)
{
    bool bound = false;
    BindQi(object, IID_ISoundControl, m_SoundControl, bound);
    BindQi(object, IID_IGeoTransformControl, m_GeoControl, bound);
    BindQi(object, IID_IUserEventControl, m_UserEventControl, bound);
    BindQi(object, IID_ISubtitleControl, m_SubtitleControl, bound);
    return bound;
}

void CThornSoundEntity::UnbindControls()
{
    ReleaseControls();
}

// Subtitle, UserEvent, Geo, Sound: the reverse of BindControls.
void CThornSoundEntity::ReleaseControls()
{
    ReleaseControl(m_SubtitleControl);
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_GeoControl);
    ReleaseControl(m_SoundControl);
}

// Retail: 0x06f42210
void CThornSoundEntity::InitializeSoundDefaults()
{
    // The sound descriptor defaults: dmin=1, dmax=1e9, cones=360 degrees.
    // The constructor applies them to the sound control after ApplyDesc.
    const int DEFAULT_CONE_ANGLE = 360;
    m_Audio = {};
    m_Audio.Dmin = 1.0f;
    m_Audio.Dmax = 1000000000.0f;
    m_Audio.Ain = DEFAULT_CONE_ANGLE;
    m_Audio.Aout = DEFAULT_CONE_ANGLE;
    m_Snap.Audio = m_Audio;
}

// Retail: 0x06f423d0
void CThornSoundEntity::CaptureAudioProps(ThornAudio8* out)
{
    // Optional GET (result ignored), then a copy of the properties.
    ISoundControl* control = m_SoundControl;
    if (control != nullptr)
        control->GetAudioProps(&m_Audio, ALL_AUDIO_PROPS);
    *out = m_Audio;
}

// Copies the properties into m_Audio, then calls SetAudioProps.
// Retail: 0x06f423a0
void CThornSoundEntity::ApplyAudioProps(const ThornAudio8* props)
{
    // The control is read before the copy.
    ISoundControl* control = m_SoundControl;
    m_Audio = *props;
    if (control != nullptr)
        control->SetAudioProps(&m_Audio, ALL_AUDIO_PROPS);
}

// --- CThornSceneEntity ----------------------------------------------------------------------

CThornSceneEntity::CThornSceneEntity(const ThornEntitySnap* desc, bool subScene)
    : CThornEntity(desc), m_SubScene(subScene), m_LightControl(), m_ScriptControl(),
      m_FogControl(), m_ReverbControl(), m_SceneAmbient(), m_LiveScene(), m_UpAxisSink(),
      m_FrontAxisSink()
{
    m_Snap.Scene = {};
    m_Snap.Scene.UpAxis = THORN_AXIS_UNSET;
    m_Snap.Scene.FrontAxis = THORN_AXIS_UNSET;
    ApplyDesc(desc);
    ApplySceneProps(&m_Snap.Scene, THORN_SCENE_ALL_PROPS);
    InnerSetPos(&m_LoadPos);
    InnerSetOrient(&m_LoadOrient);
}

CThornSceneEntity::~CThornSceneEntity()
{
    ReleaseControls();
}

void CThornSceneEntity::ApplyTypeDesc(const ThornEntitySnap& snap)
{
    if (IsReference(snap) || snap.Type != THORN_ENTITY_SCENE)
        return;
    m_Snap.Scene = snap.Scene;
    ApplySceneProps(&m_Snap.Scene, THORN_SCENE_ALL_PROPS);
}

bool CThornSceneEntity::BindControls(IDAComponent* object)
{
    bool bound = false;
    BindQi(object, IID_IGeoTransformControl, m_GeoControl, bound);
    BindQi(object, IID_ILightControl, m_LightControl, bound);
    BindQi(object, IID_IUserEventControl, m_UserEventControl, bound);
    BindQi(object, IID_IScriptControl, m_ScriptControl, bound);
    BindQi(object, IID_IFogControl, m_FogControl, bound);
    BindQi(object, IID_IReverbControl, m_ReverbControl, bound);
    BindQi(object, IID_ISubtitleControl, m_SubtitleControl, bound);
    // An unset axis is replaced in descriptor and live scene alike.
    if (m_Snap.Scene.FrontAxis == THORN_AXIS_UNSET)
    {
        m_Snap.Scene.FrontAxis = THORN_AXIS_NEG_Z;
        m_LiveScene.FrontAxis = THORN_AXIS_NEG_Z;
    }
    if (m_Snap.Scene.UpAxis == THORN_AXIS_UNSET)
    {
        m_Snap.Scene.UpAxis = THORN_AXIS_Y;
        m_LiveScene.UpAxis = THORN_AXIS_Y;
    }
    return bound;
}

// Retail: 0x06f433c0
void CThornSceneEntity::UnbindControls()
{
    ReleaseControls();
}

// Subtitle, Reverb, Fog, Script, UserEvent, Light, Geo: the reverse of BindControls.
void CThornSceneEntity::ReleaseControls()
{
    ReleaseControl(m_SubtitleControl);
    ReleaseControl(m_ReverbControl);
    ReleaseControl(m_FogControl);
    ReleaseControl(m_ScriptControl);
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_LightControl);
    ReleaseControl(m_GeoControl);
}

void CThornSceneEntity::BindSceneFrame(ThornCsys* parentCsys, unsigned int* upAxisSink,
                                       unsigned int* frontAxisSink)
{
    CThornEntity::BindSceneFrame(parentCsys, upAxisSink, frontAxisSink);
    m_UpAxisSink = upAxisSink;
    m_FrontAxisSink = frontAxisSink;
}

// Copies the scene properties, mirrors the up / front axes through the optional output pointers,
// and pushes the ambient colour to the light control on mask bit 1.
// Retail: 0x06f431d0
void CThornSceneEntity::ApplySceneProps(const ThornSceneProps* props, unsigned char mask)
{
    m_LiveScene = *props;
    if (m_UpAxisSink != nullptr)
        *m_UpAxisSink = m_LiveScene.UpAxis;
    if (m_FrontAxisSink != nullptr)
        *m_FrontAxisSink = m_LiveScene.FrontAxis;
    if (m_LightControl != nullptr && (mask & SCENE_BIT_AMBIENT) != 0)
        m_LightControl->SetColor(m_LiveScene.Ambient);
}

// Pushes the live scene's fog record to the IFogControl, one setter per group of mask bits.
// Retail: 0x06f43140
void CThornSceneEntity::ApplySceneFog(unsigned char mask)
{
    if (m_FogControl == nullptr)
        return;
    const ThornFog8& fog = m_LiveScene.Fog;
    if ((mask & THORN_FOG_BIT_ON) != 0)
        m_FogControl->SetOn(fog.On);
    if ((mask & (THORN_FOG_BIT_TABLE | THORN_FOG_BIT_MODE)) != 0)
        m_FogControl->SetTableMode(fog.Table, fog.Mode);
    if ((mask & (THORN_FOG_BIT_START | THORN_FOG_BIT_END | THORN_FOG_BIT_DENSITY)) != 0)
        m_FogControl->SetRangeValue(&fog.Start, &fog.End, &fog.Density);
    if ((mask & THORN_FOG_BIT_COLOR) != 0)
        m_FogControl->SetColor(fog.Color);
}

void CThornSceneEntity::CaptureSceneFog()
{
    IFogControl* control = m_FogControl;
    if (control != nullptr)
        control->GetPacked(&m_LiveScene.Fog);
}

// ILightControl::GetColor into the live scene's ambient colour.
void CThornSceneEntity::RefreshSceneAmbient()
{
    if (m_LightControl != nullptr)
        m_LightControl->GetColor(m_LiveScene.Ambient);
}

// Only the three ambient words are filled: read from the light control when bound, else the
// colour last read.
void CThornSceneEntity::CaptureAmbientLight(ThornLightProps* out)
{
    std::memset(out, 0, sizeof(*out));
    if (m_LightControl != nullptr)
        m_LightControl->GetColor(m_SceneAmbient);
    std::copy_n(m_SceneAmbient, 3, out->Color);
}

// --- CThornMotionPathEntity -----------------------------------------------------------------

CThornMotionPathEntity::CThornMotionPathEntity(const ThornEntitySnap* desc)
    : CThornEntity(desc), m_MotionPath(), m_MotionPathBoundObject(), m_PathType(),
      m_PathTypeCapacity()
{
    m_Snap.MotionPath = {nullptr, nullptr};
    ApplyDesc(desc);
    // The binding belongs to construction alone; UpdateEntity only applies the descriptor.
    BindMotionPathFromDescObject();
    InnerSetPos(&m_LoadPos);
    InnerSetOrient(&m_LoadOrient);
}

// The bound path object and the descriptor's path object, then the path type string and the
// controls. Each pointer is read after the preceding Release.
CThornMotionPathEntity::~CThornMotionPathEntity()
{
    if (m_MotionPathBoundObject != nullptr)
        m_MotionPathBoundObject->Release();
    if (m_Snap.MotionPath.MotionPath != nullptr)
        m_Snap.MotionPath.MotionPath->Release();
    m_PathType.reset();
    m_PathTypeCapacity = 0;
    ReleaseControls();
}

// The path type text and the retained path object.
void CThornMotionPathEntity::ApplyTypeDesc(const ThornEntitySnap& snap)
{
    if (IsReference(snap) || snap.Type != THORN_ENTITY_MOTION_PATH)
        return;

    // One string owner (m_PathType) and a separate descriptor pointer
    // (m_Snap.MotionPath.PathType). A null input clears only the pointer, keeping the owner.
    const ThornMotionPathDesc* desc = &snap.MotionPath;
    const char* source = desc->PathType;
    if (source != nullptr)
        m_Snap.MotionPath.PathType = AssignMotionPathType(source, false);
    else
        m_Snap.MotionPath.PathType = nullptr;

    // desc may alias the entity's own descriptor, so desc->MotionPath is read again
    // after the Release.
    if (m_Snap.MotionPath.MotionPath != nullptr)
        m_Snap.MotionPath.MotionPath->Release();
    m_Snap.MotionPath.MotionPath = desc->MotionPath;
    if (m_Snap.MotionPath.MotionPath != nullptr)
        m_Snap.MotionPath.MotionPath->AddRef();
}

// Owns the motion-path type string.
const char* CThornMotionPathEntity::AssignMotionPathType(const char* source, bool constructionCopy)
{
    static const char EMPTY_PATH_TYPE[] = "";
    const std::size_t length = std::strlen(source);
    if (length > MAX_PATH_TYPE_LENGTH)
        throw std::length_error("Thorn descriptor string too long");
    if (length == 0)
    {
        m_PathType.reset();
        m_PathTypeCapacity = 0;
        return EMPTY_PATH_TYPE;
    }
    // Enough capacity is reused only while it is at most 31.
    if (m_PathTypeCapacity < length ||
        (!constructionCopy && m_PathTypeCapacity > PATH_TYPE_CAPACITY_MASK))
    {
        // The old buffer stays alive until copied, since source may point into it.
        const std::unique_ptr<char[]> previous = std::move(m_PathType);
        m_PathTypeCapacity = 0;
        const std::size_t capacity = length | std::size_t(PATH_TYPE_CAPACITY_MASK);
        m_PathType.reset(new char[capacity + 1]);
        CopyMotionPathBytesForward(m_PathType.get(), source, length);
        m_PathType[length] = 0;
        m_PathTypeCapacity = capacity;
    }
    else
    {
        CopyMotionPathBytesForward(m_PathType.get(), source, length);
        m_PathType[length] = 0;
    }
    return m_PathType.get();
}

bool CThornMotionPathEntity::BindControls(IDAComponent* object)
{
    bool bound = false;
    BindQi(object, IID_IGeoTransformControl, m_GeoControl, bound);
    BindQi(object, IID_IMotionPath, m_MotionPath, bound);
    BindQi(object, IID_IUserEventControl, m_UserEventControl, bound);
    return bound;
}

// Retail: 0x06f42c60
void CThornMotionPathEntity::UnbindControls()
{
    ReleaseControls();
}

// UserEvent, MotionPath, Geo: the reverse of BindControls.
void CThornMotionPathEntity::ReleaseControls()
{
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_MotionPath);
    ReleaseControl(m_GeoControl);
}

// Retail: 0x06f427d0
void CThornMotionPathEntity::BindMotionPathFromDescObject()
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

// --- CThornPsysEntity -----------------------------------------------------------------------

CThornPsysEntity::CThornPsysEntity(const ThornEntitySnap* desc)
    : CThornEntity(desc), m_PsysControl(), m_PsysRuntimeSparam()
{
    m_Snap.PsysSparam = 0.0f;
    ApplyDesc(desc);
    InnerSetPos(&m_LoadPos);
    InnerSetOrient(&m_LoadOrient);
}

CThornPsysEntity::~CThornPsysEntity()
{
    ReleaseControls();
}

void CThornPsysEntity::ApplyTypeDesc(const ThornEntitySnap& snap)
{
    if (!IsReference(snap) && snap.Type == THORN_ENTITY_PSYS)
        m_Snap.PsysSparam = snap.PsysSparam;
}

bool CThornPsysEntity::BindControls(IDAComponent* object)
{
    bool bound = false;
    BindQi(object, IID_IGeoTransformControl, m_GeoControl, bound);
    BindQi(object, IID_IPSysControl, m_PsysControl, bound);
    BindQi(object, IID_IUserEventControl, m_UserEventControl, bound);
    return bound;
}

void CThornPsysEntity::UnbindControls()
{
    ReleaseControls();
}

// UserEvent, Psys, Geo: the reverse of BindControls.
void CThornPsysEntity::ReleaseControls()
{
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_PsysControl);
    ReleaseControl(m_GeoControl);
}

// The descriptor's m_Snap.PsysSparam is untouched; m_PsysRuntimeSparam is runtime state.
// The value is read once and passed on unchanged.
// Retail: 0x06f43560
void CThornPsysEntity::ApplyPsysSparam(const float* value)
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

void CThornPsysEntity::CapturePsysSparam()
{
    IPSysControl* control = m_PsysControl;
    if (control != nullptr)
        control->GetSparam(&m_PsysRuntimeSparam);
}

// --- CThornMarkerEntity ---------------------------------------------------------------------

CThornMarkerEntity::CThornMarkerEntity(const ThornEntitySnap* desc)
    : CThornEntity(desc)
{
    ApplyDesc(desc);
    InnerSetPos(&m_LoadPos);
    InnerSetOrient(&m_LoadOrient);
}

CThornMarkerEntity::~CThornMarkerEntity()
{
    ReleaseControls();
}

// A marker's descriptor has no tail of its own.
void CThornMarkerEntity::ApplyTypeDesc(const ThornEntitySnap& snap)
{
}

bool CThornMarkerEntity::BindControls(IDAComponent* object)
{
    bool bound = false;
    BindQi(object, IID_IGeoTransformControl, m_GeoControl, bound);
    BindQi(object, IID_IUserEventControl, m_UserEventControl, bound);
    return bound;
}

void CThornMarkerEntity::UnbindControls()
{
    ReleaseControls();
}

// UserEvent, Geo: the reverse of BindControls.
void CThornMarkerEntity::ReleaseControls()
{
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_GeoControl);
}
