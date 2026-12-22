// The entities of a Thorn scene: the base class CThornEntity, one class per entity kind and
// CreateThornEntity. The class is chosen by the type at creation; the type in the descriptor
// (GetType) can change later with UpdateEntity.
//
// Retail: Thorn.dll, the entity class of Src\THORN\Thorn.cpp.

#pragma once

#include "ThornInternal.h"
#include "Thorn/Controls.h"
#include <map>
#include <memory>
#include <optional>
#include <string>

// The orientation and position of a scene.
struct ThornCsys : Transform
{
};

struct ThornUserPropLess
{
    bool operator()(const std::string& left, const std::string& right) const;
};

typedef std::map<std::string, std::string, ThornUserPropLess> ThornUserProps;

class CThornCameraEntity;

// A circular list with a sentinel. A link can be removed during a walk, so Next is read only after
// the call for the current node.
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
};

// A scene entity. The base class holds the name, the template, the user properties, the pose and
// the controls that several kinds have; each subclass adds the controls and properties of its
// kind.
class CThornEntity
{
public:
    virtual ~CThornEntity();
    CThornEntity(const CThornEntity&) = delete;
    CThornEntity& operator=(const CThornEntity&) = delete;

    void ApplyDesc(const ThornEntitySnap* snap);
    // Queries the controls of the entity's kind from object. True when at least one is found.
    virtual bool BindControls(IDAComponent* object) = 0;
    // For Detach and removal. The destructor releases the controls by itself.
    virtual void UnbindControls() = 0;
    // True for the kinds that the scene updates every frame.
    virtual bool IsFrameEntity() const { return false; }
    // The pointers belong to the scene.
    virtual void BindSceneFrame(ThornCsys* parentCsys, unsigned int* upAxisSink,
                                unsigned int* frontAxisSink);

    // Read the pose from the geo control into the descriptor and return it, relative to the scene.
    const Vector* InnerGetPos();
    const Matrix* InnerGetOrient();
    // Set the pose in the descriptor and, in world space, on the geo control.
    virtual void InnerSetPos(const Vector* pos);
    virtual void InnerSetOrient(const Matrix* orient);
    // The world pose; without a geo control the one in the descriptor.
    void GetLivePose(Vector* pos, Matrix* orient);
    void GetRelativePosition(Vector* position);
    void GetRelativeOrientation(Matrix* orientation);

    // Null when there is no such property.
    char* FindUserProp(const char* key);
    void SetUserProp(const char* key, const char* value);

    int GetType() const { return m_Snap.Type; }
    const ThornEntitySnap& GetSnap() const { return m_Snap; }
    ThornEntitySnap& GetMutableSnap() { return m_Snap; }
    const ThornUserProps& GetUserProps() const { return *m_UserProps; }
    const Vector& GetLoadPos() const { return m_LoadPos; }
    const Matrix& GetLoadOrient() const { return m_LoadOrient; }
    ThornCsys* GetParentCsys() const { return m_ParentCsys; }
    IGeoTransformControl* GetGeoControl() const { return m_GeoControl; }
    IUserEventControl* GetUserEventControl() const { return m_UserEventControl; }
    ISubtitleControl* GetSubtitleControl() const { return m_SubtitleControl; }

protected:
    // Takes the name, the template and the pose. The subclass constructor applies the rest.
    explicit CThornEntity(const ThornEntitySnap* desc);
    // The part of ApplyDesc for this kind of entity.
    virtual void ApplyTypeDesc(const ThornEntitySnap& snap) = 0;
    // The descriptor of a reference entity has no properties of its kind.
    static bool IsReference(const ThornEntitySnap& snap)
    {
        return (snap.Flags & THORN_ENTITY_FLAG_REFERENCE) != 0;
    }

    ThornEntitySnap m_Snap;
    // The pose of the last ApplyDesc, relative to the scene. Playback changes only m_Snap; the save
    // parser and IScriptEngine::GetEntityPosition read these.
    Vector m_LoadPos;
    Matrix m_LoadOrient;
    IGeoTransformControl* m_GeoControl;
    IUserEventControl* m_UserEventControl;
    ISubtitleControl* m_SubtitleControl;

private:
    char* AssignEntityName(const char* source);
    char* AssignEntityTemplate(const char* source);
    void ReleaseCommonEntityState();

    // The text behind the pointers in m_Snap.
    std::optional<std::string> m_NameStorage;
    std::optional<std::string> m_TemplateStorage;
    std::optional<ThornUserProps> m_UserProps;
    ThornCsys* m_ParentCsys;
};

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
    void ReleaseControls();

    ICompoundControl* m_CompoundControl;
    IIKControl* m_IkControl;
    // The current height; m_Snap.FloorHeight is the one of the descriptor.
    float m_FloorHeight;
};

