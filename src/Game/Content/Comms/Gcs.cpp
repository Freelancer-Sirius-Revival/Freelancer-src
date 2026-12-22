// The radio chatter of NPCs declared in Gcs.h: the events, the conversation manager, the
// handlers and the rules when a comm may be spoken. The lines are in GcsLines.cpp, the
// conversations in GcsConversations.cpp.
//
// Retail: Content.dll.

#include "Gcs.h"
#include "GcsInternal.h"

#include "Bases/BaseDB.h"
#include "NPCs/ContentShipBase.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "NPCs/ContentNpcShip.h"
#include "RandomMissions/RandomMissionOffer.h"
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/GameObjectEvents.h"
#include "Common/DecompExtended.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

// Helpers local to this file.
namespace
{
    // The last comms of each category, newest first.
    std::map<GcsEventType, std::list<GcsRecentComm>> s_GcsRecentComms;
    std::map<GcsEventType, float> s_GcsCategoryIntervals;
    std::map<GcsEventType, float> s_GcsCategoryChances;
    // The categories open to listeners that are not SpacePop ships.
    std::map<GcsEventType, bool> s_GcsListenerCategories;
    // The categories open to speakers that are not SpacePop ships.
    std::map<GcsEventType, bool> s_GcsSpeakerCategories;

    unsigned int const GCS_DOCK_HAIL_TIMER_ID = g_ContentNextUniqueID++;

    // A ship that a station hailed is not hailed again for this many seconds.
    constexpr float DOCK_HAIL_REPEAT_SECONDS = 30.0f;
    // The hail range of a station or capital ship.
    constexpr float DOCK_HAIL_RANGE = 2500.0f;

    // Two comms of a category within this squared distance (10 km) share the category's
    // interval.
    constexpr double RECENT_COMM_RANGE_SQUARED = 100000000.0;
    constexpr std::size_t MAX_RECENT_COMMS_PER_CATEGORY = 10;

    // g_GcsHandlers owns the handlers.
    std::map<GcsHandlerType, CGcsHandler*> s_GcsHandlerMap;

    // The interval in seconds of a category without its own.
    double s_GcsDefaultInterval = 12.0;

    // False turns the radio traffic of NPCs off.
    bool s_NpcChatter = true;

    const DecompExtended::Key GCS_KEYS[] = {
        DecompExtended::Bool("Comm", "npc_chatter", &s_NpcChatter, true, DecompExtended::SIDE_SERVER,
                           "Enable NPC radio traffic in space, including "
                           "combat, docking and mission calls. "
                           "Disable to silence these conversations."),
    };

    DecompExtended::Registration s_GcsKeysRegistration(GCS_KEYS);
} // namespace

CGcsConversationManager g_GcsConversations;
CGcsConversationManager* g_GcsConversationManager = nullptr;
CGcsHandlerSet g_GcsHandlers;

// Retail: 0x06ee9e10
GcsEventType CGcsDockHailEvent::GetType() const
{
    return GCS_EVENT_DOCK_HAIL;
}

// Retail: 0x06ee9660
GcsEventType CGcsDockGrantedEvent::GetType() const
{
    return GCS_EVENT_DOCK_GRANTED;
}

// Retail: 0x06f5e540
GcsEventType CGcsLaunchEvent::GetType() const
{
    return GCS_EVENT_LAUNCH;
}

// Retail: 0x06ee99a0
GcsEventType CGcsPlayerObjectEvent::GetType() const
{
    return GCS_EVENT_PLAYER_HAIL;
}

// Retail: 0x06eea860
GcsEventType CGcsCombatEvent::GetType() const
{
    return Type;
}

// Retail: 0x06f33f80
GcsEventType CGcsScanEvent::GetType() const
{
    return Type;
}

// Retail: 0x06eea870
GcsEventType CGcsFidgetEvent::GetType() const
{
    return GCS_EVENT_FIDGET;
}

CGcsConversationManagerInstance::CGcsConversationManagerInstance()
{
    g_GcsConversationManager = static_cast<CGcsConversationManager*>(this);
}

// Retail: 0x06eec4d0
CGcsConversationManagerInstance::~CGcsConversationManagerInstance()
{
    g_GcsConversationManager = nullptr;
}

// Retail: 0x06ee8a70
CGcsConversationManager::CGcsConversationManager()
{
}

// Retail: 0x06ee8af0
CGcsConversationManager::~CGcsConversationManager()
{
    std::list<CGcsConversation*>::iterator it = m_Conversations.begin();
    while (it != m_Conversations.end())
    {
        if (*it != nullptr)
            delete *it;
        it = m_Conversations.erase(it);
    }
}

// Update reports the line as finished after *delay seconds.
// Retail: 0x06ee91b0
void CGcsConversationManager::QueueMessage(unsigned int const* systemID, unsigned int const* speaker,
                                           unsigned int const* listener,
                                           unsigned int const* lastTextID, float const* delay)
{
    GcsDelayedMessage entry;
    entry.SystemID = *systemID;
    entry.Speaker = *speaker;
    entry.Listener = *listener;
    entry.LastTextID = *lastTextID;
    entry.Elapsed = 0.0f;
    entry.Delay = *delay;
    m_DelayedMessages.insert(m_DelayedMessages.end(), 1, entry);
}

