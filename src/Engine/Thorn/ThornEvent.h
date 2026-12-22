// The events of a Thorn script: the base class CThornEvent, the base of the property animations,
// one class per event type and CreateThornEvent. Each class owns the descriptor of its type, whose
// string fields point into strings of the event. ThornEvent.cpp has the descriptors,
// ThornEventPlayback.cpp the playback.
//
// Retail: Thorn.dll, the event class of Src\THORN\Thorn.cpp.

#pragma once

#include "ThornInternal.h"
#include "ThornEntity.h"
#include <string>

class ThornScene;

// The class is chosen by the type at creation and never changes.
class CThornEvent
{
public:
    virtual ~CThornEvent() = default;
    CThornEvent(const CThornEvent&) = delete;
    CThornEvent& operator=(const CThornEvent&) = delete;

    // Valid for the lifetime of the event.
    virtual ThornEventDesc* GetDesc() = 0;
    // The type of the event does not change. A desc of another type sets the type's own fields to
    // their defaults.
    virtual void ApplyDesc(const ThornEventDesc* desc) = 0;
    // True when the event joins the scene's active list. An event without a duration does its work
    // here and returns false.
    virtual bool Start(ThornScene& scene, int timeMs) = 0;
    virtual void Stop(ThornScene& scene) {}
    // Updates the target, then tests the end time, so the last tick is applied too.
    virtual bool StillRunning(int timeMs, ThornScene& scene);

    // The pointers belong to the scene.
    void BindSceneAxes(ThornCsys* parentCsys, const unsigned int* upAxis, const unsigned int* frontAxis);
    int GetStartTimeMs() const { return m_StartTimeMs; }
    int GetUniqueID() const { return m_UniqueID; }
    int GetType() const { return m_Type; }
    int GetPrimaryIndex() const { return m_PrimaryIndex; }
    int GetSecondaryIndex() const { return m_SecondaryIndex; }
    int GetEndTimeMs() const { return m_EndTimeMs; }

protected:
    explicit CThornEvent(int type);

    // The old curve is released, the new one gets a reference.
    void ApplyCommonDesc(const ThornEventDesc* desc);
    // Copies the start time and the entities from the descriptor and calculates the end time.
    void FinalizeDesc();
    // The end time at the start: -1 (none) with THORN_FLAG_USE_SCRIPT_DURATION, otherwise the
    // start time plus the duration.
    void ApplyEndTime();
    // Called by the destructors of most event types. The other types keep their reference to the
    // curve, which is then never freed.
    void ReleaseCurve();
    // Reads a hardpoint of the secondary entity, relative to the scene. False, with xform
    // unchanged, for the root or without a compound control.
    bool ReadTargetHardpoint(const char* targetPart, int targetType, CThornEntity* secondary,
                             Transform* xform) const;

    ThornCsys* m_ParentCsys;
    const unsigned int* m_SceneUpAxis;
    const unsigned int* m_SceneFrontAxis;
    int m_StartTimeMs;
    const int m_UniqueID;
    const int m_Type;
    int m_PrimaryIndex;
    int m_SecondaryIndex;
    int m_EndTimeMs;
};

// The start values are read from the entity at Start. Each tick interpolates from them to the
// target along the curve.
class CThornPropertyAnimEvent : public CThornEvent
{
public:
    bool Start(ThornScene& scene, int timeMs) final;

protected:
    using CThornEvent::CThornEvent;
    // Reads the start values from the primary entity.
    virtual void Capture(ThornScene& scene) = 0;
    // The value of the curve at timeMs, or the share of the duration without a curve. With
    // noPeriodWrap the curve's period is not used.
    float EvaluateProgress(int timeMs, bool noPeriodWrap);

    // The progress of the last tick, for the events that add up their changes.
    float m_WrapLast = 0.0f;
};

class CThornUserEvent final : public CThornEvent
{
public:
    CThornUserEvent() : CThornEvent(THORN_TYPE_USER_EVENT), m_Desc{} {}
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    void Stop(ThornScene& scene) override;

private:
    ThornUserEventDesc m_Desc;
};

// Links the secondary camera to the primary monitor.
class CThornSetCameraEvent final : public CThornEvent
{
public:
    CThornSetCameraEvent() : CThornEvent(THORN_TYPE_SET_CAMERA), m_Desc{} {}
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

private:
    ThornEventDesc m_Desc;
};

