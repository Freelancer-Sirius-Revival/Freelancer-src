// The StateMachine message router.
//
// Retail: Content.dll.

#include "ContentMessageRouter.h"
#include "ContentInternal.h"
#include "StaticIDs.h"

#include <utility>

CContentMessageRouter* g_MessageRouter = nullptr;

CContentMessageRouterBase::CContentMessageRouterBase()
{
    g_MessageRouter = static_cast<CContentMessageRouter*>(this);
}

// Retail: 0x06f05cf0
CContentMessageRouterBase::~CContentMessageRouterBase()
{
    g_MessageRouter = nullptr;
}

// Retail: 0x06f058d0
CContentMessageRouter::CContentMessageRouter()
    : m_TimerID(g_ContentNextUniqueID++)
    , m_LastHandlerID(0)
{
}

// The router does not own the handlers.
// Retail: 0x06f05990
CContentMessageRouter::~CContentMessageRouter()
{
}

// Without a delay the message is delivered now, else the router queues a copy and sets a timer.
// Retail: 0x06f05a70
void CContentMessageRouter::RouteMessage(CStateMachineMessage* msg, float delay,
                                         unsigned int target, unsigned int sender, int scope)
{
    if (delay <= 0.0f)
    {
        msg->SetDeliveryOptions(0.0f, sender, target, scope);
        CMessageHandler* handler = LookupHandlerByID(msg->Receiver);
        if (handler == nullptr)
            return;
        msg->Delivered = 1;
        handler->ReceiveMessage(msg);
        return;
    }

    float deliveryTime = (float)(GetContentGameTime() + delay);

    std::list<std::unique_ptr<CStateMachineMessage>>::iterator where = m_PendingMessages.begin();
    for (; where != m_PendingMessages.end(); ++where)
    {
        if ((*where)->DeliveryTime > deliveryTime)
            break;
    }

    std::unique_ptr<CStateMachineMessage> copy(msg->Clone());
    copy->SetDeliveryOptions(deliveryTime, sender, target, scope);
    m_PendingMessages.insert(where, std::move(copy));

    pub::Controller::TimerExpired timer;
    timer.TimerID = m_TimerID;
    timer.UserData = 0;
    pub::SetTimer(g_SpaceSupportControllerID, timer, delay);
}

// Retail: 0x06f05c00
unsigned int CContentMessageRouter::RegisterHandler(CMessageHandler* handler)
{
    m_Handlers.push_back(handler);
    ++m_LastHandlerID;
    return m_LastHandlerID;
}

// Retail: 0x06f05c50
void CContentMessageRouter::UnregisterHandler(const CMessageHandler* handler)
{
    std::list<CMessageHandler*>::iterator it = m_Handlers.begin();
    for (; it != m_Handlers.end(); ++it)
    {
        if (*it == handler)
        {
            m_Handlers.erase(it);
            return;
        }
    }
}

// Retail: 0x06f05ca0
CMessageHandler* CContentMessageRouter::LookupHandlerByID(unsigned int id)
{
    std::list<CMessageHandler*>::iterator it = m_Handlers.begin();
    for (; it != m_Handlers.end(); ++it)
    {
        if ((*it)->GetID() == id)
            return *it;
    }
    return nullptr;
}

// Each queued message has set one timer, so the list is not empty here.
// Retail: 0x06f05b90
void CContentMessageRouter::OnTimerExpired(const pub::Controller::TimerExpired* timer)
{
    if (timer->TimerID != m_TimerID)
        return;

    const std::list<std::unique_ptr<CStateMachineMessage>>::iterator first = m_PendingMessages.begin();
    CStateMachineMessage* const msg = first->get();
    CMessageHandler* handler = LookupHandlerByID(msg->Receiver);
    if (handler != nullptr)
    {
        msg->Delivered = 1;
        handler->ReceiveMessage(msg);
    }
    m_PendingMessages.erase(first);
}
