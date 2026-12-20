// Declarations of the Thorn events: the base class CThornEvent with the timing, the end points and
// the scene axes every event has, the shared base of the property animations, one class per
// event type and the factory CreateThornEvent.
//
// An event is a plain C++ object, not a DACOM object. Each class owns the descriptor record of
// its type; GetDesc hands that record out, and the record's string fields point into strings the
// event owns. The descriptor side is in ThornEvent.cpp, the playback in ThornEventPlayback.cpp.
//
// Retail: Thorn.dll, the event class of Src\THORN\Thorn.cpp.

#pragma once

#include "ThornInternal.h"
#include "ThornEntity.h"
#include <string>

class ThornScene;

// A timed script event. The class is chosen by the type it is created with and never changes.
class CThornEvent
{
public:
    virtual ~CThornEvent() = default;
    CThornEvent(const CThornEvent&) = delete;
    CThornEvent& operator=(const CThornEvent&) = delete;

    // The event's descriptor record. IScriptEngine::GetEventByIndex / GetEventByID hand it out;
    // it stays valid for the event's lifetime.
    virtual ThornEventDesc* GetDesc() = 0;
    // Copies desc into the record. The record keeps the event's type; a desc of another type
    // carries no payload, and the payload is reset to its defaults.
    virtual void ApplyDesc(const ThornEventDesc* desc) = 0;
    // Returns true to join the scene's active list. One-shot events do their work here and
    // return false.
    virtual bool Start(ThornScene& scene, int timeMs) = 0;
    virtual void Stop(ThornScene& scene) {}
    // Applies the event's update, then tests the end time, also on the last tick. The base tests
    // only the end time.
    virtual bool StillRunning(int timeMs, ThornScene& scene);

    // The parent frame and the axis fields are the scene's and borrowed.
    void BindSceneAxes(ThornCsys* parentCsys, const unsigned int* upAxis, const unsigned int* frontAxis);
    int GetStartTimeMs() const { return m_StartTimeMs; }
    int GetUniqueID() const { return m_UniqueID; }
    int GetType() const { return m_Type; }
    int GetPrimaryIndex() const { return m_PrimaryIndex; }
    int GetSecondaryIndex() const { return m_SecondaryIndex; }
    int GetEndTimeMs() const { return m_EndTimeMs; }

protected:
    // Takes the next unique ID.
    explicit CThornEvent(int type);

    // Copies the eleven common words. The old curve is released and the new one retained.
    void ApplyCommonDesc(const ThornEventDesc* desc);
    // After the type's payload: copies the start time and the end points, and sets the end time
    // to StartMs + DurationMs.
    void FinalizeDesc();
    // At Start: the end time is -1 (unbounded) with THORN_FLAG_USE_SCRIPT_DURATION, else
    // StartMs + DurationMs.
    void ApplyEndTime();
    // Releases the curve of the record. The types that hold their curve to the end call it from
    // their destructor.
    void ReleaseCurve();
    // Writes the secondary's target-part hardpoint into xform, brought into the parent csys.
    // Returns false, with xform untouched, when there is no target part, the part is ROOT, or
    // the secondary has no compound control.
    bool ReadTargetHardpoint(const char* targetPart, int targetType, CThornEntity* secondary,
                             Transform* xform) const;

    // The original also keeps an owns-parent flag, a word after the end time and a user event
    // text; they stay zero or null.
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

// The property animations (LIGHT, CAMERA, SPATIAL, PSYS, AUDIO, FOG, REVERB and FLOOR): Start
// captures the values the animation starts from, and each tick interpolates towards the target
// along the curve.
class CThornPropertyAnimEvent : public CThornEvent
{
public:
    // Captures, then sets the end time; the event always joins the active list.
    bool Start(ThornScene& scene, int timeMs) final;

protected:
    using CThornEvent::CThornEvent;
    // Reads the start values from the primary entity.
    virtual void Capture(ThornScene& scene) = 0;
    // The progress at timeMs, in 80 bits: the curve at the elapsed ratio, wrapped by the curve
    // period when there is one. With noPeriodWrap (REVERB) the period is ignored and the ratio is
    // always rounded to float before the curve call or the store.
    void EvaluateProgressExtended(int timeMs, ThornExtendedProgress* result, bool noPeriodWrap);

