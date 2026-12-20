// The Thorn scene: construction and teardown, the entity and event lists, user properties, the
// window dispatch and the per-frame Tick that drives events and entities.
//
// ThornScene implements the scene and playback methods of IScriptEngine (GetClockMs,
// StartPlayback, StopPlayback and TickPlayback). The entity and event
// classes are in ThornEntity.cpp, ThornEvent.cpp and ThornEventPlayback.cpp, saving is in
// ThornSceneSave.cpp, Lua loading is in ThornLuaLoadParser.cpp, the classes are declared in
// ThornScene.h and the format and architecture are in docs/re/thorn.md.
//
// Retail: Thorn.dll, the scene class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"
#include "Decomp/Vc6Sort.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

#include "ThornSceneInternal.h"

// Helpers local to this file.
namespace
{
    // The less of the active-event sort, by signed event type; either null means false.
    // Retail: 0x06f400b0
    struct ActiveEventTypePrecedes
    {
        bool operator()(const CThornEvent* left, const CThornEvent* right) const
        {
            return left != nullptr && right != nullptr && left->GetType() < right->GetType();
        }
    };

    // The less of the master-event sort, by unsigned start time; either null means false.
    // Retail: 0x06f3fee0
    struct MasterEventPrecedes
    {
        bool operator()(const CThornEvent* left, const CThornEvent* right) const
        {
            return left != nullptr && right != nullptr &&
                   (unsigned int)left->GetStartTimeMs() <
                       (unsigned int)right->GetStartTimeMs();
        }
    };

    // The Count gate precedes signed-map selection and traversal.
    // Retail: 0x06f38d20
    const char* NthSortedUserPropKey(const CThornEntity* entity, int n)
    {
        if ((unsigned int)n >= entity->GetUserProps().size())
            return nullptr;
        ThornUserProps::const_iterator prop = entity->GetUserProps().begin();
        for (int step = 0; step < n; ++step)
            ++prop;
        return prop->first.c_str();
    }

    int ReadEventWord(const void* source, std::size_t byteOffset)
    {
        int word;
        std::memcpy(&word, static_cast<const unsigned char*>(source) + byteOffset, sizeof(word));
        return word;
    }
} // namespace


ThornScene::ThornScene()
    : m_EntityCount(0), m_DurationMs(0), m_ClockMs(0), m_ClockAfterDt(0),
      m_PlaybackState(THORN_PLAYBACK_EMPTY), m_Loop(false), m_LoopCarryMs(0),
      m_SceneUpAxis(THORN_AXIS_Y), m_SceneFrontAxis(THORN_AXIS_Z)
{
    TransformSetIdentity(m_SceneForwardCsys);
}

void ThornScene::BuildInverseCsys(Transform* out12) const
{
    *out12 = InvertTransform(m_SceneForwardCsys);
}

// Every entity borrows the scene axes. Only an entity created as SCENE supplies initial values.
// Until then they are Y and Z.
void ThornScene::BindEntitySceneAxes(CThornEntity* entity)
{
    const CThornSceneEntity* sceneEntity = dynamic_cast<const CThornSceneEntity*>(entity);
    if (sceneEntity != nullptr && !sceneEntity->IsSubScene())
    {
        m_SceneUpAxis = entity->GetSnap().Scene.UpAxis;
        m_SceneFrontAxis = entity->GetSnap().Scene.FrontAxis;
    }
    // Borrows the forward frame, not the inverse cache.
    entity->BindSceneFrame(&m_SceneForwardCsys, &m_SceneUpAxis, &m_SceneFrontAxis);
}

// By the kind the entity was created as, not by the type in its descriptor.
void ThornScene::RegisterFrameEntity(CThornEntity* entity)
{
    if (entity->IsFrameEntity())
        m_FrameEntities.push_back(entity);
}

void ThornScene::BindEventSceneAxes(CThornEvent* event)
{
    // The event's up and front pointers point at the scene's fields; every event
    // borrows the same forward scene frame.
    event->BindSceneAxes(&m_SceneForwardCsys, &m_SceneUpAxis, &m_SceneFrontAxis);
}

ThornScene::~ThornScene() noexcept(false)
{
    // Stops the active events, then destroys the events and entities.
    Clear();
}

