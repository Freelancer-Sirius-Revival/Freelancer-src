// The Thorn scene: the lists of entities and events, the user properties and the playback that
// starts, updates and stops the events. ThornSceneSave.cpp has the save. See docs/re/thorn.md.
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
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

#include "ThornSceneInternal.h"
#include "X86Math/X86Math.h"

// Helpers local to this file.
namespace
{
    // Orders the active events of one entity by type.
    // Retail: 0x06f400b0
    struct ActiveEventTypePrecedes
    {
        bool operator()(const CThornEvent* left, const CThornEvent* right) const
        {
            return left != nullptr && right != nullptr && left->GetType() < right->GetType();
        }
    };

    // Orders all events by start time.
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

// Every entity uses the axes of the scene. An entity created as SCENE sets them; the start values
// are Y and Z.
void ThornScene::BindEntitySceneAxes(CThornEntity* entity)
{
    const CThornSceneEntity* sceneEntity = dynamic_cast<const CThornSceneEntity*>(entity);
    if (sceneEntity != nullptr && !sceneEntity->IsSubScene())
    {
        m_SceneUpAxis = entity->GetSnap().Scene.UpAxis;
        m_SceneFrontAxis = entity->GetSnap().Scene.FrontAxis;
    }
    entity->BindSceneFrame(&m_SceneForwardCsys, &m_SceneUpAxis, &m_SceneFrontAxis);
}

// The kind is the one the entity was created as.
void ThornScene::RegisterFrameEntity(CThornEntity* entity)
{
    if (entity->IsFrameEntity())
        m_FrameEntities.push_back(entity);
}

void ThornScene::BindEventSceneAxes(CThornEvent* event)
{
    event->BindSceneAxes(&m_SceneForwardCsys, &m_SceneUpAxis, &m_SceneFrontAxis);
}

ThornScene::~ThornScene() noexcept(false)
{
    Clear();
}

// Retail: 0x06f37f70
void ThornScene::Clear()
{
    StopAll();
    m_FrameEntities.clear();
    // The pending list borrows the events, so it is emptied first.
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
    // The clock keeps its value.
    m_PlaybackState = THORN_PLAYBACK_EMPTY;
}

// One more than the highest index; indices of removed entities are not used again.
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
    delete entity;
}

bool ThornScene::EventAllowsMissingSecondary(int type)
{
    if (type == THORN_TYPE_SET_CAMERA || type == THORN_TYPE_PATH_ANIM ||
        type == THORN_TYPE_ATTACH_ENTITY || type == THORN_TYPE_CONNECT_HARDPOINTS ||
        type == THORN_TYPE_START_IK)
        return false;
    return true;
}

// Retail: 0x06f3a240
void ThornScene::EraseMasterEventAt(std::size_t masterIndex)
{
    CThornEvent* event = m_Master[masterIndex];
    m_Master.erase(m_Master.begin() + masterIndex);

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

    const std::vector<CThornEvent*>::iterator pending =
        std::find(m_Pending.begin(), m_Pending.end(), event);
    if (pending != m_Pending.end())
        m_Pending.erase(pending);
    delete event;
}

void ThornScene::FinalizeLoad(int durationMs)
{
    m_DurationMs = durationMs;
    Vc6Sort::Sort(m_Master.data(), m_Master.data() + m_Master.size(), MasterEventPrecedes());
}

CThornEntity** ThornScene::FindEntityEntry(int index)
{
    // The pointer stays valid until the entity is removed.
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
    if (!EntityExists(index))
        return 0;
    return (unsigned long)EntityAt(index)->GetUserProps().size();
}

const char* ThornScene::UserPropKey(int index, int n) const
{
    if (!EntityExists(index))
        return nullptr;
    return NthSortedUserPropKey(EntityAt(index), n);
}

// Retail: 0x06f38950
Genresult ThornScene::GetEntityPos(int index, Vector* outVec3)
{
    if (!EntityExists(index))
        return GR_GENERIC;
    // The pose from the descriptor, in world space, not the current one.
    CThornEntity* entity = EntityAt(index);
    *outVec3 = entity->GetLoadPos();
    const ThornCsys* parent = entity->GetParentCsys();
    if (parent == nullptr)
        return GR_OK;

    *outVec3 = TransformPoint(*parent, *outVec3);
    return GR_OK;
}