// Starts a copy of a valid random mission conversation. The caller keeps the original.
// Retail: 0x06ee9140
bool CGcsConversationManager::Add(CRmConversationBase* conversation)
{
    if (!m_Enabled)
        return false;
    CRmConversationBase* const clone = conversation->Clone();
    if (!clone->IsValid())
    {
        delete clone;
        return false;
    }
    clone->Start();
    m_Conversations.push_back(clone);
    return true;
}

// Retail: 0x06ee8bd0
void CGcsConversationManager::OnMessage(pub::Controller::CommCompleteMessage const* done)
{
    if (!m_Enabled)
        return;
    for (std::list<CGcsConversation*>::iterator it = m_Conversations.begin();
         it != m_Conversations.end(); ++it)
    {
        if (!(*it)->OnMessage(done))
            continue;
        if ((*it)->IsFinished())
        {
            if (*it != nullptr)
                delete *it;
            m_Conversations.erase(it);
        }
        return;
    }
}

// The messages are removed before they are sent, because an answer can queue another line.
// Retail: 0x06ee8c50
void CGcsConversationManager::Update(float deltaTime)
{
    if (pub::SinglePlayer())
        return;

    std::vector<pub::Controller::CommCompleteMessage> due;
    std::vector<GcsDelayedMessage>::iterator it = m_DelayedMessages.begin();
    while (it != m_DelayedMessages.end())
    {
        double const sum = (double)deltaTime + (double)it->Elapsed;
        it->Elapsed = (float)sum;
        if (sum < (double)it->Delay)
        {
            ++it;
            continue;
        }
        pub::Controller::CommCompleteMessage message;
        message.ListenerID = it->Listener;
        message.SystemID = it->SystemID;
        message.SpeakerID = it->Speaker;
        message.LastTextID = it->LastTextID;
        message.Result = CommResult::SUCCESS;
        due.insert(due.end(), 1, message);
        it = m_DelayedMessages.erase(it);
    }

    for (pub::Controller::CommCompleteMessage const& completion : due)
        pub::Controller::_SendMessage(g_SpaceSupportControllerID, pub::Controller::Message::COMM_COMPLETE,
                                      &completion);
}

// Returns the seconds of the first line for a kill, which delays the explosion of the ship; 1
// for any other conversation and 0 when none starts.
// Retail: 0x06ee8d70
float CGcsConversationManager::QueueConversation(CGcsEvent const* event)
{
    if (!m_Enabled)
        return 0.0f;

    GcsEventType const type = event->GetType();
    CGcsConversation* conversation = nullptr;
    switch (type)
    {
    case GCS_EVENT_DOCK_HAIL:
    case GCS_EVENT_DOCK_GRANTED:
    case GCS_EVENT_LAUNCH:
    {
        // The dock hail and launch events record only the speaker.
        CGcsObjectEvent const* objectEvent = static_cast<CGcsObjectEvent const*>(event);
        if (!IsGcsCommAllowed(type, objectEvent->System, objectEvent->Speaker,
                              objectEvent->Listener))
            return 0.0f;
        RecordGcsComm(type, objectEvent->System, objectEvent->Speaker,
                      type == GCS_EVENT_DOCK_GRANTED ? objectEvent->Listener : 0);
        if (type == GCS_EVENT_LAUNCH)
        {
            conversation =
                new CGcsLaunchConversation(static_cast<CGcsLaunchEvent const*>(event));
        }
        else if (type == GCS_EVENT_DOCK_GRANTED)
        {
            conversation =
                new CGcsDockConversation(static_cast<CGcsDockGrantedEvent const*>(event));
        }
        else
        {
            conversation = new CGcsDockHailConversation(objectEvent);
        }
        break;
    }
    case GCS_EVENT_PLAYER_HAIL:
        conversation = new CGcsPlayerHailConversation(
            static_cast<CGcsPlayerObjectEvent const*>(event));
        break;
    case GCS_EVENT_DAMAGED:
    case GCS_EVENT_KILLED:
    case GCS_EVENT_IN_SIGHTS:
    case GCS_EVENT_ENGAGE:
    case GCS_EVENT_COMBAT_OVER:
    case GCS_EVENT_NO_ENGAGE:
    case GCS_EVENT_HELP:
    case GCS_EVENT_DRIFT:
    case GCS_EVENT_FLEE:
    case GCS_EVENT_FRIENDLY_FIRE:
    case GCS_EVENT_LEADER_CHANGED:
        // CGcsCombatHandler has already asked IsGcsCommAllowed.
        conversation =
            new CGcsCombatConversation(static_cast<CGcsCombatEvent const*>(event));
        break;
    case GCS_EVENT_SCAN_ANNOUNCE:
    case GCS_EVENT_SCAN_NOTHING_FOUND:
    case GCS_EVENT_SCAN_CONTRABAND:
    case GCS_EVENT_SCAN_JETTISONED:
    case GCS_EVENT_SCAN_RESPONSE:
    case GCS_EVENT_SCAN_HOSTILE:
    case GCS_EVENT_SCAN_UNUSED_17:
    case GCS_EVENT_SCAN_LOOT_TAKEN:
        conversation = new CGcsScanConversation(static_cast<CGcsScanEvent const*>(event));
        break;
    case GCS_EVENT_FIDGET:
        conversation = new CGcsFidgetConversation(static_cast<CGcsFidgetEvent const*>(event));
        break;
    default:
        return 0.0f;
    }

    if (!conversation->IsValid())
    {
        delete conversation;
        return 0.0f;
    }
    conversation->Start();
    m_Conversations.push_back(conversation);
    if (type == GCS_EVENT_KILLED)
    {
        return m_Conversations.back()->GetLines().front()->GetDuration();
    }
    return 1.0f;
}