// Retail: 0x06f37f70
void ThornScene::Clear()
{
    StopAll();
    m_FrameEntities.clear();
    // PENDING borrows MASTER's events and is emptied before they are destroyed.
    m_Pending.clear();
    for (CThornEvent* event : m_Master)
        delete event;
    m_Master.clear();
    for (std::map<int, CThornEntity*>::iterator entry = m_Entities.begin();
         entry != m_Entities.end(); ++entry)
    {
        DestroyEntity(entry->second);
        entry->second = nullptr;
    }
    m_Entities.clear();
    m_EntityCount = 0;
    m_DurationMs = 0;
    // The clocks are not reset.
    m_PlaybackState = THORN_PLAYBACK_EMPTY;
}

// The next index includes holes left by removals. LiveEntityCount counts only map entries.
unsigned long ThornScene::EntityCount() const
{
    return (unsigned long)m_EntityCount;
}

unsigned long ThornScene::LiveEntityCount() const
{
    return (unsigned long)m_Entities.size();
}

bool ThornScene::EntityExists(int index) const
{
    if ((unsigned int)index >= (unsigned int)m_EntityCount)
        return false;
    return m_Entities.find(index) != m_Entities.end();
}

void ThornScene::DestroyEntity(CThornEntity* entity)
{
    // RemoveEntityAt unbinds before calling this; Clear does not. The entity's destructor releases
    // its controls in its own order.
    delete entity;
}

bool ThornScene::EventAllowsMissingSecondary(int type)
{
    // SET_CAMERA, PATH_ANIM, ATTACH_ENTITY, CONNECT_HARDPOINTS and START_IK fail when the
    // secondary is < 0; all other types (USER_EVENT included) continue.
    if (type == THORN_TYPE_SET_CAMERA || type == THORN_TYPE_PATH_ANIM ||
        type == THORN_TYPE_ATTACH_ENTITY || type == THORN_TYPE_CONNECT_HARDPOINTS ||
        type == THORN_TYPE_START_IK)
        return false;
    return true;
}

// Retail: 0x06f3a240
void ThornScene::EraseMasterEventAt(std::size_t masterIndex)
{
    // Removed from MASTER before the first Stop callback.
    CThornEvent* event = m_Master[masterIndex];
    m_Master.erase(m_Master.begin() + masterIndex);

    // The size of ACTIVE is read again after each Stop.
    for (std::size_t activeIndex = 0; activeIndex < m_Active.size();)
    {
        if (m_Active[activeIndex] != event)
        {
            ++activeIndex;
            continue;
        }
        event->Stop(*this);
        m_Active.erase(m_Active.begin() + activeIndex);
    }

    // Only the first PENDING match is erased; STOPLIST is untouched.
    const std::vector<CThornEvent*>::iterator pending =
        std::find(m_Pending.begin(), m_Pending.end(), event);
    if (pending != m_Pending.end())
        m_Pending.erase(pending);
    delete event;
}

void ThornScene::FinalizeLoad(int durationMs)
{
    // Tail of the scene load (IScriptEngine::Load): store the duration, then
    // sort MASTER only.
    m_DurationMs = durationMs;
    Vc6Sort::Sort(m_Master.data(), m_Master.data() + m_Master.size(), MasterEventPrecedes());
}

CThornEntity** ThornScene::FindEntityEntry(int index)
{
    // Signed lower_bound plus an equality test. The returned address survives insertions;
    // erasing the entry invalidates it.
    std::map<int, CThornEntity*>::iterator entry = m_Entities.lower_bound(index);
    if (entry == m_Entities.end() || index < entry->first)
        return nullptr;
    return &entry->second;
}

CThornEntity* ThornScene::EntityAt(int index)
{
    CThornEntity** entry = FindEntityEntry(index);
    return entry != nullptr ? *entry : nullptr;
}

const CThornEntity* ThornScene::EntityAt(int index) const
{
    std::map<int, CThornEntity*>::const_iterator entry = m_Entities.find(index);
    return entry != m_Entities.end() ? entry->second : nullptr;
}

int ThornScene::EntityHandle(int index)
{
    // Enumerates signed keys in order; index is an unsigned ordinal.
    std::map<int, CThornEntity*>::iterator entry = m_Entities.begin();
    unsigned int seen = 0;
    const unsigned int ordinal = (unsigned int)index;
    while (seen < ordinal && entry != m_Entities.end())
    {
        ++entry;
        ++seen;
    }
    if (entry == m_Entities.end())
        return THORN_NO_ENTITY;
    return entry->first;
}