class CThornSoundEvent final : public CThornEvent
{
public:
    CThornSoundEvent() : CThornEvent(THORN_TYPE_START_SOUND), m_Desc{} {}
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    void Stop(ThornScene& scene) override;

private:
    ThornSoundEventDesc m_Desc;
};

// The properties of a light, or the ambient colour of a scene.
class CThornLightPropEvent final : public CThornPropertyAnimEvent
{
public:
    CThornLightPropEvent() : CThornPropertyAnimEvent(THORN_TYPE_LIGHT_PROP_ANIM), m_Desc{}, m_Capture{} {}
    ~CThornLightPropEvent() override { ReleaseCurve(); }
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

protected:
    void Capture(ThornScene& scene) override;

private:
    ThornLightEventDesc m_Desc;
    ThornLightProps m_Capture;
};

class CThornCameraPropEvent final : public CThornPropertyAnimEvent
{
public:
    CThornCameraPropEvent() : CThornPropertyAnimEvent(THORN_TYPE_CAMERA_PROP_ANIM), m_Desc{}, m_Capture{} {}
    ~CThornCameraPropEvent() override;
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

protected:
    void Capture(ThornScene& scene) override;

private:
    ThornCameraEventDesc m_Desc;
    ThornCameraProps m_Capture;
};

// Moves the primary entity along the secondary, a motion path.
class CThornPathEvent final : public CThornEvent
{
public:
    CThornPathEvent();
    ~CThornPathEvent() override { ReleaseCurve(); }
    ThornEventDesc* GetDesc() override;
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

    // From start to end of the path, without an offset, up Y, front -Z.
    static void SetPayloadDefaults(ThornPathEventDesc& desc);

private:
    // The position on the path at timeMs.
    float EvaluateControlBackedCurve(float scale, int timeMs);

    ThornPathEventDesc m_Desc;
};

// Moves and turns the primary to a target pose, or turns it about an axis. A secondary entity
// replaces the target pose on every tick.
class CThornSpatialPropEvent final : public CThornPropertyAnimEvent
{
public:
    CThornSpatialPropEvent();
    ~CThornSpatialPropEvent() override;
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

    // Nothing to animate: no mask, identity orientation, no target part.
    static void SetPayloadDefaults(ThornSpatialEventDesc& desc);

protected:
    void Capture(ThornScene& scene) override;

private:
    ThornSpatialEventDesc m_Desc;
    std::string m_TargetPart;
    // The current pose of the primary, read at Start and on each tick.
    Vector m_CapturePos;
    Quaternion m_CaptureQuat;
    float m_AxisRotApplied;
};

// Keeps the primary at the secondary entity or at a part of it.
class CThornAttachEvent final : public CThornEvent
{
public:
    CThornAttachEvent();
    ~CThornAttachEvent() override { ReleaseCurve(); }
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

    // No offset, the root of the secondary, up Y, front -Z.
    static void SetPayloadDefaults(ThornAttachEventDesc& desc);

private:
    ThornAttachEventDesc m_Desc;
    std::string m_TargetPart;
    // The pose relative to the secondary at Start.
    Transform m_AttachXform;
};

// Connects a hardpoint of the primary to one of the secondary.
class CThornConnectEvent final : public CThornEvent
{
public:
    CThornConnectEvent() : CThornEvent(THORN_TYPE_CONNECT_HARDPOINTS), m_Desc{} {}
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    void Stop(ThornScene& scene) override;

private:
    ThornConnectEventDesc m_Desc;
    std::string m_Hardpoint;
    std::string m_ParentHardpoint;
};

// Plays an animation of the primary.
class CThornMotionEvent final : public CThornEvent
{
public:
    CThornMotionEvent() : CThornEvent(THORN_TYPE_START_MOTION), m_Desc{} {}
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    void Stop(ThornScene& scene) override;

    // No animation; time scale, weight and translation scale 1; heading -1.
    static void SetPayloadDefaults(ThornMotionEventDesc& desc);

private:
    ThornMotionEventDesc m_Desc;
    std::string m_Animation;
    std::string m_LockedBone;
};

// Aims an IK chain of the primary at the secondary entity. The Key of the descriptor is the
// address of the event.
class CThornIKEvent final : public CThornEvent
{
public:
    CThornIKEvent();
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    void Stop(ThornScene& scene) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

