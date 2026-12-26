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
                        unsigned int type)
{
    return RmMessageOf(machine, event, type) != nullptr;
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

inline bool IsRmControllerEvent(const CSMEventData* event, pub::Controller::Message messageID)
{
    if (event->GetEventType() != SMET_CONTROLLER)
        return false;
    return (pub::Controller::Message)static_cast<const CSMControllerEvent*>(event)->MessageID == messageID;
}

// The record of the controller message MESSAGE; null for every other event.
template <pub::Controller::Message MESSAGE>
const typename pub::Controller::MessageRecord<MESSAGE>::Type* RmRecordOf(const CSMEventData* event)
{
    if (!IsRmControllerEvent(event, MESSAGE))
        return nullptr;
    return &pub::Controller::ReadMessage<MESSAGE>(static_cast<const CSMControllerEvent*>(event)->DataPtr);
}

inline bool RmIsEnterEvent(const CSMEventData* event)
{
    return event->GetEventType() < SMET_CONTROLLER && event->GetEventType() == SMET_ENTER;
}

inline bool RmIsExitEvent(const CSMEventData* event)
{
    return event->GetEventType() < SMET_CONTROLLER && event->GetEventType() == SMET_EXIT;
}
