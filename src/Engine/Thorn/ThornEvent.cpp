// The Thorn events, descriptor side: the base class's common descriptor words, the factory, and
// for each event class its constructor, its ApplyDesc, the payload defaults and the destructors
// that release the curve. Playback (Start, Stop and StillRunning) is in ThornEventPlayback.cpp.
//
// The event classes are declared in ThornEvent.h. The csys and math helpers the event code shares
// with the entity and scene code are in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the event class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ThornSceneInternal.h"
#include "Decomp/BitCast.h"

#include <string>

// Constants local to this file.
namespace
{
    constexpr float DEFAULT_MOTION_HEADING = -1.0f;
} // namespace

// Helpers local to this file.
namespace
{
    unsigned int s_NextEventID = 0; // Module lifetime, wrapping counter.

    // The audio target defaults: inner and outer cone angles (degrees) and the minimum and
    // maximum distances.
    const int AUDIO_DEFAULT_CONE_ANGLE = 360;
    const float AUDIO_DEFAULT_DMIN = 50.0f;
    const float AUDIO_DEFAULT_DMAX = 1000.0f;

    // Copies source into the event-owned owner and returns the copy; a null source gives null and
    // leaves owner alone.
    const char* CopyText(std::string& owner, const char* source)
    {
        if (source == nullptr)
            return nullptr;
        owner = source;
        return owner.c_str();
    }

    Quaternion IdentityQuaternion()
    {
        Quaternion quaternion;
        quaternion.w = 1.0f;
        quaternion.x = 0.0f;
        quaternion.y = 0.0f;
        quaternion.z = 0.0f;
        return quaternion;
    }
} // namespace

CThornEvent::CThornEvent(int type)
    : m_ParentCsys(nullptr), m_SceneUpAxis(nullptr), m_SceneFrontAxis(nullptr), m_StartTimeMs(0),
      m_UniqueID((int)s_NextEventID++), m_Type(type), m_PrimaryIndex(THORN_NO_ENTITY),
      m_SecondaryIndex(THORN_NO_ENTITY), m_EndTimeMs(THORN_UNBOUNDED_END_MS)
{
}

CThornEvent* CreateThornEvent(int type, const ThornEventDesc* desc)
{
    CThornEvent* event = nullptr;
    switch (type)
    {
    case THORN_TYPE_USER_EVENT: event = new CThornUserEvent(); break;
    case THORN_TYPE_SET_CAMERA: event = new CThornSetCameraEvent(); break;
    case THORN_TYPE_START_SOUND: event = new CThornSoundEvent(); break;
    case THORN_TYPE_LIGHT_PROP_ANIM: event = new CThornLightPropEvent(); break;
    case THORN_TYPE_CAMERA_PROP_ANIM: event = new CThornCameraPropEvent(); break;
    case THORN_TYPE_PATH_ANIM: event = new CThornPathEvent(); break;
    case THORN_TYPE_SPATIAL_PROP_ANIM: event = new CThornSpatialPropEvent(); break;
    case THORN_TYPE_ATTACH_ENTITY: event = new CThornAttachEvent(); break;
    case THORN_TYPE_CONNECT_HARDPOINTS: event = new CThornConnectEvent(); break;
    case THORN_TYPE_START_MOTION: event = new CThornMotionEvent(); break;
    case THORN_TYPE_START_IK: event = new CThornIKEvent(); break;
    case THORN_TYPE_START_SUB_SCENE: event = new CThornSubSceneEvent(); break;
    case THORN_TYPE_START_PSYS: event = new CThornPsysEvent(); break;
    case THORN_TYPE_PSYS_PROP_ANIM: event = new CThornPsysPropEvent(); break;
    case THORN_TYPE_AUDIO_PROP_ANIM: event = new CThornAudioPropEvent(); break;
    case THORN_TYPE_FOG_PROP_ANIM: event = new CThornFogPropEvent(); break;
    case THORN_TYPE_REVERB_PROP_ANIM: event = new CThornReverbPropEvent(); break;
    case THORN_TYPE_FLOOR_HEIGHT_ANIM: event = new CThornFloorHeightEvent(); break;
    case THORN_TYPE_SUBTITLE: event = new CThornSubtitleEvent(); break;
    default: return nullptr;
    }
    event->ApplyDesc(desc);
    event->GetDesc()->UniqueID = event->GetUniqueID();
    return event;
}