// Retail: 0x06f38a80
Genresult ThornScene::GetEntityOrient(int index, Matrix* outMat9)
{
    if (!EntityExists(index))
        return GR_GENERIC;
    // The pose from the descriptor, in world space, not the current one.
    CThornEntity* entity = EntityAt(index);
    *outMat9 = entity->GetLoadOrient();
    const ThornCsys* parent = entity->GetParentCsys();
    if (parent == nullptr)
        return GR_OK;

    *outMat9 = MultiplyMatrices(parent->rotation, *outMat9);
    return GR_OK;
}

// Retail: 0x06f392a0
Genresult ThornScene::Attach(int index, IDAComponent* engineObj)
{
    // The object is not kept, only its controls. It must not be null.
    CThornEntity* entity = EntityAt(index);
    if (entity == nullptr)
        return GR_GENERIC;

    return entity->BindControls(engineObj) ? GR_OK : GR_GENERIC;
}

Genresult ThornScene::Detach(int index)
{
    CThornEntity* entity = EntityAt(index);
    if (entity == nullptr)
        return GR_GENERIC;
    entity->UnbindControls();
    return GR_OK;
}


// The poses are made relative with the old frame; the setters then apply the new one.
void ThornScene::PushBoundGeoFromScene(const Transform& oldInverse, bool orient)
{
    for (std::map<int, CThornEntity*>::iterator entry = m_Entities.begin();
         entry != m_Entities.end(); ++entry)
    {
        CThornEntity* entity = entry->second;
        if (entity == nullptr || entity->GetGeoControl() == nullptr)
            continue;
        Vector positionWords;
        Matrix orientationWords;
        entity->GetGeoControl()->GetPosition(&positionWords);
        if (orient)
            entity->GetGeoControl()->GetOrientation(&orientationWords);

        positionWords = TransformPoint(oldInverse, positionWords);
        entity->InnerSetPos(&positionWords);

        if (!orient)
            continue;

        orientationWords = MultiplyMatrices(oldInverse.rotation, orientationWords);
        entity->InnerSetOrient(&orientationWords);
    }
}

Genresult ThornScene::UserProp(int index, const char* key, char** out)
{
    if (!EntityExists(index))
        return GR_GENERIC;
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
    *outIndex = THORN_NO_ENTITY;
    // Null for a type that is not an entity kind.
    CThornEntity* entity = CreateThornEntity(snap->Type, snap);
    if (entity == nullptr)
        return GR_GENERIC;
    RegisterFrameEntity(entity);
    BindEntitySceneAxes(entity);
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
    // The events of the entity are removed too. The index is not used again.
    if (!EntityExists(index))
        return GR_GENERIC;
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
    entry->second->UnbindControls();
    DestroyEntity(entry->second);
    m_Entities.erase(entry);
    return GR_OK;
}

// Retail: 0x06f38bd0
Genresult ThornScene::UpdateEntityFromDesc(int index, const ThornEntitySnap* desc)
{
    if (!EntityExists(index))
        return GR_GENERIC;
    EntityAt(index)->ApplyDesc(desc);
    return GR_OK;
}

// Retail: 0x06f39b50
Genresult ThornScene::AddEventFromDesc(const ThornEventDesc* desc, int* outID)
{
    // Some event types also need a secondary entity.
    *outID = THORN_NO_EVENT_ID;
    const int primary = desc->PrimaryIndex;
    if (!EntityExists(primary))
        return GR_GENERIC;
    const int secondary = desc->SecondaryIndex;
    if (secondary < 0)
    {
        if (!EventAllowsMissingSecondary(desc->Type))
            return GR_GENERIC;
    }
    else if (!EntityExists(secondary))
        return GR_GENERIC;

    // An unknown type is no error, but *outID stays THORN_NO_EVENT_ID.
    CThornEvent* event = CreateThornEvent(desc->Type, desc);
    if (event == nullptr)
        return GR_OK;

    BindEventSceneAxes(event);
    // Events with the same start time stay in the order in which they were added.
    const unsigned int startKey = (unsigned int)event->GetStartTimeMs();
    std::size_t position = 0;
    while (position < m_Master.size() &&
           (unsigned int)m_Master[position]->GetStartTimeMs() <= startKey)
        ++position;
    m_Master.insert(m_Master.begin() + position, event);
    *outID = event->GetUniqueID();
    return GR_OK;
}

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
    m_Pending = m_Master;
}