ThornEntitySnap* ThornScene::EntitySnap(int index)
{
    if (!EntityExists(index))
        return nullptr;
    return &EntityAt(index)->GetMutableSnap();
}

ThornEntitySnap* ThornScene::EntitySnapInorder(int index)
{
    if (index < 0)
        return nullptr;
    int seen = 0;
    for (std::map<int, CThornEntity*>::iterator entry = m_Entities.begin();
         entry != m_Entities.end(); ++entry)
    {
        if (seen == index)
            return &entry->second->GetMutableSnap();
        ++seen;
    }
    return nullptr;
}

unsigned long ThornScene::UserPropCount(int index) const
{
    // Lookup by key; a miss gives 0.
    if (!EntityExists(index))
        return 0;
    return (unsigned long)EntityAt(index)->GetUserProps().size();
}

const char* ThornScene::UserPropKey(int index, int n) const
{
    // The entity lookup, then n in-order steps through its user properties.
    if (!EntityExists(index))
        return nullptr;
    return NthSortedUserPropKey(EntityAt(index), n);
}

// Retail: 0x06f38950
Genresult ThornScene::GetEntityPos(int index, Vector* outVec3)
{
    if (!EntityExists(index))
        return GR_GENERIC;
    // An index at or beyond m_EntityCount or a missing entry gives -1; otherwise copies the
    // load-time pose (m_LoadPos, not the live m_Snap.Pos) and, with a parent csys, transforms
    // it through the math engine's TransformXform.
    CThornEntity* entity = EntityAt(index);
    *outVec3 = entity->GetLoadPos();
    const ThornCsys* parent = entity->GetParentCsys();
    if (parent == nullptr)
        return GR_OK;

    CI3DMathEngine* math = AcquireThornMathEngine();
    Transform parentInput;
    Vector positionInput;
    Vector world;
    parentInput.rotation = parent->rotation;
    parentInput.translation = parent->translation;
    positionInput = *outVec3;
    math->TransformXform(world, parentInput, positionInput);
    *outVec3 = world;
    return GR_OK;
}

// Retail: 0x06f38a80
Genresult ThornScene::GetEntityOrient(int index, Matrix* outMat9)
{
    if (!EntityExists(index))
        return GR_GENERIC;
    // The same lookup as GetEntityPos, then the nine load-time orientation words and, with a
    // parent csys, the math engine's MulMatrix by its orientation.
    CThornEntity* entity = EntityAt(index);
    *outMat9 = entity->GetLoadOrient();
    const ThornCsys* parent = entity->GetParentCsys();
    if (parent == nullptr)
        return GR_OK;

    CI3DMathEngine* math = AcquireThornMathEngine();
    Matrix parentOrientation;
    Matrix orientationInput;
    Matrix world;
    parentOrientation = parent->rotation;
    orientationInput = *outMat9;
    math->MulMatrix(world, parentOrientation, orientationInput);
    *outMat9 = world;
    return GR_OK;
}

// Retail: 0x06f392a0
Genresult ThornScene::Attach(int index, IDAComponent* engineObj)
{
    // Lookup, then the entity's BindControls. Does not AddRef engineObj. engineObj must not be
    // null: every kind's bind queries it first. Detach unbinds.
    CThornEntity* entity = EntityAt(index);
    if (entity == nullptr)
        return GR_GENERIC;

    return entity->BindControls(engineObj) ? GR_OK : GR_GENERIC;
}

Genresult ThornScene::Detach(int index)
{
    // The entity's unbind; not Attach(index, NULL). A camera first drops its child monitors
    // (UnbindMonitorChildren), then releases its controls.
    CThornEntity* entity = EntityAt(index);
    if (entity == nullptr)
        return GR_GENERIC;
    entity->UnbindControls();
    return GR_OK;
}