// Snapshot the common words before the old curve's Release can change the input.
// Retail: 0x06f438c0
void CThornEvent::ApplyCommonDesc(const ThornEventDesc* desc)
{
    const ThornEventDesc incoming = *desc;
    ThornEventDesc& own = *GetDesc();
    own.Type = incoming.Type;
    own.StartMs = incoming.StartMs;
    own.Flags = incoming.Flags;
    own.EventFlags = incoming.EventFlags;
    own.Field_0x10 = incoming.Field_0x10;
    own.UniqueID = incoming.UniqueID;
    own.DurationMs = incoming.DurationMs;
    own.PrimaryIndex = incoming.PrimaryIndex;
    own.SecondaryIndex = incoming.SecondaryIndex;
    if (own.ParamCurve != nullptr)
        own.ParamCurve->Release();
    own.ParamCurve = incoming.ParamCurve;
    if (own.ParamCurve != nullptr)
        own.ParamCurve->AddRef();
    own.ParamCurvePeriod = incoming.ParamCurvePeriod;
}

void CThornEvent::FinalizeDesc()
{
    const ThornEventDesc& own = *GetDesc();
    m_StartTimeMs = own.StartMs;
    m_PrimaryIndex = own.PrimaryIndex;
    m_SecondaryIndex = own.SecondaryIndex;
    // THORN_FLAG_USE_SCRIPT_DURATION gives -1 only at Start (ApplyEndTime), which START_PSYS
    // alone does not call.
    m_EndTimeMs = (int)((unsigned int)m_StartTimeMs + (unsigned int)own.DurationMs);
}

void CThornEvent::ReleaseCurve()
{
    ThornEventDesc& own = *GetDesc();
    if (own.ParamCurve == nullptr)
        return;
    own.ParamCurve->Release();
    own.ParamCurve = nullptr;
}

// m_SceneUpAxis and m_SceneFrontAxis point at the scene's axis fields; the parent frame is borrowed.
void CThornEvent::BindSceneAxes(ThornCsys* parentCsys, const unsigned int* upAxis, const unsigned int* frontAxis)
{
    m_ParentCsys = parentCsys;
    m_SceneUpAxis = upAxis;
    m_SceneFrontAxis = frontAxis;
}

// Retail: 0x06f44bf0
void CThornUserEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_USER_EVENT;
    const ThornUserEventDesc* const in = static_cast<const ThornUserEventDesc*>(desc);
    m_Desc.ExternalPayloadWord = in->Type == THORN_TYPE_USER_EVENT ? in->ExternalPayloadWord : 0;
    FinalizeDesc();
}

// Retail: 0x06f44e60
void CThornSetCameraEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_SET_CAMERA;
    FinalizeDesc();
}

// Retail: 0x06f449b0
void CThornSoundEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_START_SOUND;
    // The input is reread after the common callbacks and the forced type.
    const ThornSoundEventDesc* const in = static_cast<const ThornSoundEventDesc*>(desc);
    m_Desc.SoundStartTime = in->Type == THORN_TYPE_START_SOUND ? in->SoundStartTime : 0;
    FinalizeDesc();
}

// Retail: 0x06f45660
void CThornLightPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_LIGHT_PROP_ANIM;
    const ThornLightEventDesc* const in = static_cast<const ThornLightEventDesc*>(desc);
    if (in->Type == THORN_TYPE_LIGHT_PROP_ANIM)
    {
        m_Desc.Mask = in->Mask;
        m_Desc.Target = in->Target;
    }
    else
    {
        // Only the mask is cleared; the previous target stays.
        m_Desc.Mask = 0;
    }
    FinalizeDesc();
}