// Creates each handler once; the handler set owns it.
// Retail: 0x06ee93f0
CGcsHandler* __cdecl GetGcsHandler(GcsHandlerType type)
{
    switch (type)
    {
    case GCS_HANDLER_DOCK_HAIL:
    case GCS_HANDLER_COMBAT:
    case GCS_HANDLER_FIDGET:
        break;
    default:
        return nullptr;
    }

    std::map<GcsHandlerType, CGcsHandler*>::iterator it = s_GcsHandlerMap.find(type);
    if (it != s_GcsHandlerMap.end())
        return it->second;

    CGcsHandler* handler = nullptr;
    if (type == GCS_HANDLER_FIDGET)
        handler = new CGcsFidgetHandler();
    else if (type == GCS_HANDLER_COMBAT)
        handler = new CGcsCombatHandler();
    else
        handler = new CGcsDockHailHandler();
    s_GcsHandlerMap.insert(std::make_pair(type, static_cast<CGcsHandler*>(nullptr)))
        .first->second = handler;
    return handler;
}

// Retail: 0x06ee9690
CGcsHandlerSet::~CGcsHandlerSet()
{
    while (!m_Handlers.empty())
    {
        if (m_Handlers.front() != nullptr)
            delete m_Handlers.front();
        m_Handlers.erase(m_Handlers.begin());
    }
}

// Retail: 0x06ee9900
void CGcsHandlerSet::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    if (messageID != pub::Controller::Message::HAIL)
    {
        for (CGcsHandler* handler : m_Handlers)
        {
            handler->HandleMessage(messageID, parms);
        }
        return;
    }

    pub::Controller::HailMessage const* hail =
        static_cast<pub::Controller::HailMessage const*>(parms);
    CGcsPlayerObjectEvent event;
    event.System = FindSystemInfo(&hail->SystemID);
    event.Player = FindContentPlayerStateByShip(&hail->ShipID);
    // The system id comes from the client and can be unknown.
    if (event.System == nullptr)
        return;
    event.Object = event.System->FindSpaceObj(hail->TargetID);
    if (event.Player != nullptr && event.Object != nullptr)
        g_GcsConversations.QueueConversation(&event);
}

// Retail: 0x06ee9740
void CGcsHandlerSet::AddHandler(GcsHandlerType type)
{
    // The handlers are shared by all SpaceSupport controllers of the process, so each is added
    // once.
    CGcsHandler* const handler = GetGcsHandler(type);
    if (std::find(m_Handlers.begin(), m_Handlers.end(), handler) != m_Handlers.end())
        return;
    m_Handlers.insert(m_Handlers.end(), 1, handler);
}

// Retail: 0x06ee9aa0
CGcsDockHailHandler::~CGcsDockHailHandler()
{
    unsigned int const allSystems = 0;
    OnSystemUnloaded(&allSystems);
}

// Retail: 0x06ea1450
GcsHandlerType CGcsDockHailHandler::GetType() const
{
    return GCS_HANDLER_DOCK_HAIL;
}

// A null *phantom stands for every phantom. Each timer removes the oldest entry, which can
// belong to another ship.
// Retail: 0x06ee9b70
void CGcsDockHailHandler::SuppressHail(unsigned int const* ship, void* const* phantom,
                                       int delay)
{
    m_RecentHails.push_back(std::make_pair(*phantom, *ship));
    pub::Controller::TimerExpired timer;
    timer.TimerID = GCS_DOCK_HAIL_TIMER_ID;
    timer.UserData = (unsigned int)reinterpret_cast<std::uintptr_t>(&m_RecentHails.back());
    pub::SetTimer(g_SpaceSupportControllerID, timer, (float)delay);
}