void ThornScene::StopAll()
{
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
    while (stop != m_StopTimes.end())
    {
        if (!((double)(*stop) <
              (double)(unsigned int)event->GetStartTimeMs()))
            break;
        UpdateActive((int)(unsigned int)(
            (long long)(*stop)));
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
        const float roundedTime = (float)timeMs;
        do
        {
            if (!(*stop < roundedTime))
                break;
            UpdateActive((int)(unsigned int)(
                (long long)(*stop)));
            stop = m_StopTimes.erase(stop);
        } while (stop != m_StopTimes.end());
    }
}

// Before events of a later time start, the active events are updated to that time. Every Start
// receives the end of the frame.
// Retail: 0x06f3a960
void ThornScene::DispatchWindow(int oldTime, int newTime)
{
    // Finds the events from oldTime to newTime, both included. Earlier ones stay in the list.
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

    // The start times to which the active events are already updated.
    std::set<int> updatedTimes;
    for (std::size_t pendingIndex = takeFrom; pendingIndex != takeTo; ++pendingIndex)
    {
        CThornEvent* event = m_Pending[pendingIndex];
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
            m_Active.push_back(event);
            if (event->GetEndTimeMs() >= 0)
            {
                const float stopTime = (float)event->GetEndTimeMs();
                m_StopTimes.remove(stopTime);
                m_StopTimes.push_back(stopTime);
                m_StopTimes.sort();
            }
        }
        RebuildActiveGroups();
    }
    m_Pending.erase(m_Pending.begin() + takeFrom, m_Pending.begin() + takeTo);
}

// An event that uses another entity comes after the events of that entity.
void ThornScene::EmitActiveGroup(std::map<int, ActiveGroup>& groups,
                                 std::map<int, ActiveGroup>::iterator group)
{
    // Set before the recursion, so that a cycle ends.
    if (group->second.Visited)
        return;
    group->second.Visited = true;
    std::vector<CThornEvent*>& events = group->second.Events;
    Vc6Sort::Sort(events.data(), events.data() + events.size(), ActiveEventTypePrecedes());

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
    std::map<int, ActiveGroup> groups;
    for (CThornEvent* event : m_Active)
        groups[event->GetPrimaryIndex()].Events.push_back(event);
    m_Active.clear();
    for (std::map<int, ActiveGroup>::iterator group = groups.begin();
         group != groups.end(); ++group)
        EmitActiveGroup(groups, group);
}

// Retail: 0x06f3b330
void ThornScene::FrameUpdateEntities(int timeMs)
{
    // Entities with a control of their own get the elapsed time. A control can add entities to the
    // list during the call.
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
    for (std::size_t activeIndex = 0; activeIndex < m_Active.size();)
    {
        if (m_Active[activeIndex]->StillRunning(timeMs, *this))
        {
            ++activeIndex;
            continue;
        }
        m_Active[activeIndex]->Stop(*this);
        m_Active.erase(m_Active.begin() + activeIndex);
    }
}

// Includes the first tick. A paused scene keeps its pending events.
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
    // TickPlayback still advances a paused script.
    if (m_PlaybackState == THORN_PLAYBACK_PLAY || m_PlaybackState == THORN_PLAYBACK_LOOP)
    {
        m_PlaybackState = THORN_PLAYBACK_PAUSED;
        return GR_OK;
    }
    return GR_GENERIC;
}

// Going back in time replays the script from the start. A paused scene advances too. Playback ends
// when the clock is past the duration.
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


// Indexed by THORN_TYPE_*.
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
