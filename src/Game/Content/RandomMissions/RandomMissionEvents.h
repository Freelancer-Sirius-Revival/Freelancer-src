// Tests for the events of the random mission state machines.
//
// Retail: Content.dll, inline.

#pragma once

#include "RandomMissionRuntime.h"
#include "Common/StateMachine.h"
#include "Server/Controller.h"

// True for a message to every state or to the current state.
inline bool RmIsForCurrentState(CStateMachine const* machine, CStateMachineMessage const* message)
{
    return message->DeliveryState == -1 || machine->GetState() == message->DeliveryState;
}

// The message of this type for the current state, else null.
inline CStateMachineMessage const* RmMessageOf(CStateMachine const* machine,
                                               CSMEventData const* event, unsigned int type)
{
    if (event->GetEventType() != SMET_MESSAGE)
        return nullptr;
    CStateMachineMessage const* message = static_cast<CSMMessage const*>(event)->Message;
    if (!RmIsForCurrentState(machine, message))
        return nullptr;
    if (message->MessageType != type)
        return nullptr;
    return message;
}

inline bool IsRmMessage(CStateMachine const* machine, CSMEventData const* event,
                        unsigned int const& type)
{
    if (event->GetEventType() != SMET_MESSAGE)
        return false;
    CStateMachineMessage const* message = static_cast<CSMMessage const*>(event)->Message;
    return RmIsForCurrentState(machine, message) && message->MessageType == type;
}

// The fired message of the trigger with this cookie, else null.
inline CRmTriggerFiredMessage const* RmFiredTriggerOf(CStateMachine const* machine,
                                                      CSMEventData const* event,
                                                      unsigned int cookie)
{
    CStateMachineMessage const* message = RmMessageOf(machine, event, RM_MSG_TRIGGER_FIRED);
    if (message == nullptr)
        return nullptr;
    CRmTriggerFiredMessage const* fired = static_cast<CRmTriggerFiredMessage const*>(message);
    if (fired->Cookie != cookie)
        return nullptr;
    return fired;
}

// The event of this controller message, else null. ControllerID holds the id of the message.
inline CSMControllerEvent const* RmControllerOf(CSMEventData const* event,
                                                pub::Controller::Message messageID)
{
    if (event->GetEventType() != SMET_CONTROLLER)
        return nullptr;
    CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
    if ((pub::Controller::Message)controller->ControllerID != messageID)
        return nullptr;
    return controller;
}

inline bool IsRmControllerEvent(CSMEventData const* event, pub::Controller::Message messageID)
{
    if (event->GetEventType() != SMET_CONTROLLER)
        return false;
    return (pub::Controller::Message)static_cast<CSMControllerEvent const*>(event)->ControllerID ==
           messageID;
}

inline bool RmIsEnterEvent(CSMEventData const* event)
{
    return event->GetEventType() < SMET_CONTROLLER && event->GetEventType() == SMET_ENTER;
}