// Recover each local pose with the old inverse. The setters apply the new scene frame.
void ThornScene::PushBoundGeoFromScene(const Transform& oldInverse, bool orient)
{
    // The entity pointer is kept across its getters and setters; the iterator advances only
    // after them.
    for (std::map<int, CThornEntity*>::iterator entry = m_Entities.begin();
         entry != m_Entities.end(); ++entry)
    {
        CThornEntity* entity = entry->second;
        if (entity == nullptr || entity->GetGeoControl() == nullptr)
            continue;
        Vector positionWords;
        Matrix orientationWords;
        entity->GetGeoControl()->GetPosition(&positionWords);
        // GetGeoControl() is read again; orientation is read before any math.
        if (orient)
            entity->GetGeoControl()->GetOrientation(&orientationWords);

        CI3DMathEngine* math = AcquireThornMathEngine();
        Vector position;
        Vector positionResult;
        position = positionWords;
        math->TransformXform(positionResult, oldInverse, position);
        positionWords = positionResult;
        entity->InnerSetPos(&positionWords);

        if (!orient)
            continue;

        // The math engine is reacquired after InnerSetPos; the orientation
        // was captured before it.
        math = AcquireThornMathEngine();
        Matrix orientation;
        Matrix orientationResult;
        orientation = orientationWords;
        math->MulMatrix(orientationResult, oldInverse.rotation, orientation);
        orientationWords = orientationResult;
        entity->InnerSetOrient(&orientationWords);
    }
}

Genresult ThornScene::UserProp(int index, const char* key, char** out)
{
    if (!EntityExists(index))
        return GR_GENERIC;
    // The key is built only after the entity checks. The entity is looked up once, before the
    // key.
    char* value = EntityAt(index)->FindUserProp(key);
    if (value == nullptr)
        return GR_GENERIC;
    *out = value;
    return GR_OK;
}

Genresult ThornScene::SetUserProp(int index, const char* key, const char* value)
{
    if (!EntityExists(index))
        return GR_GENERIC;
    EntityAt(index)->SetUserProp(key, value);
    return GR_OK;
}

// Retail: 0x06f3a3f0
Genresult ThornScene::AddEntityFromDesc(const ThornEntitySnap* snap, int* outIndex)
{
    // Writes -1, constructs, binds axes, inserts, then writes the index and increments the
    // count.
    *outIndex = THORN_NO_ENTITY;
    // Throwing new; null for a type that is no entity kind.
    CThornEntity* entity = CreateThornEntity(snap->Type, snap);
    if (entity == nullptr)
        return GR_GENERIC;
    // Frame list append after construction, before bindings and map insert.
    RegisterFrameEntity(entity);
    BindEntitySceneAxes(entity);
    // Unique signed-key insert; on a collision the old entity stays and the
    // new one leaks.
    m_Entities.insert(std::make_pair(m_EntityCount, entity));
    *outIndex = m_EntityCount;
    m_EntityCount = (int)((unsigned int)m_EntityCount + 1);
    if (m_PlaybackState == THORN_PLAYBACK_EMPTY)
        m_PlaybackState = THORN_PLAYBACK_LOADED;
    return GR_OK;
}

// Retail: 0x06f3a7e0
Genresult ThornScene::RemoveEntityAt(int index)
{
    // Erases the events that reference the entity, destroys it, erases the map entry.
    // m_EntityCount is not decremented.
    if (!EntityExists(index))
        return GR_GENERIC;
    // The node found here is kept through all event/unbind callbacks.
    std::map<int, CThornEntity*>::iterator entry = m_Entities.find(index);
    for (std::size_t masterIndex = 0; masterIndex < m_Master.size();)
    {
        const CThornEvent* event = m_Master[masterIndex];
        if (event->GetPrimaryIndex() == index || event->GetSecondaryIndex() == index)
            EraseMasterEventAt(masterIndex);
        else
            ++masterIndex;
    }
    m_FrameEntities.remove(entry->second);
    // The entity's unbind before the destructor and map erase.
    entry->second->UnbindControls();
    DestroyEntity(entry->second);
    m_Entities.erase(entry);
    return GR_OK;
}

// Retail: 0x06f38bd0
Genresult ThornScene::UpdateEntityFromDesc(int index, const ThornEntitySnap* desc)
{
    // Lookup, then the entity's ApplyDesc.
    if (!EntityExists(index))
        return GR_GENERIC;
    EntityAt(index)->ApplyDesc(desc);
    return GR_OK;
}

