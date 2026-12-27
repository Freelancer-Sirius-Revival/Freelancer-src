// The state machines and their messages. See StateMachine.h.
//
// Retail: Common.dll.

#include "Common/StateMachine.h"
#include "Common/CmnMisc.h"

#include <cstdlib>
#include <cstring>
#include <new>

// Retail: 0x06333040
CSMEventData::CSMEventData(StateMachineEventType type)
    : m_EventType(type)
{
}

// Retail: 0x062d1ad0
StateMachineEventType CSMEventData::GetEventType() const
{
    return m_EventType;
}

// Retail: 0x06333060
bool CSMEventData::IsSmEvent() const
{
    return GetEventType() < SMET_CONTROLLER;
}

// Retail: 0x06333070
bool CSMEventData::IsUserEvent() const
{
    return GetEventType() >= SMET_CONTROLLER;
}

// Retail: 0x06333180
CSMControllerEvent::CSMControllerEvent(int messageID, const void* data)
    : CSMEventData(SMET_CONTROLLER)
    , MessageID(messageID)
    , DataPtr(data)
{
}

// Retail: 0x06333160
CSMMessage::CSMMessage(CStateMachineMessage* msg)
    : CSMEventData(SMET_MESSAGE)
    , Message(msg)
{
}

unsigned int CStateMachineMessage::s_UniqueMessageTypeGenerator = 0;

// Retail: 0x06333290
CStateMachineMessage::CStateMachineMessage()
    : MessageType(0)
    , Sender(0)
    , Receiver(0)
    , DeliveryState(STATE_MACHINE_ANY_STATE)
    , DeliveryTime(0.0f)
    , Delivered(0)
{
}

// Retail: 0x063332c0
CStateMachineMessage::CStateMachineMessage(unsigned int type)
    : MessageType(type)
    , Sender(0)
    , Receiver(0)
    , DeliveryState(STATE_MACHINE_ANY_STATE)
    , DeliveryTime(0.0f)
    , Delivered(0)
{
}

// Retail: 0x063332f0
CStateMachineMessage::CStateMachineMessage(float time, unsigned int type, unsigned int sender,
                                         unsigned int receiver, int state)
    : MessageType(type)
    , Sender(sender)
    , Receiver(receiver)
    , DeliveryState(state)
    , DeliveryTime(time)
    , Delivered(0)
{
}

// Retail: 0x06332ee0
CStateMachineMessage::~CStateMachineMessage()
{
}

// Retail: 0x06332ef0
CStateMachineMessage* CStateMachineMessage::Clone() const
{
    return new CStateMachineMessage(*this);
}

// The message can then be sent again.
// Retail: 0x06333370
void CStateMachineMessage::SetDeliveryOptions(float time, unsigned int sender,
                                              unsigned int receiver, int state)
{
    DeliveryTime  = time;
    Sender        = sender;
    Receiver      = receiver;
    DeliveryState = state;
    Delivered    = 0;
}

// Retail: 0x062fd560
void* CStateMachineMessage::operator new(size_t size) noexcept
{
    return malloc(size);
}

// Retail: 0x062fd570
void CStateMachineMessage::operator delete(void* ptr)
{
    free(ptr);
}

// Retail: 0x062d1ad0
unsigned int CStateMachineMessage::GetMessageType() const
{
    return MessageType;
}

// Retail: 0x06309b30
void CStateMachineMessage::SetMessageType(unsigned int type)
{
    MessageType = type;
}

// Retail: 0x062a66a0
unsigned int CStateMachineMessage::GetSender() const
{
    return Sender;
}

// Retail: 0x0631d940
void CStateMachineMessage::SetSender(unsigned int sender)
{
    Sender = sender;
}

// Retail: 0x0629fb90
unsigned int CStateMachineMessage::GetReceiver() const
{
    return Receiver;
}