// Retail: 0x06f46060
void CThornCameraPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_CAMERA_PROP_ANIM;
    const ThornCameraEventDesc* const in = static_cast<const ThornCameraEventDesc*>(desc);
    if (in->Type == THORN_TYPE_CAMERA_PROP_ANIM)
    {
        m_Desc.Mask = in->Mask;
        for (int index = 0; index < 4; ++index)
            m_Desc.Target[index] = in->Target[index];
    }
    else
    {
        // The four target words stay.
        m_Desc.Mask = 0;
    }
    FinalizeDesc();
}

// Retail: 0x06f46010
CThornCameraPropEvent::~CThornCameraPropEvent()
{
    ReleaseCurve();
}

CThornPathEvent::CThornPathEvent()
    : CThornEvent(THORN_TYPE_PATH_ANIM), m_Desc{}
{
    SetPayloadDefaults(m_Desc);
}

void CThornPathEvent::SetPayloadDefaults(ThornPathEventDesc& desc)
{
    desc.StartPercent = 0.0f;
    desc.StopPercent = 1.0f;
    desc.PercentDelta = 1.0f;
    desc.Offset = {0.0f, 0.0f, 0.0f};
    desc.LookAtUpAxis = THORN_AXIS_Y;
    desc.LookAtFrontAxis = THORN_AXIS_NEG_Z;
}

// Retail: 0x06f4a4b0
ThornEventDesc* CThornPathEvent::GetDesc()
{
    return &m_Desc;
}

// Retail: 0x06f450a0
void CThornPathEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_PATH_ANIM;
    const ThornPathEventDesc* const in = static_cast<const ThornPathEventDesc*>(desc);
    if (in->Type == THORN_TYPE_PATH_ANIM)
    {
        m_Desc.StartPercent = in->StartPercent;
        m_Desc.StopPercent = in->StopPercent;
        m_Desc.PercentDelta = in->PercentDelta;
        m_Desc.Offset = in->Offset;
        m_Desc.LookAtUpAxis = in->LookAtUpAxis;
        m_Desc.LookAtFrontAxis = in->LookAtFrontAxis;
    }
    else
        SetPayloadDefaults(m_Desc);
    FinalizeDesc();
}

CThornSpatialPropEvent::CThornSpatialPropEvent()
    : CThornPropertyAnimEvent(THORN_TYPE_SPATIAL_PROP_ANIM), m_Desc{},
      m_CapturePos{0.0f, 0.0f, 0.0f}, m_CaptureQuat(IdentityQuaternion()), m_AxisRotApplied(0.0f)
{
    SetPayloadDefaults(m_Desc);
}

void CThornSpatialPropEvent::SetPayloadDefaults(ThornSpatialEventDesc& desc)
{
    desc.Mask = 0;
    MatrixSetIdentity(desc.Orient);
    desc.Position = {0.0f, 0.0f, 0.0f};
    desc.Rotation = IdentityQuaternion();
    desc.AxisRotAngle = 0.0f;
    desc.AxisRotAxis = THORN_AXIS_Y;
    desc.TargetPart = nullptr;
    desc.TargetType = THORN_TARGET_ROOT;
}

