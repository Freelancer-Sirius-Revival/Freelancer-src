// Implementation of the GCS events, conversation manager, handler set and admission tables
// declared in Gcs.h. The voice line names and the line classes are in GcsLines.cpp, the
// conversations in GcsConversations.cpp.
//
// Retail: Content.dll.

#include "Gcs.h"
#include "GcsInternal.h"     // the conversation classes QueueConversation builds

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
    // Recent comms per category, newest first.
    std::map<GcsEventType, std::list<GcsRecentComm>> s_GcsRecentComms;
    // Minimum interval per category.
    std::map<GcsEventType, float> s_GcsCategoryIntervals;
    // Chance per category.
    std::map<GcsEventType, float> s_GcsCategoryChances;
    // Categories open to listeners that are not SpacePop ships.
    std::map<GcsEventType, bool> s_GcsListenerCategories;
    // The same for speakers.
    std::map<GcsEventType, bool> s_GcsSpeakerCategories;

    // The timer id of the recent-hail timers.
    unsigned int const GCS_DOCK_HAIL_TIMER_ID = g_ContentNextUniqueID++;

    // Seconds a ship hailed by a station phantom stays in the recent-hail list.
    constexpr float DOCK_HAIL_REPEAT_SECONDS = 30.0f;
    // The radius of the hail phantom around a station or capital ship.
    constexpr float DOCK_HAIL_RANGE = 2500.0f;

    // A comm of the same category within this squared distance (10 km) counts as recent.
    constexpr double RECENT_COMM_RANGE_SQUARED = 100000000.0;
    // The comms RecordGcsComm keeps per category.
    constexpr std::size_t MAX_RECENT_COMMS_PER_CATEGORY = 10;

    // The handlers by type (GetGcsHandler); the map frees its nodes only, the handlers belong
    // to g_GcsHandlers.
    std::map<GcsHandlerType, CGcsHandler*> s_GcsHandlerMap;

    // The interval of a category without its own; SetGcsDefaultInterval sets it.
    double s_GcsDefaultInterval = 12.0;

    // IsGcsCommAllowed lets GCS conversations through (else it refuses every one).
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

// =======================================================================================
// Events
// =======================================================================================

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

// =======================================================================================
// Conversation manager
// =======================================================================================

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
    // Base first, then the members (in-class initialisers).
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
    // Then m_DelayedMessages, m_Conversations and the base (clears g_GcsConversationManager),
    // in that order.
}

// Copy the line identifiers now. Update sends COMM_COMPLETE after delay seconds.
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

// Start and own a copy of a valid random mission conversation. The caller keeps the original.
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

// Only the first conversation that recognises this completion advances.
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

// In multiplayer, remove all due messages before dispatch. A reply can queue another line.
// Retail: 0x06ee8c50
void CGcsConversationManager::Update(float deltaTime)
{
    if (pub::SinglePlayer())
        return;

    std::vector<pub::Controller::CommCompleteMessage> due;
    std::vector<GcsDelayedMessage>::iterator it = m_DelayedMessages.begin();
    while (it != m_DelayedMessages.end())
    {
        // The unrounded double sum is compared, not the stored float.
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

    for (std::vector<pub::Controller::CommCompleteMessage>::iterator send = due.begin();
         send != due.end(); ++send)
        pub::Controller::_SendMessage(g_SpaceSupportControllerID, pub::Controller::Message::COMM_COMPLETE,
                                      &*send);
}

// Start a valid conversation before adding it to the active list. A kill returns the
// first line's duration for the death fuse. Other successful requests return 1.
// Retail: 0x06ee8d70
float CGcsConversationManager::QueueConversation(CGcsEvent const* event)
{
    // The result is 0.0f whenever no conversation is queued.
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
        // Type 2 records both objects, types 1 and 3 the speaker only.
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
        // No admission test.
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
        // No admission test here (CGcsCombatHandler tests and records before queueing).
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
        // Type 4 and anything outside 1..0x19.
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
        // The first line's GetDuration is the result instead of 1.0.
        return m_Conversations.back()->GetLines().front()->GetDuration();
    }
    return 1.0f;
}

// =======================================================================================
// Handlers
// =======================================================================================