// Retail: 0x06332f40
void CStateMachineMessage::SetReceiver(unsigned int receiver)
{
    Receiver = receiver;
}

// Retail: 0x06263a70
int CStateMachineMessage::GetDeliveryState() const
{
    return DeliveryState;
}

// Retail: 0x06332f50
void CStateMachineMessage::SetDeliveryState(int state)
{
    DeliveryState = state;
}

// Retail: 0x06332f60
float CStateMachineMessage::GetDeliveryTime() const
{
    return DeliveryTime;
}

// Retail: 0x0633bad0
void CStateMachineMessage::SetDeliveryTime(float time)
{
    DeliveryTime = time;
}

// Retail: 0x06263bc0
bool CStateMachineMessage::IsDelivered() const
{
    return Delivered != 0;
}

// Retail: 0x06263bd0
void CStateMachineMessage::SetDelivered(bool delivered)
{
    Delivered = delivered ? 1 : 0;
}

// Retail: 0x06332f70
unsigned int CStateMachineMessage::GenerateUniqueMessageType()
{
    s_UniqueMessageTypeGenerator++;
    return s_UniqueMessageTypeGenerator;
}

// Retail: 0x06332fa0
CSMMChangeState::CSMMChangeState(int newStateVal)
    : CStateMachineMessage()
    , NewState(newStateVal)
{
    MessageType = SMM_CHANGE_STATE;
}

// Retail: 0x06332fd0
CStateMachineMessage* CSMMChangeState::Clone() const
{
    return new CSMMChangeState(*this);
}

// Retail: 0x063331e0
CStateMachine::CStateMachine()
    : m_CurrentState(0)
    , m_PendingState(0)
    , m_PendingChange(0)
{
}

// Retail: 0x06333220
CStateMachine::~CStateMachine()
{
}

// Retail: 0x062d1ad0
int CStateMachine::GetState() const
{
    return m_CurrentState;
}

// Retail: 0x06333230
void CStateMachine::Start()
{
    CSMEventData enterEvent(SMET_ENTER);
    Process(&enterEvent);
}

// A change that was asked for stays.
// Retail: 0x06333260
void CStateMachine::Reset()
{
    m_CurrentState = 0;
    m_PendingState = 0;
}

// Retail: 0x06333270
void CStateMachine::SetState(int newState)
{
    if (newState != m_CurrentState)
    {
        m_PendingState = newState;
        m_PendingChange = 1;
    }
}

// Retail: 0x063339c0
void CStateMachine::Process(const CSMEventData* event)
{
    if (!OnStateEvent(event, m_CurrentState))
        OnStateEvent(event, STATE_MACHINE_ANY_STATE);
    HandleStateChange();
}

// An Exit handler can ask for another state, which is then entered instead.
// Retail: 0x06333a00
void CStateMachine::HandleStateChange()
{
    while (m_PendingChange != 0)
    {
        CSMEventData event(SMET_EXIT);
        OnStateEvent(&event, m_CurrentState);
        m_CurrentState = m_PendingState;
        m_PendingChange = 0;
        event.SetEventType(SMET_ENTER);
        OnStateEvent(&event, m_CurrentState);
    }
}

// Retail: 0x063333a0
CMessageHandler::CMessageHandler(IMessageRouter* router)
    : m_Router(router)
{
    m_HandlerID = m_Router->RegisterHandler(this);
}

// Retail: 0x063333f0
CMessageHandler::~CMessageHandler()
{
    m_Router->UnregisterHandler(this);
}

// Retail: 0x062a66a0
unsigned int CMessageHandler::GetID() const
{
    return m_HandlerID;
}

// Retail: 0x06333410
void CMessageHandler::SendImmediateMessage(CStateMachineMessage* msg, unsigned int target)
{
    m_Router->RouteMessage(msg, 0.0f, target, m_HandlerID, STATE_MACHINE_ANY_STATE);
}

