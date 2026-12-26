// pub::AI: the callbacks of missions and NPCs, with the directives and Personality.
//
// Retail: Common.dll, namespace pub::AI.

#pragma once

#include "Exports.h"

#include "INIReader.h"
#include "Csys.h"
#include <cstddef>
#include <cstdint>

#include "PubTypes.h"
#include "Personality.h"
#include "DirectiveOps.h"

namespace pub { namespace AI {

// The AI of a ship reports to this object. Each function has an empty default. There is no virtual
// destructor.
struct CContentCallback  // retail: ContentCallback
{
    // 1 also means "no engage" for a mission, and 3 "combat over".
    enum CSNType
    {
        CSN_ENGAGE = 0,       // a hostile target was found
        CSN_NO_ENGAGE = 2,
        CSN_COMBAT_OVER = 4,
    };

    enum FollowStatusType
    {
        FOLLOW_ENTER_RANGE = 1,
        FOLLOW_LEAVE_RANGE = 2,
    };

    // A ship that guides another one. The names are those of the radio messages.
    enum LeadProgressType
    {
        LEAD_GOTO_POS = 1,           // bc_goto_pos: the other ship comes closer to the destination
        LEAD_GOTO_FLAT = 2,          // bc_goto_flat
        LEAD_GOTO_NEG = 3,           // bc_goto_neg: the other ship flies away from the destination
        LEAD_SELF = 4,              // the other ship is in the formation of the guide, no message
        LEAD_FOLLOW_POS = 5,         // the same while the guide follows the ship, no message
        LEAD_FOLLOW_POS_APP_OFF = 6,   // bc_follow_pos_app_off: closer, but it points away
        LEAD_FOLLOW_FLAT = 7,        // bc_follow_flat
        LEAD_FOLLOW_NEG = 8,         // bc_follow_neg: flies away from the destination
    };

    // bc_enter_near_teth, bc_enter_far_teth and bc_exit_far_teth.
    enum TetherStatusType
    {
        TETHER_ENTER_NEAR = 1,
        TETHER_ENTER_FAR = 2,
        TETHER_EXIT_FAR = 3,
    };

    // The message is gcs_combat_fleereason_tough, _damaged, _noweapons or _other.
    enum FleeReason
    {
        FLEE_REASON_TOUGH = 0,           // too many enemies
        FLEE_REASON_LEADER_FLEEING = 1,
        FLEE_REASON_DAMAGED = 2,         // see FleeWhenHullDamagedPercent
        FLEE_REASON_NO_WEAPONS = 3,
        FLEE_REASON_OTHER = 4,
    };

    enum FleeDestinationType
    {
        FLEE_DEST_NONE = 0,
        // To the object in outParam.
        FLEE_DEST_OBJECT = 1,
        FLEE_DEST_DOCK = 2,     // with the object in outParam
        // To outPosition.
        FLEE_DEST_POINT = 3,
    };

    enum InformationType
    {
        INFO_TYPE0 = 0,
        INFO_TYPE1 = 1,
        INFO_TYPE2 = 2,
    };

    // Guns do not aim at a MISSION ship on their own unless the ship may attack it.
    enum CreationType
    {
        CREATION_ENCOUNTER = 0,
        CREATION_RANDOM_MISSION = 1,
        CREATION_MISSION = 2,
        CREATION_NONE = 3,
    };

    // retail: follow_event
    SHARED_INLINE_API virtual void FollowEvent(WorldObjectID objectID1, WorldObjectID objectID2, FollowStatusType status, float distance) {}
    // retail: tether_object_event
    SHARED_INLINE_API virtual void TetherObjectEvent(WorldObjectID objectID1, WorldObjectID objectID2, TetherStatusType status, const Vector& position) {}
    // retail: lead_object_event
    SHARED_INLINE_API virtual void LeadObjectEvent(WorldObjectID objectID1, WorldObjectID objectID2, LeadProgressType progress, float value, const Vector& position) {}
    // retail: ship_in_sights_event
    SHARED_INLINE_API virtual void ShipInSightsEvent(WorldObjectID objectID) {}
    // retail: request_flee_destination
    SHARED_INLINE_API virtual bool RequestFleeDestination(WorldObjectID objectID, FleeReason reason, FleeDestinationType& outType, Vector& outPosition, WorldObjectID& outParam, float& outFloat) { return false; }
    // retail: information_request
    SHARED_INLINE_API virtual bool InformationRequest(InformationType type, int param, char* buffer) { return false; }
    // retail: scan_state_change
    SHARED_INLINE_API virtual void ScanStateChange(bool scanning) {}
    // retail: combat_state_notification
    SHARED_INLINE_API virtual void CombatStateNotification(CSNType type, WorldObjectID objectID, WorldObjectID targetID) {}
    // retail: combat_drift_event
    SHARED_INLINE_API virtual void CombatDriftEvent() {}
    // retail: get_creation_type
    SHARED_INLINE_API virtual CreationType GetCreationType() const { return CREATION_NONE; }
};

// How a directive has ended.
enum DirectiveResult
{
    DIRECTIVE_RESULT_COMPLETED = 0,
    DIRECTIVE_RESULT_TARGET_LOST = 1,  // only for Guide: the ship or the destination is gone
    DIRECTIVE_RESULT_FAILED = 2,
};

// The AI of a ship calls it when a directive ends. IBehaviorManager does not own it, so remove it
// there before it is deleted.
struct CDirectiveCallback  // retail: DirectiveCallback
{
    virtual void OnDirectiveComplete(int completedBehavior, int directiveResult) = 0;
};

}} // namespace pub::AI
