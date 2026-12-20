// Declarations of the Thorn scene: entities, events, the playback clock and the script-engine
// data that a loaded .thn file fills.
//
// ThornScene owns the entity and event lists and the playback state. The entities are declared in
// ThornEntity.h, the events in ThornEvent.h; both are plain C++ classes, not DACOM objects. The
// layout is described in docs/re/thorn.md and docs/re/thorn_thn_format.md. The implementation is
// in ThornScene.cpp, ThornSceneSave.cpp and ThornLight.cpp.
//
// Retail: Thorn.dll, the scene class of Src\THORN\Thorn.cpp.

#pragma once

#include "ThornInternal.h"
#include "ThornEntity.h"
#include "ThornEvent.h"
#include "Thorn/Controls.h"
#include <list>
#include <map>
#include <memory>
#include <string>
#include <optional>
#include <set>
#include <vector>

// The entity / event type constants, ThornLightProps, ThornMotionPathDesc and
// ThornEntitySnap are in src/include/Thorn/Thorn.h (through ThornInternal.h); ThornCsys and the
// entity classes are in ThornEntity.h, the event classes in ThornEvent.h.

constexpr int THORN_NO_ENTITY = -1;
constexpr int THORN_NO_EVENT_ID = -1;
constexpr int THORN_UNBOUNDED_END_MS = -1;
constexpr unsigned int THORN_FLOAT_ONE_BITS = 0x3f800000u;

constexpr int THORN_SCENE_ALL_PROPS = 0xFF;

static const int THORN_FLAG_USE_SCRIPT_DURATION = 1;
static const int THORN_FLAG_POSITION = 2;
static const int THORN_FLAG_ORIENTATION = 4;
static const int THORN_FLAG_LOOK_AT = 8;
static const int THORN_FLAG_QUAT_ORIENT = 0x10;
static const int THORN_FLAG_ENTITY_RELATIVE = 0x20;
static const int THORN_FLAG_PARENT_CHILD = 0x40;
static const int THORN_FLAG_ORIENT_RELATIVE = 0x80;

static const int THORN_SPATIAL_BIT_POS = 0x1;
static const int THORN_SPATIAL_BIT_ORIENT = 0x2;
static const int THORN_SPATIAL_BIT_AXIS_ROT = 0x4;

// Runtime camera slots follow ThornCameraProps. The event mask follows the script order below.
enum ThornCameraSlot
{
    THORN_CAMERA_FOVH = 0,
    THORN_CAMERA_NEAR = 1,
    THORN_CAMERA_FAR = 2,
    THORN_CAMERA_ASPECT = 3,
};

// Camera property bits in the loader's key order: fovh/aspect/near/far -> bits 1/2/4/8
// (not the order of the camera control's getters).
static const int THORN_CAM_BIT_FOVH = 0x1;
static const int THORN_CAM_BIT_ASPECT = 0x2;
static const int THORN_CAM_BIT_NEAR = 0x4;
static const int THORN_CAM_BIT_FAR = 0x8;

static const int THORN_LIGHT_BIT_COLOR = 0x1;
static const int THORN_LIGHT_BIT_DIRECTION = 0x2;
static const int THORN_LIGHT_BIT_RANGE = 0x4;
static const int THORN_LIGHT_BIT_CUTOFF = 0x8;
static const int THORN_LIGHT_BIT_ON = 0x10;
static const int THORN_LIGHT_BIT_INFINITE = 0x20;
static const int THORN_LIGHT_BIT_ATTEN = 0x40;
static const int THORN_LIGHT_BIT_THETA = 0x80;
static const int THORN_LIGHT_BIT_TYPE = 0x100;
static const int THORN_LIGHT_BIT_SPECULAR = 0x200;
static const int THORN_LIGHT_BIT_AMBIENT = 0x400;
static const int THORN_LIGHT_BIT_DIFFUSE = 0x800;

class ThornScene
{
public:
    ThornScene();
    // Clears the scene: the active events get their Stop, then events and entities are
    // destroyed.
    ~ThornScene() noexcept(false);

    void Clear();
    void BindEntitySceneAxes(CThornEntity* entity);
    void RegisterFrameEntity(CThornEntity* entity);
    void BindEventSceneAxes(CThornEvent* event);
    ThornCsys& ForwardCsys() { return m_SceneForwardCsys; }
    void BuildInverseCsys(Transform* out) const;
    void MarkLoaded() { m_PlaybackState = THORN_PLAYBACK_LOADED; }
    void FinalizeLoad(int durationMs);