// Retail: 0x06333430
void CMessageHandler::SendDelayedMessage(CStateMachineMessage* msg, float delay, unsigned int target)
{
    m_Router->RouteMessage(msg, delay, target, m_HandlerID, STATE_MACHINE_ANY_STATE);
}

// Retail: 0x06333460
void CMessageHandler::SendDelayedMessageToMe(CStateMachineMessage* msg, float delay, int scope)
{
    m_Router->RouteMessage(msg, delay, m_HandlerID, m_HandlerID, scope);
}

// Retail: 0x06333080
CStateMachineMessageHandler::CStateMachineMessageHandler(IMessageRouter* router)
    : CStateMachine()
    , CMessageHandler(router)
{
}

// Retail: 0x06333480
void CStateMachineMessageHandler::ReceiveMessage(CStateMachineMessage* msg)
{
    CSMMessage event(msg);
    Process(&event);
}

// Retail: 0x063334b0
void CStateMachineMessageHandler::SendDelayedMessageToMe(
    CStateMachineMessage* msg, float delay, SmMessageScope scope, int targetID)
{
    switch (scope)
    {
    case SMMS_SELF:
        m_Router->RouteMessage(msg, delay, m_HandlerID, m_HandlerID, m_CurrentState);
        break;
    case SMMS_BROADCAST:
        m_Router->RouteMessage(msg, delay, m_HandlerID, m_HandlerID, STATE_MACHINE_ANY_STATE);

        break;
    case SMMS_TARGET:
        m_Router->RouteMessage(msg, delay, m_HandlerID, m_HandlerID, targetID);
        break;
    }
}

// Retail: 0x06333530
CStateMachineGroup::CStateMachineGroup(IMessageRouter* router)
    : CStateMachineMessageHandler(router)
{
}

// Retail: 0x06333610
CStateMachineGroup::~CStateMachineGroup()
{
    MachineList::iterator it = m_Machines.begin();
    while (it != m_Machines.end())
    {
        delete *it;
        it = m_Machines.erase(it);
    }
}

// Messages are for the group alone, the members get only the other events.
// Retail: 0x06333840
void CStateMachineGroup::Process(const CSMEventData* event)
{
    if (!OnStateEvent(event, m_CurrentState))
        OnStateEvent(event, STATE_MACHINE_ANY_STATE);
    HandleStateChange();

    RemoveDyingMachines();

    if (event->GetEventType() == SMET_MESSAGE)
        return;

    for (CStateMachineMessageHandler* machine : m_Machines)
        machine->Process(event);

    RemoveDyingMachines();
}

// Takes ownership.
// Retail: 0x06333730
void CStateMachineGroup::AddStateMachine(CStateMachineMessageHandler* handler)
{
    m_Machines.push_back(handler);
    CSMEventData enterEvent(SMET_ENTER);
    handler->Process(&enterEvent);
}

// The machine stays until RemoveDyingMachines, so that a loop over the members can go on.
// Retail: 0x063337a0
void CStateMachineGroup::RemoveStateMachine(const CStateMachineMessageHandler* handler)
{
    for (MachineList::iterator it = m_Machines.begin(); it != m_Machines.end(); ++it)
    {
        if (*it == handler)
        {
            m_DyingMachines.push_back(it);
            return;
        }
    }
}

// Retail: 0x06333800
void CStateMachineGroup::RemoveStateMachine(unsigned int id)
{
    CMessageHandler const* const registered = m_Router->LookupHandlerByID(id);
    RemoveStateMachine(static_cast<const CStateMachineMessageHandler*>(registered));
}

// Retail: 0x06333950
void CStateMachineGroup::RemoveDyingMachines()
{
    std::list<MachineList::iterator>::iterator it = m_DyingMachines.begin();
    while (it != m_DyingMachines.end())
    {
        delete **it;
        m_Machines.erase(*it);
        it = m_DyingMachines.erase(it);
    }
}