// Retail: 0x06f39b50
Genresult ThornScene::AddEventFromDesc(const ThornEventDesc* desc, int* outID)
{
    // *outID = -1; the primary must exist; the secondary too, unless it is < 0 and the type
    // allows that.
    *outID = THORN_NO_EVENT_ID;
    const int primary = ReadEventWord(desc, offsetof(ThornEventDesc, PrimaryIndex));
    if (!EntityExists(primary))
        return GR_GENERIC;
    const int secondary = ReadEventWord(desc, offsetof(ThornEventDesc, SecondaryIndex));
    if (secondary < 0)
    {
        if (!EventAllowsMissingSecondary(ReadEventWord(desc, offsetof(ThornEventDesc, Type))))
            return GR_GENERIC;
    }
    else if (!EntityExists(secondary))
        return GR_GENERIC;

    // The type is reread after validation. An unknown type returns success
    // with *outID still -1.
    CThornEvent* event = CreateThornEvent(ReadEventWord(desc, offsetof(ThornEventDesc, Type)), desc);
    if (event == nullptr)
        return GR_OK;

    BindEventSceneAxes(event);
    // Insert after equal start times (unsigned compare). A failed insert throws std::bad_alloc
    // and leaks the event.
    const unsigned int startKey = (unsigned int)event->GetStartTimeMs();
    std::size_t position = 0;
    while (position < m_Master.size() &&
           (unsigned int)m_Master[position]->GetStartTimeMs() <= startKey)
        ++position;
    m_Master.insert(m_Master.begin() + position, event);
    *outID = event->GetUniqueID();
    return GR_OK;
}

// The entities are counted by ordinal; the event names the monitor and the camera by their
// ordinals.
void ThornScene::AddDefaultSetCamera()
{
    int monitorCount = 0;
    int cameraCount = 0;
    int monitorIndex = 0;
    int cameraIndex = 0;
    for (unsigned long index = 0; index < EntityCount(); ++index)
    {
        const CThornEntity* entity = EntityAt(EntityHandle((int)index));
        if (entity->GetType() == THORN_ENTITY_MONITOR)
        {
            ++monitorCount;
            monitorIndex = (int)index;
        }
        else if (entity->GetType() == THORN_ENTITY_CAMERA)
        {
            ++cameraCount;
            cameraIndex = (int)index;
        }
    }
    if (monitorCount != 1 || cameraCount != 1 || HasEventType(THORN_TYPE_SET_CAMERA))
        return;

    ThornEventDesc desc = {};
    desc.Type = THORN_TYPE_SET_CAMERA;
    desc.UniqueID = THORN_NO_EVENT_ID;
    desc.PrimaryIndex = monitorIndex;
    desc.SecondaryIndex = cameraIndex;
    int eventID;
    AddEventFromDesc(&desc, &eventID);
}

// Retail: 0x06f3a330
Genresult ThornScene::RemoveEventByID(int id)
{
    // Linear search on the unique ID, then EraseMasterEventAt.
    for (std::size_t masterIndex = 0; masterIndex < m_Master.size(); ++masterIndex)
    {
        if (m_Master[masterIndex]->GetUniqueID() != id)
            continue;
        EraseMasterEventAt(masterIndex);
        return GR_OK;
    }
    return GR_GENERIC;
}

ThornEventDesc* ThornScene::EventDescByIndex(int index)
{
    if (index < 0 || (std::size_t)index >= m_Master.size())
        return nullptr;
    return m_Master[index]->GetDesc();
}

ThornEventDesc* ThornScene::EventDescByID(int id)
{
    for (CThornEvent* event : m_Master)
    {
        if (event->GetUniqueID() == id)
            return event->GetDesc();
    }
    return nullptr;
}

bool ThornScene::HasEventType(int type) const
{
    for (const CThornEvent* event : m_Master)
    {
        if (event->GetType() == type)
            return true;
    }
    return false;
}

void ThornScene::RebuildPending()
{
    // PENDING becomes a copy of MASTER in MASTER's order.
    m_Pending = m_Master;
}

void ThornScene::StopAll()
{
    // STOPLIST is cleared before any Stop callback. Each event leaves ACTIVE after its Stop;
    // the size is read again after each Stop.
    m_StopTimes.clear();
    while (!m_Active.empty())
    {
        m_Active.front()->Stop(*this);
        m_Active.erase(m_Active.begin());
    }
}