// CAMERA and MONITOR. A camera passes its pose and its properties on to the monitors linked to it.
class CThornCameraEntity final : public CThornEntity
{
public:
    explicit CThornCameraEntity(const ThornEntitySnap* desc);
    ~CThornCameraEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;
    void InnerSetPos(const Vector* pos) override;
    void InnerSetOrient(const Matrix* orient) override;

    // Reads the current values from the control.
    void CaptureCameraProps(ThornCameraProps& out);
    // Sets the values on the control and on every linked monitor.
    void ApplyCameraProps(const ThornCameraProps& props);
    const ThornCameraProps& GetCameraRuntimeProps() const { return m_CameraRuntimeProps; }
    // False when the link exists already.
    bool AddMonitorLink(CThornCameraEntity* other);
    // False when there is no such link.
    bool RemoveMonitorLink(CThornCameraEntity* other);
    // Removes the links in both directions.
    void UnbindMonitorChildren();

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    void ReleaseControls();

    ICameraControl* m_CameraControl;
    ThornMonitorLinks m_MonitorLinks;
    // The current values; m_Snap.Camera holds those of the descriptor.
    ThornCameraProps m_CameraRuntimeProps;
};

class CThornLightEntity final : public CThornEntity
{
public:
    explicit CThornLightEntity(const ThornEntitySnap* desc);
    ~CThornLightEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;

    // Reads the current values from the control.
    void CaptureLightProps(ThornLightProps* out);
    const ThornLightProps& RefreshLightProps();
    // Sets the values on both light controls.
    void ApplyLightProps(const ThornLightProps* props);
    const ThornLightProps& GetLightEntityDescriptor() const { return m_LightEntityDescriptor; }

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    void ReleaseControls();

    ILightControl* m_LightControl;
    ID3DLightControl* m_D3DLightControl;
    ThornLightProps m_LightEntityDescriptor;
};

class CThornSoundEntity final : public CThornEntity
{
public:
    explicit CThornSoundEntity(const ThornEntitySnap* desc);
    ~CThornSoundEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;

    ISoundControl* GetSoundControl() const { return m_SoundControl; }
    // Reads the current values from the control.
    void CaptureAudioProps(ThornAudio8* out);
    void ApplyAudioProps(const ThornAudio8* props);
    const ThornAudio8& GetAudio() const { return m_Audio; }

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    // The cone angles are 360 degrees.
    void InitializeSoundDefaults();
    void ReleaseControls();

    ISoundControl* m_SoundControl;
    ThornAudio8 m_Audio;
};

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
    // Bit 1 of mask also sets the ambient colour on the light control.
    void ApplySceneProps(const ThornSceneProps* props, unsigned char mask);
    // Sets the fields selected by mask on the fog control.
    void ApplySceneFog(unsigned char mask);
    void CaptureSceneFog();
    void RefreshSceneAmbient();
    // Only Color of out is set.
    void CaptureAmbientLight(ThornLightProps* out);

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    void ReleaseControls();

    // Created as SUB_SCENE.
    const bool m_SubScene;
    ILightControl* m_LightControl;
    IScriptControl* m_ScriptControl;
    IFogControl* m_FogControl;
    IReverbControl* m_ReverbControl;
    int m_SceneAmbient[3];
    // The current values; m_Snap.Scene holds those of the descriptor.
    ThornSceneProps m_LiveScene;
    // Fields of the scene that ApplySceneProps sets.
    unsigned int* m_UpAxisSink;
    unsigned int* m_FrontAxisSink;
};

// A path along which PATH_ANIM events move other entities.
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
    const char* AssignMotionPathType(const char* source, bool constructionCopy);
    // Called once, by the constructor. Attach can replace m_MotionPath later.
    void BindMotionPathFromDescObject();
    void ReleaseControls();

    IMotionPath* m_MotionPath;
    // The path object of the first descriptor, with a reference.
    IPersistString* m_MotionPathBoundObject;
    std::unique_ptr<char[]> m_PathType;
    std::size_t m_PathTypeCapacity;
};

class CThornPsysEntity final : public CThornEntity
{
public:
    explicit CThornPsysEntity(const ThornEntitySnap* desc);
    ~CThornPsysEntity() override;
    bool BindControls(IDAComponent* object) override;
    void UnbindControls() override;
    bool IsFrameEntity() const override { return true; }

    IPSysControl* GetPsysControl() const { return m_PsysControl; }
    void ApplyPsysSparam(const float* value);
    void CapturePsysSparam();
    float GetPsysRuntimeSparam() const { return m_PsysRuntimeSparam; }

protected:
    void ApplyTypeDesc(const ThornEntitySnap& snap) override;

private:
    void ReleaseControls();

    IPSysControl* m_PsysControl;
    float m_PsysRuntimeSparam; // the current value; m_Snap.PsysSparam is the one of the descriptor
};

// MARKER and HARDPOINT: only a pose.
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
    void ReleaseControls();
};

// Null for a type that is not an entity kind.
CThornEntity* CreateThornEntity(int type, const ThornEntitySnap* desc);