// Retail: 0x06ee9c10
void CGcsDockHailHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    using pub::Controller::Message;
    switch (messageID)
    {
    case Message::TIMER_EXPIRED:
    {
        pub::Controller::TimerExpired const* timer =
            static_cast<pub::Controller::TimerExpired const*>(parms);
        if (timer->TimerID == GCS_DOCK_HAIL_TIMER_ID && !m_RecentHails.empty())
            m_RecentHails.erase(m_RecentHails.begin());
        return;
    }
    case Message::SYSTEM_LOADED:
        OnSystemLoaded(static_cast<unsigned int const*>(parms));
        return;
    case Message::SYSTEM_UNLOADED:
        OnSystemUnloaded(static_cast<unsigned int const*>(parms));
        return;
    case Message::PHANTOM_ENTER:
        break;
    default:
        return;
    }

    pub::Controller::PhantomMessage const* touch =
        static_cast<pub::Controller::PhantomMessage const*>(parms);
    std::map<unsigned int, std::map<void*, unsigned int>>::iterator systemIt =
        m_Phantoms.find(touch->SystemID);
    if (systemIt == m_Phantoms.end())
        return;

    for (auto const& [phantom, objectID] : m_RecentHails)
    {
        if ((phantom == touch->Phantom || phantom == nullptr) && objectID == touch->ObjectID)
            return;
    }

    std::map<void*, unsigned int>::iterator phantomIt = systemIt->second.find(touch->Phantom);
    if (phantomIt == systemIt->second.end())
        return;

    m_RecentHails.push_back(std::make_pair(touch->Phantom, touch->ObjectID));
    pub::Controller::TimerExpired timer;
    timer.TimerID = GCS_DOCK_HAIL_TIMER_ID;
    timer.UserData = (unsigned int)reinterpret_cast<std::uintptr_t>(&m_RecentHails.back());
    pub::SetTimer(g_SpaceSupportControllerID, timer, DOCK_HAIL_REPEAT_SECONDS);

    // Only SpacePop ships that fly alone or lead a formation are hailed. The entry above is
    // made for every ship.
    CGcsDockHailEvent event;
    event.System = FindSystemInfo(&touch->SystemID);
    if (event.System == nullptr)
        return;
    CContentSpaceObj* const object = event.System->FindSpaceObj(touch->ObjectID);
    if (object == nullptr)
        return;
    CContentNpcShip* const ship = static_cast<CContentNpcShip*>(object);
    if (ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID)
        return;
    if (!ship->IsSpacePopShip())
        return;
    event.Speaker = phantomIt->second;
    event.Listener = touch->ObjectID;
    g_GcsConversations.QueueConversation(&event);
}

// The solar needs a docking base with a voice.
// Retail: 0x06ee9e20
void CGcsDockHailHandler::OnSystemLoaded(unsigned int const* systemID)
{
    unsigned int const MAX_HAIL_TARGETS = 64;
    unsigned int objects[MAX_HAIL_TARGETS];
    unsigned int count = 0;
    Vector center = {0.0f, 0.0f, 0.0f};
    pub::System::ScanObjects(*systemID, objects, MAX_HAIL_TARGETS, center, -1.0f,
                             OBJ_STATION | OBJ_CAPITAL, count);

    for (unsigned int index = 0; index < count; ++index)
    {
        unsigned int type = 0;
        pub::SpaceObj::GetType(objects[index], type);
        if ((type & (OBJ_STATION | OBJ_CAPITAL)) == 0 || (type & OBJ_PLANET) != 0)
            continue;
        unsigned int baseID = 0;
        pub::SpaceObj::GetDockingTarget(objects[index], baseID);
        CContentBase* const base = FindContentBaseInfo(&baseID);
        if (base == nullptr || !base->HasVoiceInfo())
            continue;

        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(objects[index], position, orientation);
        void* phantom = nullptr;
        pub::Phantom::Create(*systemID, DOCK_HAIL_RANGE, position, OBJ_SHIP_MASK, phantom);
        pub::Phantom::SetActive(phantom, true);

        m_Phantoms[*systemID].insert(std::make_pair(phantom, 0u)).first->second = objects[index];
    }
}

// System id 0 stands for every system.
// Retail: 0x06eea080
void CGcsDockHailHandler::OnSystemUnloaded(unsigned int const* systemID)
{
    if (*systemID != 0)
    {
        std::map<unsigned int, std::map<void*, unsigned int>>::iterator systemIt =
            m_Phantoms.find(*systemID);
        if (systemIt == m_Phantoms.end())
            return;
        std::map<void*, unsigned int>::iterator it = systemIt->second.begin();
        while (it != systemIt->second.end())
        {
            pub::Phantom::Destroy(it->first);
            it = systemIt->second.erase(it);
        }
        return;
    }

    std::map<unsigned int, std::map<void*, unsigned int>>::iterator systemIt = m_Phantoms.begin();
    while (systemIt != m_Phantoms.end())
    {
        std::map<void*, unsigned int>::iterator it = systemIt->second.begin();
        while (it != systemIt->second.end())
        {
            pub::Phantom::Destroy(it->first);
            it = systemIt->second.erase(it);
        }
        systemIt = m_Phantoms.erase(systemIt);
    }
}

// Helpers local to this file.
namespace
{
    // The comm of a kill is recorded after it has been queued, unlike other combat comms.
    void QueueKillReport(CSystemInfo* system, unsigned int allowA, unsigned int allowB,
                         unsigned int eventA, unsigned int eventB, float* outDuration)
    {
        if (!IsGcsCommAllowed(GCS_EVENT_KILLED, system, allowA, allowB))
            return;
        CGcsCombatEvent event;
        event.System = system;
        event.ObjectA = eventA;
        event.ObjectB = eventB;
        event.Type = GCS_EVENT_KILLED;
        float const duration = g_GcsConversations.QueueConversation(&event);
        if (outDuration != nullptr)
            *outDuration = duration;
        RecordGcsComm(GCS_EVENT_KILLED, system, allowA, allowB);
    }