    CThornEntity** FindEntityEntry(int index);
    CThornEntity* EntityAt(int index);
    const CThornEntity* EntityAt(int index) const;

    unsigned long EntityCount() const;
    unsigned long LiveEntityCount() const;
    int EntityHandle(int index);
    ThornEntitySnap* EntitySnap(int index);
    ThornEntitySnap* EntitySnapInorder(int index);
    unsigned long UserPropCount(int index) const;
    const char* UserPropKey(int index, int n) const;
    Genresult GetEntityPos(int index, Vector* outVec3);
    Genresult GetEntityOrient(int index, Matrix* outMat9);
    Genresult Attach(int index, IDAComponent* engineObj);
    Genresult Detach(int index);
    void PushBoundGeoFromScene(const Transform& oldInverse, bool orient);
    Genresult UserProp(int index, const char* key, char** out);
    Genresult SetUserProp(int index, const char* key, const char* value);
    Genresult AddEntityFromDesc(const ThornEntitySnap* desc, int* outIndex);
    Genresult RemoveEntityAt(int index);
    Genresult UpdateEntityFromDesc(int index, const ThornEntitySnap* desc);
    Genresult AddEventFromDesc(const ThornEventDesc* desc, int* outID);
    // A scene with exactly one monitor, one camera and no SET_CAMERA event gets a SET_CAMERA
    // event at time 0 that shows the camera on the monitor.
    void AddDefaultSetCamera();
    Genresult RemoveEventByID(int id);
    Genresult SaveToFileSystem(IFileSystem* fileSystem, IThornComContext* comContext,
                               unsigned int savedDurationMs);

    unsigned long EventCount() const { return (unsigned long)m_Master.size(); }
    ThornEventDesc* EventDescByIndex(int index);
    ThornEventDesc* EventDescByID(int id);
    bool HasEventType(int type) const;

    int DurationMs() const { return m_DurationMs; }
    void SetDuration(int ms) { m_DurationMs = ms; }
    int ClockMs() const { return m_ClockMs; }
    ThornPlayState PlaybackState() const { return m_PlaybackState; }
    void SetLoop(bool value) { m_Loop = value; }

    Genresult StartPlayback(int dtMs);
    Genresult StopPlayback();
    Genresult PausePlayback();
    Genresult Tick(int dtMs);

private:
    void RebuildPending();
    void StopAll();
    void DispatchWindow(int oldTime, int newTime);
    struct ActiveGroup
    {
        std::vector<CThornEvent*> Events;
        bool Visited = false;
    };
    void RebuildActiveGroups();
    void EmitActiveGroup(std::map<int, ActiveGroup>& groups,
                         std::map<int, ActiveGroup>::iterator group);
    void FrameUpdateEntities(int timeMs);
    void UpdateActive(int timeMs);
    void DestroyEntity(CThornEntity* entity);
    bool EntityExists(int index) const;
    // Run UpdateActive for each stop time before the event's start and record it in
    // updatedTimes, erasing the stops.
    void DrainTimedStops(const CThornEvent* event, std::set<int>* updatedTimes);
    // Run UpdateActive for each stop time before timeMs, erasing the stops.
    void DrainTimedStops(int timeMs);
    // Removes the event from MASTER, stops and removes it in ACTIVE, removes its first PENDING
    // entry and destroys it.
    void EraseMasterEventAt(std::size_t masterIndex);
    static bool EventAllowsMissingSecondary(int type);

    std::map<int, CThornEntity*> m_Entities;
    int m_EntityCount;
    // MASTER owns the events, sorted by unsigned start time. PENDING (the events not yet
    // started, in MASTER's order) and ACTIVE (the started events) borrow them.
    std::vector<CThornEvent*> m_Master;
    std::vector<CThornEvent*> m_Pending;
    // The original also keeps a pending start index, which is only ever set to 0.
    std::vector<CThornEvent*> m_Active;

    // STOPLIST: the end times of the started events, sorted.
    std::list<float> m_StopTimes;
    // The COMPOUND, DEFORMABLE, SUB_SCENE and PSYS entities, ticked each frame; borrowed.
    std::list<CThornEntity*> m_FrameEntities;

    int m_DurationMs;
    int m_ClockMs;
    int m_ClockAfterDt;
    ThornPlayState m_PlaybackState;
    bool m_Loop;
    int m_LoopCarryMs;
    unsigned int m_SceneUpAxis;
    unsigned int m_SceneFrontAxis;
    ThornCsys m_SceneForwardCsys;
};

// The light defaults.
void ThornInitLightEntityDefaults(ThornLightProps* props);
