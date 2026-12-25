// Delivers StateMachine messages to the message handlers of Content by their id. There is one
// router, which GameSupport owns.
//
// Retail: Content.dll.

#pragma once

#include "Common/StateMachine.h"
#include "Server/Controller.h"

#include <list>
#include <memory>

class CContentMessageRouter;

// Null without a router.
extern CContentMessageRouter* g_MessageRouter;

// Sets g_MessageRouter in the constructor and clears it in the destructor.
class CContentMessageRouterBase : public IMessageRouter
{
protected:
    CContentMessageRouterBase();
    ~CContentMessageRouterBase();
};

// Delivers at once, or after a delay with a timer of the SpaceSupport controller.
class CContentMessageRouter : public CContentMessageRouterBase
{
public:
    CContentMessageRouter();

    void RouteMessage(CStateMachineMessage* msg, float delay, unsigned int target,
                      unsigned int sender, int scope) override;
    unsigned int RegisterHandler(CMessageHandler* handler) override;
    void UnregisterHandler(CMessageHandler const* handler) override;
    CMessageHandler* LookupHandlerByID(unsigned int id) override;
    virtual ~CContentMessageRouter();
    // SpaceSupport passes its timer messages on to this function.
    virtual void OnTimerExpired(pub::Controller::TimerExpired const* timer);

private:
    std::list<std::unique_ptr<CStateMachineMessage>> m_PendingMessages;   // ordered by delivery time
    unsigned int m_TimerID;
    unsigned int m_LastHandlerID;
    std::list<CMessageHandler*> m_Handlers;
};