    void QueueCombatStateReport(pub::Controller::CombatStateMessage const* msg)
    {
        CSystemInfo* const system = FindSystemInfo(&msg->SystemID);
        switch (msg->Type)
        {
        case pub::AI::CContentCallback::CSN_ENGAGE:
        {
            if (!IsGcsCommAllowed(GCS_EVENT_ENGAGE, system, msg->ObjectID, msg->TargetID))
                return;
            RecordGcsComm(GCS_EVENT_ENGAGE, system, msg->ObjectID, msg->TargetID);
            CGcsCombatEvent event;
            event.System = system;
            event.ObjectA = msg->ObjectID;
            event.ObjectB = msg->TargetID;
            event.Type = GCS_EVENT_ENGAGE;
            g_GcsConversations.QueueConversation(&event);
            return;
        }
        case pub::AI::CContentCallback::CSN_NO_ENGAGE:
        {
            // Stations and other solars do not report this.
            if (!IsGcsCommAllowed(GCS_EVENT_NO_ENGAGE, system, msg->ObjectID, msg->TargetID))
                return;
            unsigned int type = 0;
            pub::SpaceObj::GetType(msg->ObjectID, type);
            if ((type & OBJ_SHIP_MASK) == 0)
                return;
            RecordGcsComm(GCS_EVENT_NO_ENGAGE, system, msg->ObjectID, msg->TargetID);
            CGcsCombatNoEngageEvent event;
            event.System = system;
            event.ObjectA = msg->ObjectID;
            event.ObjectB = msg->TargetID;
            event.Type = GCS_EVENT_NO_ENGAGE;
            event.Reason = msg->Type;
            g_GcsConversations.QueueConversation(&event);
            return;
        }
        case pub::AI::CContentCallback::CSN_COMBAT_OVER:
        {
            if (!IsGcsCommAllowed(GCS_EVENT_COMBAT_OVER, system, msg->ObjectID, msg->TargetID))
                return;
            RecordGcsComm(GCS_EVENT_COMBAT_OVER, system, msg->ObjectID, msg->TargetID);
            CGcsCombatOverEvent event;
            event.System = system;
            event.ObjectA = msg->ObjectID;
            event.ObjectB = msg->TargetID;
            event.Type = GCS_EVENT_COMBAT_OVER;
            event.Reason = msg->Type;
            g_GcsConversations.QueueConversation(&event);
            return;
        }
        default:
            return;
        }
    }
} // namespace

