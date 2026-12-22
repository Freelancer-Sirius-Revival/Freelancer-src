// The camera of a Thorn script.
//
// Retail: freelancer.exe, Client\space\scriptcam.cpp.

#include "ScriptCamera.h"

#include "SpaceCamera.h"
#include "Space/Letterbox.h"

#include "DALib/DALib.h"
#include "Common/Exports.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Thorn/Thorn.h"
#include "X86Math/X86Math.h"

#include <string.h>

namespace
{
    const char SCRIPT_CAMERA_CLASS_NAME[] = "ScriptCamera";

    const char SCRIPT_ENGINE_FACTORY[] = "IScriptEngine";

    // The user property of the script entity that stands for the watched object.
    const char MAIN_OBJECT_PROPERTY[] = "main_object";

    const int NO_SCRIPT_ENTITY = -1;

    const double SECONDS_TO_MILLISECONDS = 1000.0;

    void SetIdentity(Matrix& orientation9, Vector* position3)
    {
        MatrixSetIdentity(orientation9);
        position3->x = 0.0f; position3->y = 0.0f; position3->z = 0.0f;
    }
} // namespace

// Frees the script and forgets its name and the watched object.
void CScriptCamera::TearDownScript()
{
    if (m_Script == nullptr)
        return;

    IScriptEngine* const script = m_Script;

    if (m_CameraEntity != NO_SCRIPT_ENTITY)
    {
        script->DetachEntity(m_CameraEntity);
        m_CameraEntity = NO_SCRIPT_ENTITY;
    }
    if (m_ObjectEntity != NO_SCRIPT_ENTITY)
    {
        m_Script->DetachEntity(m_ObjectEntity);
        m_ObjectEntity = NO_SCRIPT_ENTITY;
    }

    m_Script->Release();

    m_Script = nullptr;
    m_Name[0] = '\0';

    if (m_ObjectTransform.GetWatched().Target() != nullptr)
        m_ObjectTransform.GetWatched().Set(nullptr);
}