// Create each handler once. The handler set owns the objects in this lookup table.
// Retail: 0x06ee93f0
CGcsHandler* __cdecl GetGcsHandler(GcsHandlerType type)
{
    // Find, else create and insert.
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

// Handle a player's hail directly and forward other messages to the registered handlers.
// Retail: 0x06ee9900
void CGcsHandlerSet::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    if (messageID != pub::Controller::Message::HAIL)
    {
        for (std::vector<CGcsHandler*>::iterator it = m_Handlers.begin(); it != m_Handlers.end();
             ++it)
        {
            (*it)->HandleMessage(messageID, parms);
        }
        return;
    }

    pub::Controller::HailMessage const* hail =
        static_cast<pub::Controller::HailMessage const*>(parms);
    CGcsPlayerObjectEvent event;
    event.System = FindSystemInfo(&hail->SystemID);
    event.Player = FindContentPlayerStateByShip(&hail->ShipID);
    // The system id comes from the client, so a hail for a system without a record is
    // dropped.
    if (event.System == nullptr)
        return;
    event.Object = event.System->FindSpaceObj(hail->TargetID);
    if (event.Player != nullptr && event.Object != nullptr)
        g_GcsConversations.QueueConversation(&event);
}

// Retail: 0x06ee9740
void CGcsHandlerSet::AddHandler(GcsHandlerType type)
{
    // The handlers are shared by every SpaceSupport instance of the process. A handler that is
    // in the set already stays there once, so that each message (and each dock hail timer)
    // reaches it once.
    CGcsHandler* const handler = GetGcsHandler(type);
    if (std::find(m_Handlers.begin(), m_Handlers.end(), handler) != m_Handlers.end())
        return;
    m_Handlers.insert(m_Handlers.end(), 1, handler);
}

// ---------------------------------------------------------------------------------------
// Dock hail handler
// ---------------------------------------------------------------------------------------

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

// Suppress this ship at one phantom, or at every phantom when *phantom is null.
// Each timer removes the oldest entry, even if it was set for another ship.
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