    // No names, up Y, front -Z, damping and transition 1. Key is not changed.
    static void SetPayloadDefaults(ThornStartIkDesc& desc);

private:
    // The pose of the end effector and the position of the secondary.
    void BuildIkPose(CThornCompoundEntity* primary, CThornEntity** secondaryEntry, Vector* pos,
                     Matrix* orient);

    ThornStartIkDesc m_Desc;
    std::string m_EndEffector;
    std::string m_TargetPart;
    // Kept between the ticks.
    Transform m_EffectorXform;
};

class CThornSubSceneEvent final : public CThornEvent
{
public:
    CThornSubSceneEvent() : CThornEvent(THORN_TYPE_START_SUB_SCENE), m_Desc{} {}
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    void Stop(ThornScene& scene) override;

private:
    ThornSubSceneEventDesc m_Desc;
};

class CThornPsysEvent final : public CThornEvent
{
public:
    CThornPsysEvent() : CThornEvent(THORN_TYPE_START_PSYS), m_Desc{} {}
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    void Stop(ThornScene& scene) override;

private:
    ThornEventDesc m_Desc;
};

class CThornPsysPropEvent final : public CThornPropertyAnimEvent
{
public:
    CThornPsysPropEvent() : CThornPropertyAnimEvent(THORN_TYPE_PSYS_PROP_ANIM), m_Desc{} {}
    ~CThornPsysPropEvent() override { ReleaseCurve(); }
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

protected:
    void Capture(ThornScene& scene) override;

private:
    ThornPsysPropEventDesc m_Desc;
    float m_SparamCapture = 0.0f;
};

class CThornAudioPropEvent final : public CThornPropertyAnimEvent
{
public:
    CThornAudioPropEvent();
    ~CThornAudioPropEvent() override;
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

    // Cone angles of 360 degrees, distances 50 and 1000, the rest 0.
    static void SetPayloadDefaults(ThornAudioPropEventDesc& desc);

protected:
    void Capture(ThornScene& scene) override;

private:
    ThornAudioPropEventDesc m_Desc;
    ThornAudio8 m_Capture;
};

class CThornFogPropEvent final : public CThornPropertyAnimEvent
{
public:
    CThornFogPropEvent() : CThornPropertyAnimEvent(THORN_TYPE_FOG_PROP_ANIM), m_Desc{}, m_Capture{} {}
    ~CThornFogPropEvent() override { ReleaseCurve(); }
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

protected:
    void Capture(ThornScene& scene) override;

private:
    ThornFogEventDesc m_Desc;
    ThornFog8 m_Capture;
};

class CThornReverbPropEvent final : public CThornPropertyAnimEvent
{
public:
    CThornReverbPropEvent() : CThornPropertyAnimEvent(THORN_TYPE_REVERB_PROP_ANIM), m_Desc{}, m_Capture{} {}
    ~CThornReverbPropEvent() override { ReleaseCurve(); }
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

protected:
    void Capture(ThornScene& scene) override;

private:
    ThornReverbEventDesc m_Desc;
    ThornReverb4 m_Capture;
};

class CThornFloorHeightEvent final : public CThornPropertyAnimEvent
{
public:
    CThornFloorHeightEvent() : CThornPropertyAnimEvent(THORN_TYPE_FLOOR_HEIGHT_ANIM), m_Desc{} {}
    ~CThornFloorHeightEvent() override { ReleaseCurve(); }
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

protected:
    void Capture(ThornScene& scene) override;

private:
    ThornFloorEventDesc m_Desc;
    std::string m_TargetPart;
    float m_FloorCapture = 0.0f;
};

class CThornSubtitleEvent final : public CThornEvent
{
public:
    CThornSubtitleEvent() : CThornEvent(THORN_TYPE_SUBTITLE), m_Desc{} {}
    ~CThornSubtitleEvent() override { ReleaseCurve(); }
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    void Stop(ThornScene& scene) override;

private:
    void DispatchSubtitleControl(ThornScene& scene, bool show);

    ThornSubtitleEventDesc m_Desc;
};

// Desc is applied and receives the ID of the event. Null for an unknown type.
CThornEvent* CreateThornEvent(int type, const ThornEventDesc* desc);