void ThornScene::DrainTimedStops(const CThornEvent* event, std::set<int>* updatedTimes)
{
    std::list<float>::iterator stop = m_StopTimes.begin();
    // The event's unsigned start is reread on each iteration.
    while (stop != m_StopTimes.end())
    {
        if (!((double)(*stop) <
              (double)(unsigned int)event->GetStartTimeMs()))
            break;
        UpdateActive((int)(unsigned int)(
            (long long)(*stop)));
        // The same node is read again after the callbacks.
        updatedTimes->insert((int)(unsigned int)(
            (long long)(*stop)));
        stop = m_StopTimes.erase(stop);
    }
}

void ThornScene::DrainTimedStops(int timeMs)
{
    std::list<float>::iterator stop = m_StopTimes.begin();
    if (stop != m_StopTimes.end())
    {
        // Tick rounds its signed clock to float once before draining.
        const float roundedTime = (float)timeMs;
        do
        {
            if (!(*stop < roundedTime))
                break;
            UpdateActive((int)(unsigned int)(
                (long long)(*stop)));
            // The node is erased only after UpdateActive.
            stop = m_StopTimes.erase(stop);
        } while (stop != m_StopTimes.end());
    }
}

// Advance active events to each distinct start time before starting the next group.
// Each Start receives the end of the frame, even for an earlier start time.
// Retail: 0x06f3a960
void ThornScene::DispatchWindow(int oldTime, int newTime)
{
    // Selects an inclusive unsigned start-time window; the prefix before it is not erased.
    std::size_t takeFrom = 0;
    while (takeFrom < m_Pending.size() &&
           (unsigned int)m_Pending[takeFrom]->GetStartTimeMs() < (unsigned int)oldTime)
        ++takeFrom;
    if (takeFrom >= m_Pending.size() ||
        (unsigned int)m_Pending[takeFrom]->GetStartTimeMs() > (unsigned int)newTime)
        return;
    std::size_t takeTo = takeFrom;
    while (takeTo < m_Pending.size() &&
           (unsigned int)m_Pending[takeTo]->GetStartTimeMs() <= (unsigned int)newTime)
        ++takeTo;

    // The set records start times already updated.
    std::set<int> updatedTimes;
    for (std::size_t pendingIndex = takeFrom; pendingIndex != takeTo; ++pendingIndex)
    {
        CThornEvent* event = m_Pending[pendingIndex];
        // The primary is only looked up, so a missing primary adds no registry entry. The event
        // is skipped.
        const std::map<int, CThornEntity*>::iterator primary =
            m_Entities.find(event->GetPrimaryIndex());
        if (primary == m_Entities.end() || primary->second == nullptr)
            continue;

        DrainTimedStops(event, &updatedTimes);
        if (updatedTimes.find(event->GetStartTimeMs()) == updatedTimes.end())
        {
            UpdateActive(event->GetStartTimeMs());
            updatedTimes.insert(event->GetStartTimeMs());
        }

        if (event->Start(*this, m_ClockAfterDt))
        {
            // Into ACTIVE before the end time is read.
            m_Active.push_back(event);
            if (event->GetEndTimeMs() >= 0)
            {
                // One stop entry per time: equal entries are replaced, then STOPLIST is sorted.
                const float stopTime = (float)event->GetEndTimeMs();
                m_StopTimes.remove(stopTime);
                m_StopTimes.push_back(stopTime);
                m_StopTimes.sort();
            }
        }
        // Rebuilt after every event with a live primary, even a failed Start.
        RebuildActiveGroups();
    }
    // The window's events leave PENDING, started or not; the events before it stay.
    m_Pending.erase(m_Pending.begin() + takeFrom, m_Pending.begin() + takeTo);
}

