// Declarations of the Thorn entities: the base class CThornEntity with what every entity kind
// shares, one class per entity kind, the factory CreateThornEntity, the csys and user property
// types and the monitor-link list of the cameras.
//
// An entity is a plain C++ object, not a DACOM object. Its class is chosen by the type it is
// created with; the type in its descriptor (GetType) can change later with UpdateEntity. The
// implementation is in ThornEntity.cpp.
//
// Retail: Thorn.dll, the entity class of Src\THORN\Thorn.cpp.

#pragma once

#include "ThornInternal.h"
#include "Thorn/Controls.h"
#include <map>
#include <memory>
#include <optional>
#include <string>

// A csys: the 3x3 orientation, then the position; a Transform.
struct ThornCsys : Transform
{
};

struct ThornUserPropLess
{
    bool operator()(const std::string& left, const std::string& right) const;
};

typedef std::map<std::string, std::string, ThornUserPropLess> ThornUserProps;

class CThornCameraEntity;

// Circular list of linked camera and monitor entities. Walkers read Next only after each
// callback returns.
struct ThornMonitorLinkNode
{
    ThornMonitorLinkNode* Next;
    ThornMonitorLinkNode* Previous;
    CThornCameraEntity* Entity;
};

class ThornMonitorLinks
{
private:
    ThornMonitorLinkNode m_InactiveSentinel;
    std::unique_ptr<ThornMonitorLinkNode> m_OwnedSentinel;

public:
    ThornMonitorLinks();
    ~ThornMonitorLinks();
    void Initialize();
    void Reset();
    void Erase(ThornMonitorLinkNode* node);
    void Clear();
    ThornMonitorLinks(const ThornMonitorLinks&) = delete;
    ThornMonitorLinks& operator=(const ThornMonitorLinks&) = delete;

    ThornMonitorLinkNode* Sentinel;
    // The original also stored the number of links. Traversal stops at Sentinel.
};

// A scene entity: name, template, user properties, pose, parent csys and the geometry,
// user-event and subtitle controls. Each subclass adds the controls and properties of its kind,
// and releases its controls in its own order on Detach, on removal and on destruction.
class CThornEntity
{
public:
    virtual ~CThornEntity();
    CThornEntity(const CThornEntity&) = delete;
    CThornEntity& operator=(const CThornEntity&) = delete;

    // The common descriptor, name and template, the pose in the parent csys, then the kind's
    // tail through ApplyTypeDesc.
    void ApplyDesc(const ThornEntitySnap* snap);
    // Queries each control of the entity's kind from object. Returns true when any query
    // succeeded; later failures leave that success in effect.
    virtual bool BindControls(IDAComponent* object) = 0;
    // Releases the controls on Detach and before removal; not the destructor's cleanup.
    virtual void UnbindControls() = 0;
    // True for the kinds the scene ticks every frame: COMPOUND, DEFORMABLE, SUB_SCENE and PSYS.
    virtual bool IsFrameEntity() const { return false; }
    // The scene's forward frame and axis fields that this entity borrows (not owned).
    virtual void BindSceneFrame(ThornCsys* parentCsys, unsigned int* upAxisSink,
                                unsigned int* frontAxisSink);

    // Refresh m_Snap.Pos / m_Snap.Orient from the geo control (GetRelativePosition /
    // GetRelativeOrientation) and return them.
    const Vector* InnerGetPos();
    const Matrix* InnerGetOrient();
    // Store the pose in the descriptor and set it on the geo control, in world space.
    virtual void InnerSetPos(const Vector* pos);
    virtual void InnerSetOrient(const Matrix* orient);
    // The live pose, from the geo control when bound.
    void GetLivePose(Vector* pos, Matrix* orient);
    // Position relative to the parent csys.
    void GetRelativePosition(Vector* position);
    // Orientation relative to the parent csys.
    void GetRelativeOrientation(Matrix* orientation);

