// The descriptor side of the Thorn events: the common part, the factory, and ApplyDesc and the
// defaults of each event class. ThornEventPlayback.cpp has the playback.
//
// Retail: Thorn.dll, the event class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ThornSceneInternal.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"

#include <string>

// Constants local to this file.
namespace
{
    constexpr float DEFAULT_MOTION_HEADING = -1.0f;
} // namespace

// Helpers local to this file.
namespace
{
    unsigned int s_NextEventID = 0;

    // The defaults of an audio target: cone angles in degrees and the two distances.
    const int AUDIO_DEFAULT_CONE_ANGLE = 360;
    const float AUDIO_DEFAULT_DMIN = 50.0f;
    const float AUDIO_DEFAULT_DMAX = 1000.0f;

    // Owner keeps its text when source is null.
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
    CThornEvent* event;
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

void CThornEvent::FinalizeDesc()
{
    const ThornEventDesc& own = *GetDesc();
    m_StartTimeMs = own.StartMs;
    m_PrimaryIndex = own.PrimaryIndex;
    m_SecondaryIndex = own.SecondaryIndex;
    // Start sets the end time again (ApplyEndTime), except for START_PSYS.
    m_EndTimeMs = (int)((unsigned int)m_StartTimeMs + (unsigned int)own.DurationMs);
    if (own.ParamCurve != nullptr)
        own.ParamCurve->AddRef();
    m_Curve.Reset(own.ParamCurve);
}

void CThornEvent::BindSceneAxes(ThornCsys* parentCsys, const unsigned int* upAxis, const unsigned int* frontAxis)
{
    m_ParentCsys = parentCsys;
    m_SceneUpAxis = upAxis;
    m_SceneFrontAxis = frontAxis;
}

// Retail: 0x06f44bf0
void CThornUserEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornUserEventDesc*>(desc);
    FinalizeDesc();
}

// Retail: 0x06f44e60
void CThornSetCameraEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *desc;
    FinalizeDesc();
}

// Retail: 0x06f449b0
void CThornSoundEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornSoundEventDesc*>(desc);
    FinalizeDesc();
}

// Retail: 0x06f45660
void CThornLightPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornLightEventDesc*>(desc);
    FinalizeDesc();
}

// Retail: 0x06f46060
void CThornCameraPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornCameraEventDesc*>(desc);
    FinalizeDesc();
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
    m_Desc = *static_cast<const ThornPathEventDesc*>(desc);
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

// Without THORN_FLAG_QUAT_ORIENT the rotation comes from the descriptor's orientation.
// Retail: 0x06f465f0
void CThornSpatialPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornSpatialEventDesc*>(desc);
    if ((m_Desc.Flags & THORN_FLAG_QUAT_ORIENT) == 0)
        m_Desc.Rotation = MatrixToQuaternion(m_Desc.Orient);
    m_Desc.TargetPart = CopyText(m_TargetPart, m_Desc.TargetPart);
    m_AxisRotApplied = 0.0f;
    FinalizeDesc();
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
    m_Desc = *static_cast<const ThornAttachEventDesc*>(desc);
    m_Desc.TargetPart = CopyText(m_TargetPart, m_Desc.TargetPart);
    FinalizeDesc();
}

// Retail: 0x06f48190
void CThornConnectEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornConnectEventDesc*>(desc);
    m_Desc.Hardpoint = CopyText(m_Hardpoint, m_Desc.Hardpoint);
    m_Desc.ParentHardpoint = CopyText(m_ParentHardpoint, m_Desc.ParentHardpoint);
    FinalizeDesc();
}

void CThornMotionEvent::SetPayloadDefaults(ThornMotionEventDesc& desc)
{
    desc.StartTime = 0.0f;
    desc.TransTime = 0.0f;
    desc.TimeScale = 1.0f;
    desc.Weight = 1.0f;
    desc.Animation = nullptr;
    desc.UnusedMotionByte = 0;
    desc.Heading = DEFAULT_MOTION_HEADING;
    desc.LockedBone = nullptr;
    desc.TransScale = 1.0f;
    desc.UnusedMotionInt = 0;
}

// Retail: 0x06f43af0
void CThornMotionEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornMotionEventDesc*>(desc);
    m_Desc.Animation = CopyText(m_Animation, m_Desc.Animation);
    m_Desc.LockedBone = CopyText(m_LockedBone, m_Desc.LockedBone);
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
    desc.PointAt = false;
    desc.MoveTo = false;
    desc.TransitionDuration = 1.0f;
    desc.EndEffector = nullptr;
    desc.TargetPart = nullptr;
    desc.TargetType = THORN_TARGET_ROOT;
}

// The Key of desc is ignored; the Key of the event stays its own address.
// Retail: 0x06f43f40
void CThornIKEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornStartIkDesc*>(desc);
    m_Desc.Key = this;
    m_Desc.EndEffector = CopyText(m_EndEffector, m_Desc.EndEffector);
    m_Desc.TargetPart = CopyText(m_TargetPart, m_Desc.TargetPart);
    FinalizeDesc();
}

// Retail: 0x06f484e0
void CThornSubSceneEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornSubSceneEventDesc*>(desc);
    FinalizeDesc();
}

void CThornPsysEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *desc;
    FinalizeDesc();
}

// Retail: 0x06f48920
void CThornPsysPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornPsysPropEventDesc*>(desc);
    FinalizeDesc();
}

CThornAudioPropEvent::CThornAudioPropEvent()
    : CThornPropertyAnimEvent(THORN_TYPE_AUDIO_PROP_ANIM), m_Desc{}, m_Capture{}
{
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

// Retail: 0x06f47280
void CThornAudioPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornAudioPropEventDesc*>(desc);
    FinalizeDesc();
}

// Retail: 0x06f48cc0
void CThornFogPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornFogEventDesc*>(desc);
    FinalizeDesc();
}

// Retail: 0x06f49150
void CThornReverbPropEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornReverbEventDesc*>(desc);
    FinalizeDesc();
}

// Retail: 0x06f49570
void CThornFloorHeightEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornFloorEventDesc*>(desc);
    m_Desc.TargetPart = CopyText(m_TargetPart, m_Desc.TargetPart);
    FinalizeDesc();
}

// Retail: 0x06f49d00
void CThornSubtitleEvent::ApplyDesc(const ThornEventDesc* desc)
{
    m_Desc = *static_cast<const ThornSubtitleEventDesc*>(desc);
    FinalizeDesc();
}
