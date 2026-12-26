// Tests for the events of the random mission state machines.
//
// Retail: Content.dll, inline.

#pragma once

#include "RandomMissionRuntime.h"
#include "Common/StateMachine.h"
#include "Server/Controller.h"

// True for a message to every state or to the current state.
inline bool RmIsForCurrentState(const CStateMachine* machine, const CStateMachineMessage* message)
{
    return message->DeliveryState == -1 || machine->GetState() == message->DeliveryState;
}

// The message of this type for the current state, else null.
inline const CStateMachineMessage* RmMessageOf(const CStateMachine* machine,
                                               const CSMEventData* event, unsigned int type)
{
    if (event->GetEventType() != SMET_MESSAGE)
        return nullptr;
    const CStateMachineMessage* message = static_cast<const CSMMessage*>(event)->Message;
    if (!RmIsForCurrentState(machine, message))
        return nullptr;
    if (message->MessageType != type)
        return nullptr;
    return message;
}

inline bool IsRmMessage(const CStateMachine* machine, const CSMEventData* event,
                        const unsigned int& type)
{
    if (event->GetEventType() != SMET_MESSAGE)
        return false;
    const CStateMachineMessage* message = static_cast<const CSMMessage*>(event)->Message;
    return RmIsForCurrentState(machine, message) && message->MessageType == type;
}

// The fired message of the trigger with this cookie, else null.
inline const CRmTriggerFiredMessage* RmFiredTriggerOf(const CStateMachine* machine,
                                                      const CSMEventData* event,
                                                      unsigned int cookie)
{
    const CStateMachineMessage* message = RmMessageOf(machine, event, RM_MSG_TRIGGER_FIRED);
    if (message == nullptr)
        return nullptr;
    const CRmTriggerFiredMessage* fired = static_cast<const CRmTriggerFiredMessage*>(message);
    if (fired->Cookie != cookie)
        return nullptr;
    return fired;
}

// The event of this controller message, else null. ControllerID holds the id of the message.
inline const CSMControllerEvent* RmControllerOf(const CSMEventData* event,
                                                pub::Controller::Message messageID)
{
    if (event->GetEventType() != SMET_CONTROLLER)
        return nullptr;
    const CSMControllerEvent* controller = static_cast<const CSMControllerEvent*>(event);
    if ((pub::Controller::Message)controller->ControllerID != messageID)
        return nullptr;
    return controller;
}

inline bool IsRmControllerEvent(const CSMEventData* event, pub::Controller::Message messageID)
{
    if (event->GetEventType() != SMET_CONTROLLER)
        return false;
    return (pub::Controller::Message)static_cast<const CSMControllerEvent*>(event)->ControllerID ==
           messageID;
}

inline bool RmIsEnterEvent(const CSMEventData* event)
{
    return event->GetEventType() < SMET_CONTROLLER && event->GetEventType() == SMET_ENTER;
}