// Mark the primary before following secondary references so cycles terminate.
void ThornScene::EmitActiveGroup(std::map<int, ActiveGroup>& groups,
                                 std::map<int, ActiveGroup>::iterator group)
{
    // Visited is per group and set before sorting.
    if (group->second.Visited)
        return;
    group->second.Visited = true;
    std::vector<CThornEvent*>& events = group->second.Events;
    Vc6Sort::Sort(events.data(), events.data() + events.size(), ActiveEventTypePrecedes());

    // Groups an event depends on (its secondary) go first. A visited group returns at once, so
    // the recursion never changes this group's list.
    for (CThornEvent* event : events)
    {
        if (event->GetSecondaryIndex() != THORN_NO_ENTITY)
        {
            std::map<int, ActiveGroup>::iterator dependency =
                groups.lower_bound(event->GetSecondaryIndex());
            if (dependency != groups.end() && event->GetSecondaryIndex() >= dependency->first)
                EmitActiveGroup(groups, dependency);
        }
        m_Active.push_back(event);
    }
}

// Retail: 0x06f3aa00
void ThornScene::RebuildActiveGroups()
{
    // ACTIVE regrouped by primary, put back in dependency order.
    std::map<int, ActiveGroup> groups;
    for (CThornEvent* event : m_Active)
        groups[event->GetPrimaryIndex()].Events.push_back(event);
    // ACTIVE is cleared only after all groups are collected.
    m_Active.clear();
    for (std::map<int, ActiveGroup>::iterator group = groups.begin();
         group != groups.end(); ++group)
        EmitActiveGroup(groups, group);
}

// Retail: 0x06f3b330
void ThornScene::FrameUpdateEntities(int timeMs)
{
    // By the descriptor's entity type: COMPOUND / DEFORMABLE advance the compound control,
    // SUB_SCENE ticks its IScriptControl, PSYS ticks the particle control, with
    // dt = time - clock; then clock = time. An entity of another kind than its type has none of
    // these controls. The next node is read after each callback, so appends stay visible.
    std::list<CThornEntity*>::iterator frameIt = m_FrameEntities.begin();
    while (frameIt != m_FrameEntities.end())
    {
        CThornEntity* entity = *frameIt;
        const int dt = (int)((unsigned int)timeMs - (unsigned int)m_ClockMs);
        const int type = entity->GetType();
        if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
        {
            const CThornCompoundEntity* compound = dynamic_cast<CThornCompoundEntity*>(entity);
            if (compound != nullptr && compound->GetCompoundControl() != nullptr)
                compound->GetCompoundControl()->AdvanceTime(dt);
        }
        else if (type == THORN_ENTITY_SUB_SCENE)
        {
            const CThornSceneEntity* subScene = dynamic_cast<CThornSceneEntity*>(entity);
            if (subScene != nullptr && subScene->GetScriptControl() != nullptr)
                subScene->GetScriptControl()->Tick(dt);
        }
        else if (type == THORN_ENTITY_PSYS)
        {
            const CThornPsysEntity* psys = dynamic_cast<CThornPsysEntity*>(entity);
            if (psys != nullptr && psys->GetPsysControl() != nullptr)
                psys->GetPsysControl()->Tick(dt);
        }
        ++frameIt;
    }
    m_ClockMs = timeMs;
}

void ThornScene::UpdateActive(int timeMs)
{
    FrameUpdateEntities(timeMs);
    // The size is read again after each StillRunning and Stop.
    for (std::size_t activeIndex = 0; activeIndex < m_Active.size();)
    {
        if (m_Active[activeIndex]->StillRunning(timeMs, *this))
        {
            ++activeIndex;
            continue;
        }
        // The slot is read again after StillRunning.
        m_Active[activeIndex]->Stop(*this);
        m_Active.erase(m_Active.begin() + activeIndex);
    }
}

// Start includes the first tick. Resuming a paused scene keeps its pending events.
// Retail: 0x06f39460
Genresult ThornScene::StartPlayback(int dtMs)
{
    const int state = m_PlaybackState;
    if (state == THORN_PLAYBACK_LOADED || state == THORN_PLAYBACK_RESET ||
        state == THORN_PLAYBACK_DONE)
    {
        m_ClockMs = 0;
        RebuildPending();
    }
    else if (state == THORN_PLAYBACK_LOOP)
    {
        RebuildPending();
    }
    else if (state == THORN_PLAYBACK_PAUSED)
    {
        m_PlaybackState = THORN_PLAYBACK_PLAY;
        Tick(dtMs);
        return GR_OK;
    }

    if (m_Loop)
    {
        const int delta = (int)((unsigned int)dtMs -
                                           (unsigned int)m_LoopCarryMs);
        m_PlaybackState = THORN_PLAYBACK_LOOP;
        Tick(delta);
        return GR_OK;
    }
    m_PlaybackState = THORN_PLAYBACK_PLAY;
    Tick(dtMs);
    return GR_OK;
}

