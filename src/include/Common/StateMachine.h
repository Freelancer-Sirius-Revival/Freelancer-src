// State machines, groups of them, and the messages they exchange.
//
// Retail: Common.dll, classes StateMachine, StateMachineMessage and MessageHandler.

#pragma once

#include "Exports.h"
#include "MarshalBuffer.h"

#include <cstddef>
#include <list>

// Enter is sent after a change of the state and at Start, Exit before a change.
enum StateMachineEventType  // retail: STATE_MACHINE_EVENT_TYPE
{
    SMET_NONE           = 0,
    SMET_ENTER          = 1,
    SMET_EXIT           = 2,
    SMET_MESSAGE        = 3,
    SMET_CONTROLLER     = 4,
};

// An event for a state machine.

struct CSMEventData  // retail: SMEventData
{
    COMMON_API CSMEventData(StateMachineEventType type);

    COMMON_API virtual StateMachineEventType GetEventType() const;  // retail: get_event_type

    // retail: is_sm_event
    COMMON_API bool IsSmEvent() const;
    // retail: is_user_event
    COMMON_API bool IsUserEvent() const;

public:
    void SetEventType(StateMachineEventType value) { m_EventType = value; }

private:
    StateMachineEventType m_EventType;
};

struct CSMControllerEvent : CSMEventData  // retail: SMControllerEvent
{
    int         MessageID;  // pub::Controller::Message
    const void* DataPtr;    // the record of the message

    COMMON_API CSMControllerEvent(int messageID, const void* data);
};

class CStateMachineMessage;

struct CSMMessage : CSMEventData  // retail: SMMessage
{
    CStateMachineMessage* Message;

    COMMON_API CSMMessage(CStateMachineMessage* msg);
};

enum SmMessageScope  // retail: SM_MESSAGE_SCOPE
{
    SMMS_BROADCAST  = 0,
    SMMS_SELF       = 1,
    SMMS_TARGET     = 2,
};

// For a message: it is delivered in every state. For OnStateEvent: the current state did not handle
// the event.
constexpr int STATE_MACHINE_ANY_STATE = -1;

class CStateMachineMessage  // retail: StateMachineMessage
{
public:
    COMMON_API CStateMachineMessage();
    COMMON_API CStateMachineMessage(unsigned int type);
    COMMON_API CStateMachineMessage(float deliveryTime, unsigned int type, unsigned int sender,
                                   unsigned int receiver, int state);
    COMMON_API virtual ~CStateMachineMessage();
    // retail: clone
    COMMON_API virtual CStateMachineMessage* Clone() const;

    // Returns null when there is no memory, and the constructor is not called then.
    COMMON_API static void* operator new(size_t size) noexcept;
    COMMON_API static void operator delete(void* ptr);

    // retail: get_message_type
    COMMON_API unsigned int GetMessageType() const;
    // retail: set_message_type
    COMMON_API void SetMessageType(unsigned int type);
    // retail: get_sender
    COMMON_API unsigned int GetSender() const;
    // retail: set_sender
    COMMON_API void SetSender(unsigned int sender);
    // retail: get_receiver
    COMMON_API unsigned int GetReceiver() const;
    // retail: set_receiver
    COMMON_API void SetReceiver(unsigned int receiver);
    // retail: get_delivery_state
    COMMON_API int GetDeliveryState() const;
    // retail: set_delivery_state
    COMMON_API void SetDeliveryState(int state);
    // retail: get_delivery_time
    COMMON_API float GetDeliveryTime() const;
    // retail: set_delivery_time
    COMMON_API void SetDeliveryTime(float time);
    // retail: is_delivered
    COMMON_API bool IsDelivered() const;
    // retail: set_delivered
    COMMON_API void SetDelivered(bool delivered);
    // retail: set_delivery_options
    COMMON_API void SetDeliveryOptions(float time, unsigned int sender,
                                         unsigned int receiver, int state);

    COMMON_API static unsigned int GenerateUniqueMessageType();

    unsigned int  MessageType;
    unsigned int  Sender;
    unsigned int  Receiver;
    int           DeliveryState;
    float         DeliveryTime;
    unsigned char Delivered;

private:
    // retail: s_unique_message_type_generator
    COMMON_API static unsigned int s_UniqueMessageTypeGenerator;
};