// The axis rotation, mask, target part and target type are reset first; a descriptor of another
// type keeps the target pose. Without THORN_FLAG_QUAT_ORIENT the rotation is derived from the
// descriptor's orientation through the math engine.
// Retail: 0x06f465f0
void CThornSpatialPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc.AxisRotAngle = 0.0f;
    m_AxisRotApplied = 0.0f;
    m_Desc.AxisRotAxis = THORN_AXIS_Y;
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_SPATIAL_PROP_ANIM;
    m_Desc.Mask = 0;
    m_Desc.TargetPart = nullptr;
    m_Desc.TargetType = THORN_TARGET_ROOT;
    const ThornSpatialEventDesc* const in = static_cast<const ThornSpatialEventDesc*>(desc);
    if (in->Type != THORN_TYPE_SPATIAL_PROP_ANIM)
    {
        FinalizeDesc();
        return;
    }
    m_Desc.Mask = in->Mask;
    m_Desc.Orient = in->Orient;
    m_Desc.Position = in->Position;
    if ((m_Desc.Flags & THORN_FLAG_QUAT_ORIENT) != 0)
        m_Desc.Rotation = in->Rotation;
    else
        SpatialMatrixToQuaternion(AcquireThornMathEngine(), m_Desc.Rotation, &in->Orient);
    m_Desc.TargetPart = CopyText(m_TargetPart, in->TargetPart);
    // Read only after the string copy.
    m_Desc.TargetType = in->TargetType;
    m_Desc.AxisRotAngle = in->AxisRotAngle;
    m_Desc.AxisRotAxis = in->AxisRotAxis;
    FinalizeDesc();
}

// Retail: 0x06f46550
CThornSpatialPropEvent::~CThornSpatialPropEvent()
{
    ReleaseCurve();
}

CThornAttachEvent::CThornAttachEvent()
    : CThornEvent(THORN_TYPE_ATTACH_ENTITY), m_Desc{}
{
    SetPayloadDefaults(m_Desc);
    TransformSetIdentity(m_AttachXform);
}

void CThornAttachEvent::SetPayloadDefaults(ThornAttachEventDesc& desc)
{
    desc.Offset = {0.0f, 0.0f, 0.0f};
    desc.TargetType = THORN_TARGET_ROOT;
    desc.UpAxis = THORN_AXIS_Y;
    desc.FrontAxis = THORN_AXIS_NEG_Z;
    desc.TargetPart = nullptr;
}

// Retail: 0x06f477e0
void CThornAttachEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_ATTACH_ENTITY;
    const ThornAttachEventDesc* const in = static_cast<const ThornAttachEventDesc*>(desc);
    if (in->Type == THORN_TYPE_ATTACH_ENTITY)
    {
        m_Desc.Offset = in->Offset;
        m_Desc.TargetType = in->TargetType;
        m_Desc.UpAxis = in->UpAxis;
        m_Desc.FrontAxis = in->FrontAxis;
        m_Desc.TargetPart = CopyText(m_TargetPart, in->TargetPart);
    }
    else
        SetPayloadDefaults(m_Desc);
    FinalizeDesc();
}

// Common eleven words and the two hardpoint names.
// Retail: 0x06f48190
void CThornConnectEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_CONNECT_HARDPOINTS;
    const ThornConnectEventDesc* const in = static_cast<const ThornConnectEventDesc*>(desc);
    if (in->Type == THORN_TYPE_CONNECT_HARDPOINTS)
    {
        m_Desc.Hardpoint = CopyText(m_Hardpoint, in->Hardpoint);
        // The second name is read after the first copy.
        m_Desc.ParentHardpoint = CopyText(m_ParentHardpoint, in->ParentHardpoint);
    }
    else
    {
        m_Desc.Hardpoint = nullptr;
        m_Desc.ParentHardpoint = nullptr;
    }
    FinalizeDesc();
}

void CThornMotionEvent::SetPayloadDefaults(ThornMotionEventDesc& desc)
{
    desc.StartTime = 0.0f;
    desc.TransTime = 0.0f;
    desc.TimeScale = 1.0f;
    desc.Weight = 1.0f;
    desc.Animation = nullptr;
    desc.Field_0x40 = 0;
    desc.Heading = DEFAULT_MOTION_HEADING;
    desc.LockedBone = nullptr;
    desc.TransScale = 1.0f;
    desc.Field_0x50 = 0;
}