    // SPATIAL and FLOOR: the progress of the last tick; Start resets it to 0.
    float m_WrapLast = 0.0f;
};

// USER_EVENT: hands its record to the primary's user-event control. Its curve is never released.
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

// SET_CAMERA: links the secondary camera to the primary monitor once. Its curve is never
// released.
class CThornSetCameraEvent final : public CThornEvent
{
public:
    CThornSetCameraEvent() : CThornEvent(THORN_TYPE_SET_CAMERA), m_Desc{} {}
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    // One-shot: false.
    bool StillRunning(int timeMs, ThornScene& scene) override;

private:
    ThornEventDesc m_Desc;
};

// START_SOUND: starts and stops the primary's sound. Its curve is never released.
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

// LIGHT_PROP_ANIM: a light's properties, or a scene's ambient colour.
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

// CAMERA_PROP_ANIM: fovh, aspect, near and far of a camera.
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
    // fovh, near, far, aspect: the order of the camera control's getters.
    float m_Capture[4];
};

// PATH_ANIM: moves the primary along the secondary motion path.
class CThornPathEvent final : public CThornEvent
{
public:
    CThornPathEvent();
    ~CThornPathEvent() override { ReleaseCurve(); }
    ThornEventDesc* GetDesc() override;
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

    // The payload of a PATH_ANIM descriptor that carries none: 0 to 1, no offset, up Y,
    // front -Z.
    static void SetPayloadDefaults(ThornPathEventDesc& desc);

private:
    // The path position at timeMs: curve * scale + StartPercent.
    float EvaluateControlBackedCurve(float scale, int timeMs);

    ThornPathEventDesc m_Desc;
};

// SPATIAL_PROP_ANIM: moves and turns the primary towards a target pose, and turns it about an
// axis. The record's pose is the live target, which a secondary entity replaces on each tick.
class CThornSpatialPropEvent final : public CThornPropertyAnimEvent
{
public:
    CThornSpatialPropEvent();
    ~CThornSpatialPropEvent() override;
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

    // The payload of a SPATIAL_PROP_ANIM descriptor that carries none: no mask, identity
    // orientation and rotation, no axis rotation, no target part.
    static void SetPayloadDefaults(ThornSpatialEventDesc& desc);

protected:
    void Capture(ThornScene& scene) override;

private:
    ThornSpatialEventDesc m_Desc;
    std::string m_TargetPart;
    // The primary's position and rotation, read at Start and on each tick.
    Vector m_CapturePos;
    // The original also keeps the primary's orientation matrix from Start and three flags; the
    // constructor sets them and nothing reads them.
    Quaternion m_CaptureQuat;
    // The axis rotation applied so far.
    float m_AxisRotApplied;
};

// ATTACH_ENTITY: keeps the primary at the secondary entity or its target part.
class CThornAttachEvent final : public CThornEvent
{
public:
    CThornAttachEvent();
    ~CThornAttachEvent() override { ReleaseCurve(); }
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

    // The payload of an ATTACH_ENTITY descriptor that carries none: no offset, ROOT, up Y,
    // front -Z.
    static void SetPayloadDefaults(ThornAttachEventDesc& desc);

private:
    ThornAttachEventDesc m_Desc;
    std::string m_TargetPart;
    // The primary pose relative to the secondary at Start.
    Transform m_AttachXform;
};

// CONNECT_HARDPOINTS: connects a hardpoint of the primary to one of the secondary. Its curve is
// never released.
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