class CSMMChangeState : public CStateMachineMessage  // retail: SMMChangeState
{
public:
    COMMON_API CSMMChangeState(int newStateVal);
    // retail: clone
    COMMON_API virtual CStateMachineMessage* Clone() const override;

    int NewState;
};

// Delivers messages between handlers. RegisterHandler returns the id of the handler.

class CMessageHandler;

class IMessageRouter
{
public:
    virtual void RouteMessage(CStateMachineMessage* msg, float delay,
                              unsigned int target, unsigned int sender,
                              int scope) = 0;
    virtual unsigned int RegisterHandler(CMessageHandler* handler) = 0;
    virtual void UnregisterHandler(const CMessageHandler* handler) = 0;
    virtual CMessageHandler* LookupHandlerByID(unsigned int id) = 0;
};

class CMessageHandler  // retail: MessageHandler
{
public:
    COMMON_API virtual ~CMessageHandler();
    virtual void ReceiveMessage(CStateMachineMessage* msg) = 0;

    COMMON_API CMessageHandler(IMessageRouter* router);

    COMMON_API unsigned int GetID() const;  // retail: get_id

protected:
    // retail: send_immediate_message
    COMMON_API virtual void SendImmediateMessage(CStateMachineMessage* msg, unsigned int target);
    // retail: send_delayed_message
    COMMON_API virtual void SendDelayedMessage(CStateMachineMessage* msg, float delay, unsigned int target);
    // retail: send_delayed_message_to_me
    COMMON_API virtual void SendDelayedMessageToMe(CStateMachineMessage* msg, float delay, int scope);

    IMessageRouter* m_Router;
    unsigned int    m_HandlerID;
};

class CStateMachine  // retail: StateMachine
{
public:
    COMMON_API virtual ~CStateMachine();
    // retail: process
    COMMON_API virtual void Process(const CSMEventData* event);

    // True when the event was handled. state is the current state, or STATE_MACHINE_ANY_STATE when
    // the current state did not handle the event.
    virtual bool OnStateEvent(const CSMEventData* event, const int& state) = 0;

    COMMON_API CStateMachine();

    // retail: get_state
    COMMON_API int GetState() const;
    COMMON_API void Start();                                            // retail: start
    COMMON_API void Reset();                                            // retail: reset

protected:
    // An Enter handler can ask for another change.
    // retail: handle_state_change
    COMMON_API virtual void HandleStateChange();
    // retail: set_state
    COMMON_API void SetState(int newState);

    int           m_CurrentState;
    int           m_PendingState;
    unsigned char m_PendingChange;
};

// retail: StateMachineMessageHandler
class CStateMachineMessageHandler : public CStateMachine, public CMessageHandler
{
public:
    COMMON_API CStateMachineMessageHandler(IMessageRouter* router);

    // retail: receive_message
    COMMON_API virtual void ReceiveMessage(CStateMachineMessage* msg) override;

protected:
    // retail: send_delayed_message_to_me
    COMMON_API void SendDelayedMessageToMe(CStateMachineMessage* msg, float delay,
                                               SmMessageScope scope, int targetID);
};

// A state machine that passes its events on to its members. The pointer overload of
// RemoveStateMachine must be declared first.

class CStateMachineGroup : public CStateMachineMessageHandler  // retail: StateMachineGroup
{
public:
    COMMON_API virtual ~CStateMachineGroup();

    COMMON_API CStateMachineGroup(IMessageRouter* router);

    // retail: add_state_machine
    COMMON_API virtual void AddStateMachine(CStateMachineMessageHandler* handler);
    // The machine is removed after the current pass and can still receive events in it.
    // retail: remove_state_machine
    COMMON_API virtual void RemoveStateMachine(const CStateMachineMessageHandler* handler);
    // retail: remove_state_machine
    COMMON_API virtual void RemoveStateMachine(unsigned int id);

protected:
    // retail: process
    COMMON_API virtual void Process(const CSMEventData* event) override;
    // retail: remove_dying_machines
    COMMON_API void RemoveDyingMachines();

    typedef std::list<CStateMachineMessageHandler*> MachineList;

    MachineList                     m_Machines;
    std::list<MachineList::iterator> m_DyingMachines;
};