// Retail: 0x06f43af0
void CThornMotionEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_START_MOTION;
    const ThornMotionEventDesc* const in = static_cast<const ThornMotionEventDesc*>(desc);
    if (in->Type != THORN_TYPE_START_MOTION)
    {
        SetPayloadDefaults(m_Desc);
        FinalizeDesc();
        return;
    }
    // Every scalar is stored before either string copy.
    m_Desc.Heading = in->Heading;
    m_Desc.Field_0x40 = in->Field_0x40;
    m_Desc.StartTime = in->StartTime;
    m_Desc.TimeScale = in->TimeScale;
    m_Desc.Field_0x50 = in->Field_0x50;
    m_Desc.TransTime = in->TransTime;
    m_Desc.TransScale = in->TransScale;
    m_Desc.Weight = in->Weight;
    m_Desc.Animation = CopyText(m_Animation, in->Animation);
    m_Desc.LockedBone = CopyText(m_LockedBone, in->LockedBone);
    FinalizeDesc();
}

CThornIKEvent::CThornIKEvent()
    : CThornEvent(THORN_TYPE_START_IK), m_Desc{}
{
    m_Desc.Key = this;
    SetPayloadDefaults(m_Desc);
    TransformSetIdentity(m_EffectorXform);
}

void CThornIKEvent::SetPayloadDefaults(ThornStartIkDesc& desc)
{
    desc.CountToRoot = 0;
    desc.LookAtUpAxis = THORN_AXIS_Y;
    desc.LookAtFrontAxis = THORN_AXIS_NEG_Z;
    desc.Damping = 1.0f;
    desc.PointAt = 0;
    desc.MoveTo = 0;
    desc.TransitionDuration = 1.0f;
    desc.EndEffector = nullptr;
    desc.TargetPart = nullptr;
    desc.TargetType = THORN_TARGET_ROOT;
}

// The Key of desc is not read: the record's Key stays the event's own address.
// Retail: 0x06f43f40
void CThornIKEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_START_IK;
    const ThornStartIkDesc* const in = static_cast<const ThornStartIkDesc*>(desc);
    if (in->Type == THORN_TYPE_START_IK)
    {
        m_Desc.CountToRoot = in->CountToRoot;
        m_Desc.LookAtUpAxis = in->LookAtUpAxis;
        m_Desc.LookAtFrontAxis = in->LookAtFrontAxis;
        m_Desc.Damping = in->Damping;
        m_Desc.PointAt = in->PointAt;
        m_Desc.MoveTo = in->MoveTo;
        m_Desc.TransitionDuration = in->TransitionDuration;
        m_Desc.EndEffector = CopyText(m_EndEffector, in->EndEffector);
        m_Desc.TargetPart = CopyText(m_TargetPart, in->TargetPart);
        m_Desc.TargetType = in->TargetType;
    }
    else
        SetPayloadDefaults(m_Desc);
    FinalizeDesc();
}

// Retail: 0x06f484e0
void CThornSubSceneEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_START_SUB_SCENE;
    const ThornSubSceneEventDesc* const in = static_cast<const ThornSubSceneEventDesc*>(desc);
    m_Desc.StartTime = in->Type == THORN_TYPE_START_SUB_SCENE ? in->StartTime : 0.0f;
    FinalizeDesc();
}

void CThornPsysEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_START_PSYS;
    FinalizeDesc();
}

// Retail: 0x06f48920
void CThornPsysPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_PSYS_PROP_ANIM;
    const ThornPsysPropEventDesc* const in = static_cast<const ThornPsysPropEventDesc*>(desc);
    if (in->Type == THORN_TYPE_PSYS_PROP_ANIM)
    {
        m_Desc.Mask = in->Mask;
        // A raw word move.
        BitCopy(m_Desc.Sparam, in->Sparam);
    }
    else
    {
        m_Desc.Mask = 0;
        m_Desc.Sparam = 0.0f;
    }
    FinalizeDesc();
}

