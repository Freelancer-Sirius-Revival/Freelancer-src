// The scene of a THN script: its entities, its events and the playback clock. See docs/re/thorn.md
// and docs/re/thorn_thn_format.md.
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

constexpr int THORN_NO_ENTITY = -1;
constexpr int THORN_NO_EVENT_ID = -1;
constexpr int THORN_UNBOUNDED_END_MS = -1;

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

// Bits of the camera properties in the order of the script keys.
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
    // Stops the active events before anything is freed.
    ~ThornScene() noexcept(false);

    void Clear();
    void BindEntitySceneAxes(CThornEntity* entity);
    void RegisterFrameEntity(CThornEntity* entity);
    void BindEventSceneAxes(CThornEvent* event);
    ThornCsys& ForwardCsys() { return m_SceneForwardCsys; }
    void BuildInverseCsys(Transform* out) const;
    void MarkLoaded() { m_PlaybackState = THORN_PLAYBACK_LOADED; }
    void FinalizeLoad(int durationMs);

    CThornEntity* EntityAt(int index);
    const CThornEntity* EntityAt(int index) const;
    // Null for an entity of another ThornEntityType. Some classes stand for two types.
    template <class Entity>
    Entity* EntityOfType(int index, int type)
    {
        CThornEntity* const entity = EntityAt(index);
        return entity != nullptr && entity->GetType() == type ? dynamic_cast<Entity*>(entity) : nullptr;
    }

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
    // A scene with one monitor, one camera and no SET_CAMERA event gets one that shows the camera
    // on the monitor.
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
    // Updates the active events to each end time before the start of the event. These times are
    // added to updatedTimes.
    void DrainTimedStops(const CThornEvent* event, std::set<int>* updatedTimes);
    // Updates the active events to each end time before timeMs.
    void DrainTimedStops(int timeMs);
    // Stops the event if it is active, removes it from all lists and deletes it.
    void EraseMasterEventAt(std::size_t masterIndex);
    static bool EventAllowsMissingSecondary(int type);

    std::map<int, CThornEntity*> m_Entities;
    int m_NextEntityIndex;
    // All events, sorted by start time; owned. The lists of the events that have not started and
    // of the active ones borrow them.
    std::vector<CThornEvent*> m_Master;
    std::vector<CThornEvent*> m_Pending;
    std::vector<CThornEvent*> m_Active;

    // The end times of the started events.
    std::set<int> m_StopTimes;
    // The entities that are updated every frame; borrowed.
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

void ThornInitLightEntityDefaults(ThornLightProps* props);