// START_MOTION: plays an animation on the primary compound. Its curve is never released.
class CThornMotionEvent final : public CThornEvent
{
public:
    CThornMotionEvent() : CThornEvent(THORN_TYPE_START_MOTION), m_Desc{} {}
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    void Stop(ThornScene& scene) override;

    // The payload of a START_MOTION descriptor that carries none: no animation, time scale,
    // weight and trans scale 1, heading -1.
    static void SetPayloadDefaults(ThornMotionEventDesc& desc);

private:
    ThornMotionEventDesc m_Desc;
    std::string m_Animation;
    std::string m_LockedBone;
};

// START_IK: drives the primary's IK chain towards the secondary entity. The record's Key is the
// event's own address, which the IK control matches a stop or update with. Its curve is never
// released.
class CThornIKEvent final : public CThornEvent
{
public:
    CThornIKEvent();
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool Start(ThornScene& scene, int timeMs) override;
    void Stop(ThornScene& scene) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

    // The payload of a START_IK descriptor that carries none: count to root 0, up Y, front -Z,
    // damping and transition 1, no names, ROOT. Key is left alone.
    static void SetPayloadDefaults(ThornStartIkDesc& desc);

private:
    // Effector pose from the primary's end-effector hardpoint and the secondary's position.
    void BuildIkPose(CThornCompoundEntity* primary, CThornEntity** secondaryEntry, Vector* pos,
                     Matrix* orient);

    ThornStartIkDesc m_Desc;
    std::string m_EndEffector;
    std::string m_TargetPart;
    // Written by the primary hardpoint callback; kept between IK ticks.
    Transform m_EffectorXform;
    // The original also keeps an IK id and a point-at vector; the constructor zeroes them and
    // nothing reads them.
};

// START_SUB_SCENE: starts and stops the script of a sub-scene entity. Its curve is never
// released.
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

// START_PSYS: starts and stops a particle system. Its curve is never released.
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

// PSYS_PROP_ANIM: a particle system's sparam.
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

// AUDIO_PROP_ANIM: a sound's audio properties.
class CThornAudioPropEvent final : public CThornPropertyAnimEvent
{
public:
    CThornAudioPropEvent();
    ~CThornAudioPropEvent() override;
    ThornEventDesc* GetDesc() override { return &m_Desc; }
    void ApplyDesc(const ThornEventDesc* desc) override;
    bool StillRunning(int timeMs, ThornScene& scene) override;

    // The target of an AUDIO_PROP_ANIM descriptor that carries none: 360-degree cones, distances
    // 50 and 1000, the rest 0.
    static void SetPayloadDefaults(ThornAudioPropEventDesc& desc);

protected:
    void Capture(ThornScene& scene) override;

private:
    ThornAudioPropEventDesc m_Desc;
    ThornAudio8 m_Capture;
};

// FOG_PROP_ANIM: a scene's fog.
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
    // The original also keeps a fog-on word and the fog colour, start, end and density in a second
    // form; the constructor zeroes them and nothing reads them.
    ThornFog8 m_Capture;
};

// REVERB_PROP_ANIM: a scene's reverb.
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

// FLOOR_HEIGHT_ANIM: the floor height of a deformable.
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
    // This tick's share of the remaining height change.
    void WrapScale(const ThornExtendedProgress* progress, float* scaleOutput);

    ThornFloorEventDesc m_Desc;
    std::string m_TargetPart;
    float m_FloorCapture = 0.0f;
};

// SUBTITLE: shows a subtitle while it runs.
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
    // Shows or hides the subtitle on the primary's subtitle control.
    void DispatchSubtitleControl(ThornScene& scene, bool show);

    ThornSubtitleEventDesc m_Desc;
};

// The event class of type, with desc applied and its unique ID written into the record after the
// apply; null for a type that is no event type.
CThornEvent* CreateThornEvent(int type, const ThornEventDesc* desc);