    // The user property value text, or null when key is missing.
    char* FindUserProp(const char* key);
    // Assigns the value of an existing key, else inserts the pair.
    void SetUserProp(const char* key, const char* value);

    // The descriptor's type.
    int GetType() const { return m_Snap.Type; }
    const ThornEntitySnap& GetSnap() const { return m_Snap; }
    // IScriptEngine::GetEntityDescInOrder / GetEntityDesc hand the descriptor out by pointer.
    ThornEntitySnap& GetMutableSnap() { return m_Snap; }
    const ThornUserProps& GetUserProps() const { return *m_UserProps; }
    const Vector& GetLoadPos() const { return m_LoadPos; }
    const Matrix& GetLoadOrient() const { return m_LoadOrient; }
    ThornCsys* GetParentCsys() const { return m_ParentCsys; }
    IGeoTransformControl* GetGeoControl() const { return m_GeoControl; }
    IUserEventControl* GetUserEventControl() const { return m_UserEventControl; }
    ISubtitleControl* GetSubtitleControl() const { return m_SubtitleControl; }

protected:
    // The name, the template and the pose to load; the subclass constructor applies the rest of
    // the descriptor.
    explicit CThornEntity(const ThornEntitySnap* desc);
    // The kind's part of ApplyDesc, after the common part and the pose.
    virtual void ApplyTypeDesc(const ThornEntitySnap& snap) = 0;
    // A reference entity's descriptor carries no type-specific properties.
    static bool IsReference(const ThornEntitySnap& snap)
    {
        return (snap.Flags & THORN_ENTITY_FLAG_REFERENCE) != 0;
    }

    ThornEntitySnap m_Snap;
    // The pose loaded by the last ApplyDesc, in the parent csys when there is one.
    // InnerSetPos / InnerSetOrient and the pose refresh update m_Snap only;
    // IScriptEngine::GetEntityPosition / GetEntityOrientation, and so the serializer, read these.
    Vector m_LoadPos;
    Matrix m_LoadOrient;
    // The original also keeps a bind state, a bound flag and the bound control type, which
    // Attach and Detach write; nothing reads them.
    IGeoTransformControl* m_GeoControl;
    IUserEventControl* m_UserEventControl;
    // Bound by the compound, camera, sound and scene kinds.
    ISubtitleControl* m_SubtitleControl;

private:
    char* AssignEntityName(const char* source);
    char* AssignEntityTemplate(const char* source);
    // Frees the strings and the user properties, then releases the user-event and geo controls
    // if the subclass has not.
    void ReleaseCommonEntityState();

    // Distinct from the published descriptor pointers.
    std::optional<std::string> m_NameStorage;
    std::optional<std::string> m_TemplateStorage;
    std::optional<ThornUserProps> m_UserProps;
    ThornCsys* m_ParentCsys;
};

// COMPOUND and DEFORMABLE: an object with hardpoints, motions, IK and a floor height.
class CThornCompoundEntity final : public CThornEntity
{
public:
    explicit CThornCompoundEntity(const ThornEntitySnap* desc);
    ~CThornCompoundEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;
    bool IsFrameEntity() const override { return true; }

    ICompoundControl* GetCompoundControl() const { return m_CompoundControl; }
    IIKControl* GetIkControl() const { return m_IkControl; }
    float GetFloorHeight() const { return m_FloorHeight; }
    void SetFloorHeight(float height) { m_FloorHeight = height; }

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    // Every bound control, in the reverse of the bind order.
    void ReleaseControls();

    ICompoundControl* m_CompoundControl;
    IIKControl* m_IkControl;
    // The runtime floor height; m_Snap.FloorHeight is the descriptor's copy.
    float m_FloorHeight;
};

// CAMERA and MONITOR: the camera properties and the links between a camera and its monitors.
// A camera passes its pose and its camera properties on to every linked entity; a monitor
// passes on neither.
class CThornCameraEntity final : public CThornEntity
{
public:
    explicit CThornCameraEntity(const ThornEntitySnap* desc);
    ~CThornCameraEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;
    void InnerSetPos(const Vector* pos) override;
    void InnerSetOrient(const Matrix* orient) override;