CThornAudioPropEvent::CThornAudioPropEvent()
    : CThornPropertyAnimEvent(THORN_TYPE_AUDIO_PROP_ANIM), m_Desc{}, m_Capture{}
{
    SetPayloadDefaults(m_Desc);
}

void CThornAudioPropEvent::SetPayloadDefaults(ThornAudioPropEventDesc& desc)
{
    desc.Mask = 0;
    desc.Target.Ain = AUDIO_DEFAULT_CONE_ANGLE;
    desc.Target.Aout = AUDIO_DEFAULT_CONE_ANGLE;
    desc.Target.Attenuation = 0.0f;
    desc.Target.Pan = 0.0f;
    desc.Target.Dmin = AUDIO_DEFAULT_DMIN;
    desc.Target.Dmax = AUDIO_DEFAULT_DMAX;
    desc.Target.Atout = 0.0f;
    desc.Target.Rmix = 0.0f;
}

// The target defaults are written before the common curve callbacks.
// Retail: 0x06f47280
void CThornAudioPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    SetPayloadDefaults(m_Desc);
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_AUDIO_PROP_ANIM;
    const ThornAudioPropEventDesc* const in = static_cast<const ThornAudioPropEventDesc*>(desc);
    if (in->Type == THORN_TYPE_AUDIO_PROP_ANIM)
    {
        m_Desc.Mask = in->Mask;
        m_Desc.Target = in->Target;
    }
    FinalizeDesc();
}

// Retail: 0x06f47230
CThornAudioPropEvent::~CThornAudioPropEvent()
{
    ReleaseCurve();
}

// Retail: 0x06f48cc0
void CThornFogPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_FOG_PROP_ANIM;
    const ThornFogEventDesc* const in = static_cast<const ThornFogEventDesc*>(desc);
    if (in->Type == THORN_TYPE_FOG_PROP_ANIM)
    {
        m_Desc.Mask = in->Mask;
        // The whole record, flag bytes and padding included.
        m_Desc.Target = in->Target;
    }
    else
        m_Desc.Mask = 0;
    FinalizeDesc();
}

// Retail: 0x06f49150
void CThornReverbPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_REVERB_PROP_ANIM;
    const ThornReverbEventDesc* const in = static_cast<const ThornReverbEventDesc*>(desc);
    if (in->Type == THORN_TYPE_REVERB_PROP_ANIM)
    {
        m_Desc.Mask = in->Mask;
        m_Desc.Target = in->Target;
    }
    else
        m_Desc.Mask = 0;
    FinalizeDesc();
}

// A descriptor of another type keeps the floor height.
// Retail: 0x06f49570
void CThornFloorHeightEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_FLOOR_HEIGHT_ANIM;
    const ThornFloorEventDesc* const in = static_cast<const ThornFloorEventDesc*>(desc);
    if (in->Type == THORN_TYPE_FLOOR_HEIGHT_ANIM)
    {
        m_Desc.FloorHeight = in->FloorHeight;
        m_Desc.TargetPart = CopyText(m_TargetPart, in->TargetPart);
        m_Desc.TargetType = in->TargetType;
    }
    else
    {
        m_Desc.TargetPart = nullptr;
        m_Desc.TargetType = THORN_TARGET_ROOT;
    }
    FinalizeDesc();
}

// A descriptor of another type keeps the subtitle id.
// Retail: 0x06f49d00
void CThornSubtitleEvent::ApplyDesc(const ThornEventDesc* desc)
{
    ApplyCommonDesc(desc);
    m_Desc.Type = THORN_TYPE_SUBTITLE;
    const ThornSubtitleEventDesc* const in = static_cast<const ThornSubtitleEventDesc*>(desc);
    if (in->Type == THORN_TYPE_SUBTITLE)
        m_Desc.Strid = in->Strid;
    FinalizeDesc();
}