// Retail: 0x0051e830
Genresult DACOM_API CScriptCamSink::QueryInterface(const char* iid, void** out)
{
    if (strcmp(iid, IID_IGeoTransformControl) == 0)
    {
        AddRef();
        *out = static_cast<IGeoTransformControl*>(this);
        return GR_OK;
    }

    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// Retail: 0x0051e8e0
unsigned long DACOM_API CScriptCamSink::AddRef()
{
    ++m_RefCount;
    return (unsigned long)m_RefCount;
}

// Retail: 0x0041a800
unsigned long DACOM_API CScriptCamSink::Release()
{
    // The sinks are members of the camera.
    if (m_RefCount != 0)
        --m_RefCount;
    return (unsigned long)m_RefCount;
}

// Retail: 0x0051e080
Genresult DACOM_API CScriptCamTransform::SetPosition(const Vector* position3)
{
    m_Position = *position3;
    return GR_OK;
}

// Retail: 0x0051e0a0
Genresult DACOM_API CScriptCamTransform::SetOrientation(const Matrix* orientation9)
{
    m_Orientation = *orientation9;
    return GR_OK;
}

// Retail: 0x0051e0c0
Genresult DACOM_API CScriptCamTransform::GetPosition(Vector* outPosition3)
{
    *outPosition3 = m_Position;
    return GR_OK;
}

// Retail: 0x0051e0e0
Genresult DACOM_API CScriptCamTransform::GetOrientation(Matrix* outOrientation9)
{
    *outOrientation9 = m_Orientation;
    return GR_OK;
}

CScriptCamObjectTransform::CScriptCamObjectTransform()
{
    SetIdentity(m_ReferenceFrame.rotation, &m_ReferenceFrame.translation);
    SetIdentity(m_ObjectOrientation, &m_ObjectPosition);
}

Genresult DACOM_API CScriptCamObjectTransform::SetPosition(const Vector* /*Position3*/)
{
    // A script cannot move the watched object.
    return GR_OK;
}

// Retail: 0x00451370
Genresult DACOM_API CScriptCamObjectTransform::SetOrientation(const Matrix* /*Orientation9*/)
{
    return GR_OK;
}

// Report the last known position in script coordinates even after the watched object disappears.
// Retail: 0x0051e250
Genresult DACOM_API CScriptCamObjectTransform::GetPosition(Vector* outPosition3)
{
    IObjRW* const object = WatchedObject(m_Watched);
    if (object != nullptr)
    {
        const Vector& world = object->GetPosition();
        m_ObjectPosition = world;
    }

    // Without an object, the last known position.
    *outPosition3 = InverseTransformPoint(m_ReferenceFrame, m_ObjectPosition);
    return GR_OK;
}

// Express the last known object rotation relative to the script's starting orientation.
// Retail: 0x0051e2e0
Genresult DACOM_API CScriptCamObjectTransform::GetOrientation(Matrix* outOrientation9)
{
    IObjRW* const object = WatchedObject(m_Watched);
    if (object != nullptr)
    {
        const Transform& world = object->GetTransform();
        m_ObjectOrientation = world.rotation;
    }

    *outOrientation9 = MultiplyMatrices(Transpose(m_ReferenceFrame.rotation), m_ObjectOrientation);
    return GR_OK;
}

// Retail: 0x0051e100
CScriptCamera::CScriptCamera()
    : m_Script(nullptr)
    , m_CameraEntity(NO_SCRIPT_ENTITY)
    , m_ObjectEntity(NO_SCRIPT_ENTITY)
{
    m_Name[0] = '\0';
    SetIdentity(m_StartTransform.rotation, &m_StartTransform.translation);
}

// Retail: 0x0051dfc0
CScriptCamera::~CScriptCamera()
{
    // Deactivate releases the script.
}

// Replace the script and target while retaining the starting transform if none is supplied.
// Retail: 0x0051e3b0
void CScriptCamera::Setup(const char* scriptName, IObjRW* object, const Transform* transform)
{
    TearDownScript();

    CWatchable const* const target = object;

    if (target != m_ObjectTransform.GetWatched().Target())
        m_ObjectTransform.GetWatched().Set(target);

    if (scriptName == nullptr)
    {
        m_Name[0] = '\0';
    }
    else
    {
        size_t length = strlen(scriptName);
        if (length > (size_t)SCRIPT_CAMERA_NAME_MAX)
            length = (size_t)SCRIPT_CAMERA_NAME_MAX;

        memcpy(m_Name, scriptName, length);
        m_Name[length] = '\0';
    }

    if (transform != nullptr)
    {
        m_StartTransform.rotation = transform->rotation;
        m_StartTransform.translation = transform->translation;
    }
}

const char* ScriptCameraName()
{
    return SCRIPT_CAMERA_CLASS_NAME;
}

// Retail: 0x0051e810
bool CScriptCamera::IsFinished()
{
    if (m_Script == nullptr)
        return true;

    // The camera controller takes the view back when a cutscene ends.
    return m_Script->GetPlayState() == THORN_PLAYBACK_DONE;
}

// Bind the view and watched object before starting playback and requesting cinematic mode.
// Retail: 0x0051e4c0
bool CScriptCamera::Activate(int const* viewRect4)
{
    ICOManager* const manager = DALib::g_Dacom;

    AggregatedComponentDesc desc;
    desc.Size = sizeof(desc);
    desc.InterfaceName = SCRIPT_ENGINE_FACTORY;
    desc.Outer = nullptr;
    desc.InnerOut = nullptr;
    desc.Value = 0;

    // Null without the script engine component; the camera then does not start.
    void* instance = nullptr;
    manager->CreateInstance(&desc, &instance);
    if (instance == nullptr)
        return false;

    IDAComponent* const component = static_cast<IDAComponent*>(instance);
    component->QueryInterface(IID_IScriptEngine, reinterpret_cast<void**>(&m_Script));

    component->Release();
    if (m_Script == nullptr)
        return false;

    // The script places its objects relative to the starting transform.
    m_ObjectTransform.SetReferenceOrientation(m_StartTransform.rotation);
    m_ObjectTransform.SetReferencePosition(m_StartTransform.translation);

    // Relative to DATA.
    const char* const fullPath = GetFullFilename(m_Name);

    const Genresult loadResult = m_Script->LoadFromPath(fullPath);
    if (loadResult != GR_OK)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ScriptCamera load failed: %s\n",
              __FILE__, __LINE__, fullPath);
        // Deactivate or the next Setup releases the engine.
        return false;
    }

    const unsigned long entityCount = m_Script->GetEntityCount();

    for (int index = 0; index < (int)entityCount; ++index)
    {
        // The script moves the camera as its monitor entity.
        const ThornEntitySnap* const entity = m_Script->GetEntityDescInOrder(index);

        if (entity->Type == THORN_ENTITY_MONITOR)
        {
            m_Script->AttachEntity(index, &m_CameraTransform);
            m_CameraEntity = index;
        }

        // Any entity, also the monitor. The last one with the property counts.
        const char* const mainObject = ThornGetUserString(m_Script, index, MAIN_OBJECT_PROPERTY);
        if (mainObject != nullptr)
        {
            m_Script->AttachEntity(index, &m_ObjectTransform);
            m_ObjectEntity = index;
        }
    }

    m_Script->StartPlayback(0);

    const bool baseResult = CGameCamera::Activate(viewRect4);

    SetLetterboxTarget(LETTERBOX_AMOUNT_FULL, LETTERBOX_SLIDE_SPEED);

    // The ship becomes invincible and the server is told.
    NotifyCinematicView(true);

    return baseResult;
}

// Retail: 0x0051e660
void CScriptCamera::Deactivate()
{
    TearDownScript();

    NotifyCinematicView(false);

    SetLetterboxTarget(LETTERBOX_AMOUNT_NONE, LETTERBOX_SLIDE_SPEED);
}

// Advance Thorn in whole milliseconds and transform its local camera pose into world space.
// Retail: 0x0051e740
void CScriptCamera::Update(float deltaSeconds)
{
    // Without a script the camera stays where it is.
    if (m_Script == nullptr)
        return;

    const int deltaMs = (int)((double)deltaSeconds * SECONDS_TO_MILLISECONDS);
    m_Script->TickPlayback(deltaMs);

    Vector localPosition;
    Matrix localOrientation;
    m_CameraTransform.GetPosition(&localPosition);
    m_CameraTransform.GetOrientation(&localOrientation);

    // The script works relative to the starting transform.
    Transform local;
    local.rotation = localOrientation;
    local.translation = localPosition;
    Transform const world = MultiplyTransforms(m_StartTransform, local);

    CSpaceCamera* const base = this;
    base->WorldXform.rotation = world.rotation;
    base->WorldXform.translation = world.translation;
    base->MarkViewDirty();
}

// Retail: 0x0051e070
char const* CScriptCamera::GetName()
{
    return ScriptCameraName();
}