// Retail: 0x06eea160
void CGcsCombatHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    using pub::Controller::Message;
    switch (messageID)
    {
    case Message::DEATH_FUSE_LIT:
    {
        // A ship is dying: its side speaks, and the explosion waits for the first line.
        DeathFuseLitMessage* const fuse =
            static_cast<DeathFuseLitMessage*>(const_cast<void*>(parms));
        CSystemInfo* const system = FindSystemInfo(&fuse->SystemID);
        if (system->FindShip(fuse->ObjID) == nullptr)
            return;
        QueueKillReport(system, 0, fuse->ObjID, 0, fuse->ObjID, &fuse->Lifetime);
        return;
    }
    case Message::OBJECT_DAMAGED:
    {
        ObjectDamagedMessage const* const damaged =
            static_cast<ObjectDamagedMessage const*>(parms);
        float const amount = damaged->Damage;
        if (!(amount > 0.0f))
            return;
        DamageCause const kind = damaged->Cause;
        if (kind < DamageCause::GUN || (kind > DamageCause::MISSILE_TORPEDO && kind != DamageCause::MINE))
            return;
        CSystemInfo* const system = FindSystemInfo(&damaged->SystemID);
        unsigned int victimType = 0;
        if (pub::SpaceObj::GetType(damaged->ObjID, victimType) != 0)
            return;
        if (!IsGcsCommAllowed(GCS_EVENT_DAMAGED, system, damaged->InflictorID, damaged->ObjID))
            return;
        // Only a ship with hull damage.
        float health = 0.0f;
        pub::SpaceObj::GetRelativeHealth(damaged->ObjID, health);
        if (!(health < 1.0f))
            return;
        RecordGcsComm(GCS_EVENT_DAMAGED, system, damaged->InflictorID, damaged->ObjID);
        CGcsCombatDamageEvent event;
        event.System = system;
        event.ObjectA = damaged->InflictorID;
        event.ObjectB = damaged->ObjID;
        event.Type = GCS_EVENT_DAMAGED;
        event.Health = health;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::OBJECT_DESTROYED:
    {
        // The killer brags, except a player whose victim belongs to a faction that is not
        // hostile to him.
        constexpr float PLAYER_BRAG_MAX_FEELINGS = -0.2f;
        ObjectDestroyedMessage const* const destroyed =
            static_cast<ObjectDestroyedMessage const*>(parms);
        if (destroyed->Kind != DESTROY_FUSE)
            return;
        CSystemInfo* const system = FindSystemInfo(&destroyed->SystemID);
        CContentSpaceObj* const killer = system->FindShip(destroyed->KillerID);
        CContentSpaceObj* const victim = system->FindShip(destroyed->ObjID);
        if (killer == nullptr)
            return;
        if (victim != nullptr)
        {
            unsigned int killerID = killer->SpaceObjID;
            unsigned int victimID = victim->SpaceObjID;
            if (FindContentPlayerStateByShip(&killerID) != nullptr &&
                FindContentPlayerStateByShip(&victimID) == nullptr)
            {
                float feelings = 0.0f;
                unsigned int const victimGroup = victim->ReputationHandle->GetAffiliation();
                int const killerRep = killer->ReputationHandle->GetReputation();
                pub::Reputation::GetGroupFeelingsTowards(killerRep, victimGroup, feelings);
                if (feelings >= PLAYER_BRAG_MAX_FEELINGS)
                    return;
            }
        }
        QueueKillReport(system, destroyed->KillerID, destroyed->ObjID,
                        destroyed->KillerID, 0, nullptr);
        return;
    }
    case Message::COMBAT_STATE:
        QueueCombatStateReport(static_cast<pub::Controller::CombatStateMessage const*>(parms));
        return;
    case Message::COMBAT_DRIFT:
    {
        pub::Controller::NpcShipSystemMessage const* const msg =
            static_cast<pub::Controller::NpcShipSystemMessage const*>(parms);
        CSystemInfo* const system = FindSystemInfo(&msg->SystemID);
        if (!IsGcsCommAllowed(GCS_EVENT_DRIFT, system, msg->ShipID, 0))
            return;
        RecordGcsComm(GCS_EVENT_DRIFT, system, msg->ShipID, 0);
        CGcsCombatEvent event;
        event.System = system;
        event.ObjectA = msg->ShipID;
        event.ObjectB = 0;
        event.Type = GCS_EVENT_DRIFT;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::NPC_TURNED_HOSTILE:
    case Message::SHIP_IN_SIGHTS:
    {
        pub::Controller::ObjectPairMessage const* const msg =
            static_cast<pub::Controller::ObjectPairMessage const*>(parms);
        GcsEventType const type =
            messageID == Message::NPC_TURNED_HOSTILE ? GCS_EVENT_HELP : GCS_EVENT_IN_SIGHTS;
        CSystemInfo* const system = FindSystemInfo(&msg->SystemID);
        if (!IsGcsCommAllowed(type, system, msg->ObjectID, msg->OtherID))
            return;
        RecordGcsComm(type, system, msg->ObjectID, msg->OtherID);
        CGcsCombatEvent event;
        event.System = system;
        event.ObjectA = msg->ObjectID;
        event.ObjectB = msg->OtherID;
        event.Type = type;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::FLEE_REQUEST:
    {
        pub::Controller::FleeRequestMessage const* const msg =
            static_cast<pub::Controller::FleeRequestMessage const*>(parms);
        CSystemInfo* const system = FindSystemInfo(&msg->SystemID);
        if (!IsGcsCommAllowed(GCS_EVENT_FLEE, system, msg->ShipID, 0))
            return;
        RecordGcsComm(GCS_EVENT_FLEE, system, msg->ShipID, 0);
        CGcsCombatFleeEvent event;
        event.System = system;
        event.ObjectA = msg->ShipID;
        event.ObjectB = 0;
        event.Type = GCS_EVENT_FLEE;
        event.Reason = msg->Reason;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::DAMAGE_REPUTATION:
    {
        // Friendly fire without a provocation.
        pub::Controller::DamageReputationMessage const* const msg =
            static_cast<pub::Controller::DamageReputationMessage const*>(parms);
        if (msg->Provoked)
            return;
        CSystemInfo* const system = FindSystemInfo(&msg->SystemID);
        if (!IsGcsCommAllowed(GCS_EVENT_FRIENDLY_FIRE, system, msg->AttackerID, msg->VictimID))
            return;
        RecordGcsComm(GCS_EVENT_FRIENDLY_FIRE, system, msg->AttackerID, msg->VictimID);
        CGcsCombatEvent event;
        event.System = system;
        event.ObjectA = msg->AttackerID;
        event.ObjectB = msg->VictimID;
        event.Type = GCS_EVENT_FRIENDLY_FIRE;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::FORMATION_LEADER_CHANGED:
    {
        // A SpacePop ship with wingmen takes the lead.
        pub::Controller::FormationLeaderChangedMessage const* const msg =
            static_cast<pub::Controller::FormationLeaderChangedMessage const*>(parms);
        CSystemInfo* const system = msg->NewLeader->GetSystem();
        if (!static_cast<CContentNpcShip*>(msg->NewLeader)->IsSpacePopShip())
            return;
        if (!HasFormationWingmen(msg->NewLeader))
            return;
        if (!IsGcsCommAllowed(GCS_EVENT_LEADER_CHANGED, system, msg->NewLeader->SpaceObjID, msg->OldLeader->SpaceObjID))
            return;
        RecordGcsComm(GCS_EVENT_LEADER_CHANGED, system, msg->NewLeader->SpaceObjID, msg->OldLeader->SpaceObjID);
        CGcsCombatEvent event;
        event.System = system;
        event.ObjectA = msg->NewLeader->SpaceObjID;
        event.ObjectB = msg->OldLeader->SpaceObjID;
        event.Type = GCS_EVENT_LEADER_CHANGED;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    default:
        return;
    }
}

// Retail: 0x06ee9e10
GcsHandlerType CGcsCombatHandler::GetType() const
{
    return GCS_HANDLER_COMBAT;
}

float g_GcsFidgetRangeSquared = 6250000.0f;

// Helpers local to this file.
namespace
{
    double FidgetLengthSquared(Vector const& difference)
    {
        return (double)difference.z * difference.z +
               (double)difference.y * difference.y +
               (double)difference.x * difference.x;
    }

    bool IsRandBelow(float chance)
    {
        double const roll = (double)rand() * (1.0 / 32768.0);
        return roll < (double)chance;
    }

    bool IsFormationInCombat(unsigned int formationID)
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, formationID);
        for (CContentShipBase* member : members)
        {
            if (member->IsInCombat())
                return true;
        }
        return false;
    }

    // Adds every player whose ship is within the fidget range of the speaker.
    void MarkPlayersNearSpeaker(
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players,
        Vector const& speakerPosition, std::vector<CContentPlayerState*>* handled)
    {
        for (auto const& [otherID, otherPlayer] : players)
        {
            CContentPlayerState* const other = otherPlayer.get();
            if (std::find(handled->begin(), handled->end(), other) != handled->end())
                continue;
            if (other->GetShipObject() == nullptr)
                continue;
            Vector otherPosition;
            other->GetShipObject()->GetPosition(&otherPosition);
            Vector difference;
            difference.x = otherPosition.x - speakerPosition.x;
            difference.y = otherPosition.y - speakerPosition.y;
            difference.z = otherPosition.z - speakerPosition.z;
            if (!(FidgetLengthSquared(difference) < (double)g_GcsFidgetRangeSquared))
                continue;
            handled->insert(handled->end(), 1, other);
        }
    }

    // The chance per heartbeat that a player hears a fidget conversation.
    constexpr float FIDGET_CHANCE = 0.0083333338f;
    // The chance that it is a rumor.
    constexpr float FIDGET_RUMOR_CHANCE = 0.033333335f;
    // The chance of a formation status query when it is no rumor.
    constexpr float FIDGET_FORMATION_STATUS_CHANCE = 0.2f;
} // namespace

// Players near the speaker hear the same comm and get no other one in this heartbeat.
// Retail: 0x06eea890
void CGcsFidgetHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    (void)parms;
    if (messageID != pub::Controller::Message::HEARTBEAT)
        return;

    std::vector<CContentPlayerState*> handled;
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
        GetContentPlayerStates();
    for (auto const& [playerID, playerState] : players)
    {
        CContentPlayerState* const player = playerState.get();
        if (player->GetShipObject() == nullptr)
            continue;
        if (std::find(handled.begin(), handled.end(), player) != handled.end())
            continue;
        if (!IsRandBelow(FIDGET_CHANCE))
            continue;
        CContentPlayerShip* const playerShip = player->GetShipObject();
        if (!IsGcsCommAllowed(GCS_EVENT_FIDGET, playerShip->GetSystem(), 0, playerShip->SpaceObjID))
            continue;

        CSystemInfo* const system = playerShip->GetSystem();
        std::list<CContentSpaceObj*> objects;
        objects = system->GetSpaceObjs();

        // SpacePop ships that lead a formation or fly alone and are not in combat.
        std::vector<CContentShipBase*> candidates;
        candidates.reserve(objects.size());
        for (CContentSpaceObj* object : objects)
        {
            if (!static_cast<CContentNpcShip*>(object)->IsSpacePopShip())
                continue;
            CContentShipBase* const candidate = static_cast<CContentShipBase*>(object);
            if (candidate->GetFormationSlot() != 0 && candidate->GetFormationID() != NO_FORMATION_ID)
                continue;
            if (candidate->IsInCombat())
                continue;
            candidates.insert(candidates.end(), 1, candidate);
        }

        Vector playerPosition;
        playerShip->GetPosition(&playerPosition);
        CContentShipBase* speaker = nullptr;
        while (!candidates.empty())
        {
            int const count = (int)candidates.size();
            int const index = RandomIndex(count);
            std::vector<CContentShipBase*>::iterator pick = candidates.begin() + index;
            Vector pickPosition;
            (*pick)->GetPosition(&pickPosition);
            if (FidgetLengthSquared(SubtractVectors(playerPosition, pickPosition)) <
                    (double)g_GcsFidgetRangeSquared &&
                !IsFormationInCombat((*pick)->GetFormationID()))
            {
                speaker = *pick;
                MarkPlayersNearSpeaker(players, pickPosition, &handled);
                break;
            }
            candidates.erase(pick);
        }

        if (speaker == nullptr)
            continue;

        RecordGcsComm(GCS_EVENT_FIDGET, playerShip->GetSystem(), speaker->SpaceObjID, playerShip->SpaceObjID);
        CGcsFidgetEvent event;
        event.System = system;
        event.Ship = speaker;
        event.Kind = GCS_FIDGET_SIMPLE;
        if (IsRandBelow(FIDGET_RUMOR_CHANCE))
        {
            event.Kind = GCS_FIDGET_RUMOR;
        }
        else
        {
            event.Kind = GCS_FIDGET_FORMATION_STATUS;
            if (!IsRandBelow(FIDGET_FORMATION_STATUS_CHANCE))
                event.Kind = GCS_FIDGET_SIMPLE;
        }
        g_GcsConversations.QueueConversation(&event);
    }
}

// Retail: 0x06ee9660
GcsHandlerType CGcsFidgetHandler::GetType() const
{
    return GCS_HANDLER_FIDGET;
}

// Retail: 0x06eeba30
void __cdecl SetGcsDefaultInterval(double interval)
{
    s_GcsDefaultInterval = interval;
}

// Retail: 0x06eeba50
void __cdecl SetGcsCategoryInterval(GcsEventType category, float interval)
{
    s_GcsCategoryIntervals.insert(std::make_pair(category, interval));
}

// Retail: 0x06eebb00
void __cdecl SetGcsCategoryChance(GcsEventType category, float chance)
{
    s_GcsCategoryChances.insert(std::make_pair(category, chance));
}

// Retail: 0x06eebbb0
void __cdecl EnableGcsSpeakerCategory(GcsEventType category)
{
    s_GcsSpeakerCategories.insert(std::make_pair(category, true));
}

// Retail: 0x06eebc60
void __cdecl EnableGcsListenerCategory(GcsEventType category)
{
    s_GcsListenerCategories.insert(std::make_pair(category, true));
}

// Only positions are compared, so a comm in another system can also suppress this one.
// Retail: 0x06eebd10
bool __cdecl IsGcsCommAllowed(GcsEventType category, CSystemInfo* system, unsigned int speaker,
                              unsigned int listener)
{
    if (!s_NpcChatter || ContentIsGcsClampEnabled())
        return false;

    // A SpacePop ship may always speak and listen; other ships only in the categories opened
    // for them.
    CContentSpaceObj* object = system->FindSpaceObj(speaker);
    if (object != nullptr && !static_cast<CContentNpcShip*>(object)->IsSpacePopShip() &&
        s_GcsSpeakerCategories.find(category) == s_GcsSpeakerCategories.end())
    {
        return false;
    }
    object = system->FindSpaceObj(listener);
    if (object != nullptr && !static_cast<CContentNpcShip*>(object)->IsSpacePopShip() &&
        s_GcsListenerCategories.find(category) == s_GcsListenerCategories.end())
    {
        return false;
    }

    // Dock comms need a ship or solar as speaker: a solar that is not in combat, or a ship that
    // is no NPC. A player who listens then always hears them.
    if (category > GCS_EVENT_NONE && category <= GCS_EVENT_UNUSED_4)
    {
        CContentSpaceObj* const speakerObject = system->FindShipOrSolar(speaker);
        if (speakerObject == nullptr)
            return false;
        if (CSolarNpc* const solarSpeaker = dynamic_cast<CSolarNpc*>(speakerObject))
        {
            if (solarSpeaker->IsInCombat())
                return false;
        }
        else if (static_cast<CContentShipBase*>(speakerObject)->IsNpcShip())
            return false;
        if (FindContentPlayerStateByShip(&listener) != nullptr)
            return true;
    }

    double const now = GetContentGameTime();
    Vector position;
    Matrix orientation;
    if (pub::SpaceObj::GetLocation(speaker != 0 ? speaker : listener, position, orientation) != 0)
        return false;

    std::list<GcsRecentComm>& recent = s_GcsRecentComms[category];
    std::list<GcsRecentComm>::iterator nearbyComm = recent.begin();
    for (; nearbyComm != recent.end(); ++nearbyComm)
    {
        float const deltaX = nearbyComm->Position.x - position.x;
        float const deltaY = nearbyComm->Position.y - position.y;
        float const deltaZ = nearbyComm->Position.z - position.z;
        double const lengthSquared = (double)deltaZ * deltaZ +
                                     (double)deltaY * deltaY +
                                     (double)deltaX * deltaX;
        if (lengthSquared < RECENT_COMM_RANGE_SQUARED)
            break;
    }

    float chance = 1.0f;
    if (nearbyComm != recent.end())
    {
        double const recentTime = (double)nearbyComm->Time;
        std::map<GcsEventType, float>::iterator interval = s_GcsCategoryIntervals.find(category);
        float const minInterval = interval != s_GcsCategoryIntervals.end()
                                      ? interval->second
                                      : (float)s_GcsDefaultInterval;
        double const since = GetContentTimeDistance(&now, &recentTime);
        if ((double)minInterval > since)
            return false;
    }
    else
    {
        // An interval of -1 turns the category off.
        std::map<GcsEventType, float>::iterator interval = s_GcsCategoryIntervals.find(category);
        double const minInterval = interval != s_GcsCategoryIntervals.end()
                                       ? (double)interval->second
                                       : s_GcsDefaultInterval;
        if (minInterval == -1.0)
            return false;
    }

    std::map<GcsEventType, float>::iterator chanceIt = s_GcsCategoryChances.find(category);
    if (chanceIt != s_GcsCategoryChances.end())
        chance = chanceIt->second;
    double const roll = (double)rand() * (double)(1.0f / 32768.0f);
    return roll < (double)chance;
}

// Without a speaker the listener's position counts.
// Retail: 0x06eeb920
void __cdecl RecordGcsComm(GcsEventType category, CSystemInfo* system, unsigned int speaker,
                           unsigned int listener)
{
    GcsRecentComm comm;
    comm.System = system;
    comm.Time = (float)GetContentGameTime();
    comm.Position = {-0.1f, -0.1f, -0.1f};
    comm.Speaker = speaker;
    comm.Listener = listener;
    Matrix orientation;
    pub::SpaceObj::GetLocation(speaker != 0 ? speaker : listener, comm.Position, orientation);

    std::list<GcsRecentComm>& recent = s_GcsRecentComms[category];
    if (recent.size() == MAX_RECENT_COMMS_PER_CATEGORY)
        recent.pop_back();
    recent.push_front(comm);
}