    // Reads the camera control into the runtime words, then copies them out.
    void CaptureCameraProps(float* out4);
    // The camera runtime words, the camera control, then every monitor link.
    void ApplyCameraProps(const float* fovNearFarAspect);
    // Fov, near, far, aspect.
    const float* GetCameraRuntimeProps() const { return m_CameraRuntimeProps; }
    // Append other unless already linked; returns true if added.
    bool AddMonitorLink(CThornCameraEntity* other);
    // Erase the first link to other; returns true if one was found.
    bool RemoveMonitorLink(CThornCameraEntity* other);
    // Remove this entity from every linked entity, then the links.
    void UnbindMonitorChildren();

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    // Every bound control, in the reverse of the bind order.
    void ReleaseControls();

    ICameraControl* m_CameraControl;
    ThornMonitorLinks m_MonitorLinks;
    // The runtime camera words, separate from the descriptor's m_Snap.Camera.
    float m_CameraRuntimeProps[4];
};

// LIGHT: a light with its D3D light record.
class CThornLightEntity final : public CThornEntity
{
public:
    explicit CThornLightEntity(const ThornEntitySnap* desc);
    ~CThornLightEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;

    // GETs into the entity's light descriptor, then copies it out.
    void CaptureLightProps(ThornLightProps* out);
    // The LIGHT tick's in-place read into the entity's light descriptor.
    const ThornLightProps& RefreshLightProps();
    // Copies the descriptor into m_LightEntityDescriptor, then applies it to the D3D and light
    // controls.
    void ApplyLightProps(const ThornLightProps* props);
    const ThornLightProps& GetLightEntityDescriptor() const { return m_LightEntityDescriptor; }

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    // Every bound control, in the reverse of the bind order.
    void ReleaseControls();

    ILightControl* m_LightControl;
    ID3DLightControl* m_D3DLightControl;
    // The original also keeps a light mask, the light fields in normalised form, two light
    // runtime words and an initialised flag; the setup writes them and nothing reads them.
    ThornLightProps m_LightEntityDescriptor;
};

// SOUND: a sound source and its audio properties.
class CThornSoundEntity final : public CThornEntity
{
public:
    explicit CThornSoundEntity(const ThornEntitySnap* desc);
    ~CThornSoundEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;

    ISoundControl* GetSoundControl() const { return m_SoundControl; }
    // Refresh the live audio properties from the sound control, then copy them out.
    void CaptureAudioProps(ThornAudio8* out);
    // Copies the properties into the entity, then sets them on the sound control.
    void ApplyAudioProps(const ThornAudio8* props);
    const ThornAudio8& GetAudio() const { return m_Audio; }

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    // The defaults include 360-degree inner and outer cones.
    void InitializeSoundDefaults();
    // Every bound control, in the reverse of the bind order.
    void ReleaseControls();

    ISoundControl* m_SoundControl;
    // The original also keeps an audio mask; nothing reads it.
    ThornAudio8 m_Audio;
};

// SCENE and SUB_SCENE: the ambient light, fog, reverb, the script control of a sub-scene and the
// scene properties.
class CThornSceneEntity final : public CThornEntity
{
public:
    CThornSceneEntity(const ThornEntitySnap* desc, bool subScene);
    ~CThornSceneEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;
    bool IsFrameEntity() const override { return m_SubScene; }
    void BindSceneFrame(ThornCsys* parentCsys, unsigned int* upAxisSink,
                        unsigned int* frontAxisSink) override;