// Record a phantom entry before checking whether the ship is eligible for a hail.
// Retail: 0x06ee9c10
void CGcsDockHailHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    using pub::Controller::Message;
    switch (messageID)
    {
    case Message::TIMER_EXPIRED:
    {
        // Our timer drops the oldest recent hail (not the entry its UserData points to); a timer
        // that finds no recent hail drops nothing.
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

    // A ship touched a phantom.
    pub::Controller::PhantomMessage const* touch =
        static_cast<pub::Controller::PhantomMessage const*>(parms);
    std::map<unsigned int, std::map<void*, unsigned int>>::iterator systemIt =
        m_Phantoms.find(touch->SystemID);
    if (systemIt == m_Phantoms.end())
        return;

    // A recent hail of this ship by this phantom (or by any) wins.
    for (std::list<std::pair<void*, unsigned int>>::iterator it = m_RecentHails.begin();
         it != m_RecentHails.end(); ++it)
    {
        if ((it->first == touch->Phantom || it->first == nullptr) && it->second == touch->ObjectID)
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

    // Only SpacePop ships flying alone or leading a formation receive a hail.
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

// Create a 2500 m hail phantom for each station or capital ship with base voice data.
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
        // The docking target's base record must have voice data (HasVoiceInfo).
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

        // An existing key gets the new object.
        m_Phantoms[*systemID].insert(std::make_pair(phantom, 0u)).first->second = objects[index];
    }
}

// Destroy one system's phantoms but keep its map entry. System id zero clears every system.
// Retail: 0x06eea080
void CGcsDockHailHandler::OnSystemUnloaded(unsigned int const* systemID)
{
    if (*systemID != 0)
    {
        // The system's (empty) entry stays.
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

    // Every system.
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

// ---------------------------------------------------------------------------------------
// Handlers 1 and 2
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // Kill events record the comm AFTER playback, unlike other combat events.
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

    // Each combat state queues its own event type; any other state does nothing.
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
            // Only a ship (a failed GetType gives 0).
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

// Check the category before queuing combat chatter. Kill events record the comm after
// queuing it, whereas the other events record it before playback.
// Retail: 0x06eea160
void CGcsCombatHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    using pub::Controller::Message;
    // Every other message id does nothing.
    switch (messageID)
    {
    case Message::DEATH_FUSE_LIT:
    {
        // A ship died: the victim's side speaks (type 7, A = 0); the conversation's length
        // goes back to the sender as the fuse lifetime.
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
        // Only an amount above 0 (ordered).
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
        // Relative health (0 on a failure) below 1.0; unordered fails.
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
        // Only a kill (DESTROY_FUSE): the killer brags (type 7, B = 0) -- unless it is a
        // player whose group feelings towards the NPC victim's faction are at least -0.2.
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
        // A ship turned hostile (help) or a ship in sights (sent by ShipInSightsEvent).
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
        // Flight, sent by RequestFleeDestination.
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
        // Friendly fire; a provoked hit does nothing.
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
    // The squared length the fidget handler sums on the x87 stack: z*z + y*y + x*x of a
    // float difference, in double and in that order.
    double FidgetLengthSquared(Vector const& difference)
    {
        return (double)difference.z * difference.z +
               (double)difference.y * difference.y +
               (double)difference.x * difference.x;
    }

    // rand() * 2^-15 in double, compared below the float chance.
    bool IsRandBelow(float chance)
    {
        double const roll = (double)rand() * (1.0 / 32768.0);
        return roll < (double)chance;
    }

    // True when any member of formationID is in combat. The member vector is freed before
    // returning.
    bool IsFormationInCombat(unsigned int formationID)
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, formationID);
        for (std::vector<CContentShipBase*>::iterator member = members.begin();
             member != members.end(); ++member)
        {
            if ((*member)->IsInCombat())
                return true;
        }
        return false;
    }

    // Record every player whose ship is within g_GcsFidgetRangeSquared of speakerPosition.
    void MarkPlayersNearSpeaker(
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players,
        Vector const& speakerPosition, std::vector<CContentPlayerState*>* handled)
    {
        for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator
                 otherIt = players.begin();
             otherIt != players.end(); ++otherIt)
        {
            CContentPlayerState* const other = otherIt->second.get();
            if (std::find(handled->begin(), handled->end(), other) != handled->end())
                continue;
            if (other->GetShipObject() == nullptr)
                continue;
            Vector otherPosition;
            other->GetShipObject()->GetPosition(&otherPosition);
            // Here the difference is taken per component, each rounded to float.
            Vector difference;
            difference.x = otherPosition.x - speakerPosition.x;
            difference.y = otherPosition.y - speakerPosition.y;
            difference.z = otherPosition.z - speakerPosition.z;
            if (!(FidgetLengthSquared(difference) < (double)g_GcsFidgetRangeSquared))
                continue;
            handled->insert(handled->end(), 1, other);
        }
    }

    // Chance per heartbeat that a player gets a fidget conversation (1/120).
    constexpr float FIDGET_CHANCE = 0.0083333338f;
    // Chance that a fidget is a rumour (1/30).
    constexpr float FIDGET_RUMOR_CHANCE = 0.033333335f;
    // Chance that a fidget that is no rumour is the formation status query.
    constexpr float FIDGET_FORMATION_STATUS_CHANCE = 0.2f;
} // namespace

// Choose an idle SpacePop speaker near a player. Count all players within range of that
// speaker as handled for this heartbeat, even if playback fails.
// Retail: 0x06eea890
void CGcsFidgetHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    // Parms is never read.
    (void)parms;
    if (messageID != pub::Controller::Message::HEARTBEAT)
        return;

    // The players handled this tick.
    std::vector<CContentPlayerState*> handled;
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
        GetContentPlayerStates();
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator playerIt =
             players.begin();
         playerIt != players.end(); ++playerIt)
    {
        CContentPlayerState* const player = playerIt->second.get();
        if (player->GetShipObject() == nullptr)
            continue;
        if (std::find(handled.begin(), handled.end(), player) != handled.end())
            continue;
        if (!IsRandBelow(FIDGET_CHANCE))
            continue;
        CContentPlayerShip* const playerShip = player->GetShipObject();
        if (!IsGcsCommAllowed(GCS_EVENT_FIDGET, playerShip->GetSystem(), 0, playerShip->SpaceObjID))
            continue;

        // A local copy of the system's space objects.
        CSystemInfo* const system = playerShip->GetSystem();
        std::list<CContentSpaceObj*> objects;
        objects = system->GetSpaceObjs();

        // Consider SpacePop ships that lead a formation or fly alone and are
        // not busy.
        std::vector<CContentShipBase*> candidates;
        candidates.reserve(objects.size());
        for (std::list<CContentSpaceObj*>::iterator objIt = objects.begin(); objIt != objects.end();
             ++objIt)
        {
            if (!static_cast<CContentNpcShip*>(*objIt)->IsSpacePopShip())
                continue;
            CContentShipBase* const candidate = static_cast<CContentShipBase*>(*objIt);
            if (candidate->GetFormationSlot() != 0 && candidate->GetFormationID() != NO_FORMATION_ID)
                continue;
            if (candidate->IsInCombat())
                continue;
            candidates.insert(candidates.end(), 1, candidate);
        }

        Vector playerPosition;
        playerShip->GetPosition(&playerPosition);
        CContentShipBase* speaker = nullptr;
        // Random candidates until one speaks or none is left.
        while (!candidates.empty())
        {
            int const count = (int)candidates.size();
            int const index = RandomIndex(count);
            std::vector<CContentShipBase*>::iterator pick = candidates.begin() + index;
            Vector pickPosition;
            (*pick)->GetPosition(&pickPosition);
            // Within 2500 m of the player, with no member of its formation in combat.
            if (FidgetLengthSquared(SubtractVectors(playerPosition, pickPosition)) <
                    (double)g_GcsFidgetRangeSquared &&
                !IsFormationInCombat((*pick)->GetFormationID()))
            {
                // It speaks; every player whose ship is within 2500 m of it counts as handled.
                speaker = *pick;
                MarkPlayersNearSpeaker(players, pickPosition, &handled);
                break;
            }
            // Too far or busy: the pick is erased.
            candidates.erase(pick);
        }

        if (speaker == nullptr)
            continue;

        RecordGcsComm(GCS_EVENT_FIDGET, playerShip->GetSystem(), speaker->SpaceObjID, playerShip->SpaceObjID);
        // GCS_FIDGET_RUMOR, else GCS_FIDGET_FORMATION_STATUS on a second roll, else
        // GCS_FIDGET_SIMPLE. The result is dropped.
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

// =======================================================================================
// Admission
// =======================================================================================

// Retail: 0x06eeba30
void __cdecl SetGcsDefaultInterval(double interval)
{
    s_GcsDefaultInterval = interval;
}

// Retail: 0x06eeba50
void __cdecl SetGcsCategoryInterval(GcsEventType category, float interval)
{
    // An existing key is kept.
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

// Check the category's interval against the newest comm within 10 km. Only positions
// are compared, so a comm in another system can also suppress this one.
// Retail: 0x06eebd10
bool __cdecl IsGcsCommAllowed(GcsEventType category, CSystemInfo* system, unsigned int speaker,
                              unsigned int listener)
{
    // [Comm] npc_chatter false or gcs_clamp on refuses everything.
    if (!s_NpcChatter || ContentIsGcsClampEnabled())
        return false;

    // A speaker / listener that is not a SpacePop ship needs its category opened by
    // EnableGcsSpeakerCategory / EnableGcsListenerCategory.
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

    // Categories 1..4 need the speaker as a ship or a solar: a solar NPC must not be in
    // combat, a ship must not be an NPC ship; a player listener is then always allowed.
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

    // The newest remembered comm of the category within 10 km.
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
        // Too soon after it (interval strictly above the time since) refuses.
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
        // An interval of exactly -1 turns the category off.
        std::map<GcsEventType, float>::iterator interval = s_GcsCategoryIntervals.find(category);
        double const minInterval = interval != s_GcsCategoryIntervals.end()
                                       ? (double)interval->second
                                       : s_GcsDefaultInterval;
        if (minInterval == -1.0)
            return false;
    }

    // rand() * 2^-15 below the category's chance (default 1.0).
    std::map<GcsEventType, float>::iterator chanceIt = s_GcsCategoryChances.find(category);
    if (chanceIt != s_GcsCategoryChances.end())
        chance = chanceIt->second;
    double const roll = (double)rand() * (double)(1.0f / 32768.0f);
    return roll < (double)chance;
}

// Remember the ten latest comms per category. A missing speaker uses the listener's position.
// Retail: 0x06eeb920
void __cdecl RecordGcsComm(GcsEventType category, CSystemInfo* system, unsigned int speaker,
                           unsigned int listener)
{
    // The position starts at -0.1 and keeps it when GetLocation fails (the result is not
    // tested).
    GcsRecentComm comm;
    comm.System = system;
    comm.Time = (float)GetContentGameTime();
    comm.Position = {-0.1f, -0.1f, -0.1f};
    comm.Speaker = speaker;
    comm.Listener = listener;
    Matrix orientation;
    pub::SpaceObj::GetLocation(speaker != 0 ? speaker : listener, comm.Position, orientation);

    // Newest at the front.
    std::list<GcsRecentComm>& recent = s_GcsRecentComms[category];
    if (recent.size() == MAX_RECENT_COMMS_PER_CATEGORY)
        recent.pop_back();
    recent.push_front(comm);
}