Genresult ThornScene::StopPlayback()
{
    m_ClockMs = 0;
    RebuildPending();
    if (m_PlaybackState == THORN_PLAYBACK_LOOP)
        m_LoopCarryMs = 0;
    StopAll();
    m_PlaybackState = THORN_PLAYBACK_RESET;
    return GR_OK;
}

// Retail: 0x06f397f0
Genresult ThornScene::PausePlayback()
{
    // THORN_PLAYBACK_PLAY or THORN_PLAYBACK_LOOP becomes THORN_PLAYBACK_PAUSED and the result
    // is 0; otherwise -1. No Stop, clock untouched; TickPlayback still ticks a paused script.
    if (m_PlaybackState == THORN_PLAYBACK_PLAY || m_PlaybackState == THORN_PLAYBACK_LOOP)
    {
        m_PlaybackState = THORN_PLAYBACK_PAUSED;
        return GR_OK;
    }
    return GR_GENERIC;
}

// A backward step replays from zero. Even a paused scene advances on an explicit tick.
// Playback ends only after the clock passes the duration.
Genresult ThornScene::Tick(int dtMs)
{
    const int oldTime = m_ClockMs;
    int newTime = (int)((unsigned int)oldTime +
                                   (unsigned int)dtMs);

    if (dtMs < 0)
    {
        if (newTime < 0)
            newTime = 0;
        StopAll();
        m_ClockMs = 0;
        RebuildPending();
    }
    // The clock is read after the reset; m_ClockAfterDt is set even when the
    // unsigned backwards test exits.
    const int windowOld = m_ClockMs;
    m_ClockAfterDt = newTime;
    if ((unsigned int)newTime < (unsigned int)windowOld)
    {
        return GR_OK;
    }

    const int state = m_PlaybackState;
    if (state != THORN_PLAYBACK_PAUSED && state != THORN_PLAYBACK_PLAY &&
        state != THORN_PLAYBACK_LOOP)
        return GR_OK;

    DispatchWindow(windowOld, newTime);

    DrainTimedStops(newTime);

    UpdateActive(newTime);

    if (m_ClockMs != 0)
        FrameUpdateEntities(m_ClockMs);

    if ((unsigned int)newTime <= (unsigned int)m_DurationMs)
        return GR_OK;

    if (m_Loop)
    {
        StopPlayback();
        const int carry = m_ClockMs;
        m_LoopCarryMs = carry;
        StartPlayback(carry);
        return GR_OK;
    }
    StopAll();
    m_PlaybackState = THORN_PLAYBACK_DONE;
    return GR_OK;
}


// The table follows the THORN_TYPE_* numbers. The original's table lists entries 6..12 in
// another order (6 START_SPATIAL_PROPERTY_ANIM, 7 START_IK, 8 START_PATH_MOTION,
// 9 ATTACH_ENTITY, 10 CONNECT_ENTITY, 11 START_MOTION, 12 USER), so those types log the wrong
// name there.
// Retail: 0x06f27bf0
const char* ThornEventTypeDebugName(unsigned int type)
{
    static const char* const names[] = {
        "UNDEFINED",
        "USER_EVENT",
        "SET_MONITOR",
        "START_SOUND",
        "START_LIGHT_PROPERTY_ANIM",
        "START_CAMERA_PROPERTY_ANIM",
        "START_PATH_MOTION",
        "START_SPATIAL_PROPERTY_ANIM",
        "ATTACH_ENTITY",
        "CONNECT_ENTITY",
        "START_MOTION",
        "START_IK",
        "START_SUB_SCENE",
        "START_PSYS",
        "START_PSYS_PROPERTY_ANIM",
        "START_AUDIO_PROPERTY_ANIM",
        "START_FOG_PROPERTY_ANIM",
        "START_REVERB_PROP_ANIM",
        "START_FLR_HEIGHT_ANIM",
        "SUBTITLE",
    };
    if (type > (unsigned int)THORN_EVENT_TYPE_MAX)
        return "<out of range>";
    return names[type];
}