    bool IsSubScene() const { return m_SubScene; }
    IScriptControl* GetScriptControl() const { return m_ScriptControl; }
    IReverbControl* GetReverbControl() const { return m_ReverbControl; }
    const ThornSceneProps& GetLiveScene() const { return m_LiveScene; }
    // Copies the scene properties, mirrors the up / front axes, sets the light colour on mask
    // bit 1.
    void ApplySceneProps(const ThornSceneProps* props, unsigned char mask);
    // Applies the masked fields of the live fog record to the fog control.
    void ApplySceneFog(unsigned char mask);
    // Reads the fog control into the live scene's fog record.
    void CaptureSceneFog();
    // GET the ambient colour into the live scene's Ambient.
    void RefreshSceneAmbient();
    // The ambient colour into a zeroed ThornLightProps.
    void CaptureAmbientLight(ThornLightProps* out);

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    // Every bound control, in the reverse of the bind order.
    void ReleaseControls();

    // Created as SUB_SCENE rather than SCENE.
    const bool m_SubScene;
    ILightControl* m_LightControl;
    IScriptControl* m_ScriptControl;
    IFogControl* m_FogControl;
    IReverbControl* m_ReverbControl;
    // The ambient colour last read by CaptureAmbientLight.
    int m_SceneAmbient[3];
    // The live scene properties; m_Snap.Scene is the descriptor's copy.
    ThornSceneProps m_LiveScene;
    // ApplySceneProps mirrors the up / front axes through these; the scene binds them to its own
    // axis fields.
    unsigned int* m_UpAxisSink;
    unsigned int* m_FrontAxisSink;
};

// MOTION_PATH: a path that PATH_ANIM events move other entities along.
class CThornMotionPathEntity final : public CThornEntity
{
public:
    explicit CThornMotionPathEntity(const ThornEntitySnap* desc);
    ~CThornMotionPathEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;

    IMotionPath* GetMotionPath() const { return m_MotionPath; }

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    // Owns the path type string.
    const char* AssignMotionPathType(const char* source, bool constructionCopy);
    // Called once by the constructor after ApplyDesc. Retains the descriptor's path object again
    // (m_MotionPathBoundObject) and queries IMotionPath from it into m_MotionPath. ApplyDesc
    // never re-enters this; Attach later rebinds m_MotionPath from the engine object.
    void BindMotionPathFromDescObject();
    // Every bound control, in the reverse of the bind order.
    void ReleaseControls();

    IMotionPath* m_MotionPath;
    // The path object retained at construction, separate from m_Snap.MotionPath.MotionPath; the
    // destructor releases both before m_PathType and m_MotionPath.
    IPersistString* m_MotionPathBoundObject;
    // The original also keeps a second pointer to the path type and a path data text; nothing
    // reads them.
    std::unique_ptr<char[]> m_PathType;
    std::size_t m_PathTypeCapacity;
};

// PSYS: a particle system with its sparam.
class CThornPsysEntity final : public CThornEntity
{
public:
    explicit CThornPsysEntity(const ThornEntitySnap* desc);
    ~CThornPsysEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;
    bool IsFrameEntity() const override { return true; }

    IPSysControl* GetPsysControl() const { return m_PsysControl; }
    // The runtime particle-system sparam, then the control.
    void ApplyPsysSparam(const float* value);
    // GET the control's sparam into the runtime value.
    void CapturePsysSparam();
    float GetPsysRuntimeSparam() const { return m_PsysRuntimeSparam; }

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    // Every bound control, in the reverse of the bind order.
    void ReleaseControls();

    IPSysControl* m_PsysControl;
    float m_PsysRuntimeSparam; // The retained input is m_Snap.PsysSparam.
};

// MARKER and HARDPOINT: a pose only.
class CThornMarkerEntity final : public CThornEntity
{
public:
    explicit CThornMarkerEntity(const ThornEntitySnap* desc);
    ~CThornMarkerEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    // Every bound control, in the reverse of the bind order.
    void ReleaseControls();
};

// The entity class of type, built from desc; null for a type that is no live entity kind.
CThornEntity* CreateThornEntity(int type, const ThornEntitySnap* desc);
