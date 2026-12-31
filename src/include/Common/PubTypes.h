// The enums of the AI commands and of the docking berths.
//
// Retail: Common.dll, namespace pub::AI.

#pragma once

#include "Exports.h"

#include "INIReader.h"
#include "Csys.h"
#include <cstddef>
#include <cstdint>

typedef unsigned int Uint;

enum FormationRtype  // retail: FORMATION_RTYPE
{
    FORMATION_RTYPE_OK = 0,
    FORMATION_RTYPE_SELF = -1,
    FORMATION_RTYPE_NOT_LEADER = -2,
    FORMATION_RTYPE_NOT_FOUND = -3,
    FORMATION_RTYPE_LEADER_NOT_FOUND = -4,
    FORMATION_RTYPE_FULL = -5,
    FORMATION_RTYPE_REFUSED = -8,
    FORMATION_RTYPE_DOCK_TARGET_LOCKED = -9
};

// What a goto flies to.
enum GotoKind
{
    GOTO_KIND_OBJECT = 0,   // CDirectiveGotoOp::TargetID
    GOTO_KIND_POINT = 1,    // CDirectiveGotoOp::Destination
    GOTO_KIND_SPLINE = 2,   // CDirectiveGotoOp::SplineP0 to SplineP3
    GOTO_KIND_NONE = 3,     // the start value, not valid in a directive
};

// The kinds of docking places. An archetype gives them with docking_sphere, and Content's Launch
// directive with a keyword.
enum TerminalType  // retail: TERMINAL_TYPE
{
    TERM_NONE = 0,
    TERM_BERTH = 1,
    TERM_PAD = 2,           // Launch keyword PAD; docking_sphere "pad" is TERM_RING
    TERM_MOOR_SMALL = 3,
    TERM_MOOR_MEDIUM = 4,
    TERM_MOOR_LARGE = 5,
    TERM_RING = 6,
    TERM_JUMP = 7,
    TERM_AIRLOCK = 8,
};

// Whether a docking sphere of this type is a mooring point.
constexpr bool IsMooringTerminal(unsigned int type)
{
    return type == TERM_MOOR_SMALL || type == TERM_MOOR_MEDIUM || type == TERM_MOOR_LARGE;
}

// The key formation_exit_mode of a pilot's [FormationBlock].
enum FormationExitMode
{
    FORMATION_EXIT_BREAK_AWAY_FROM_CENTER = 0,
    FORMATION_EXIT_BREAK_AWAY_FROM_CENTER_AFTERBURNER = 1,
    FORMATION_EXIT_BRAKE_REVERSE = 2,
    FORMATION_EXIT_OUTRUN = 3,
    FORMATION_EXIT_NOTHING = 5,                         // the default
};

namespace pub { namespace AI {

enum OpType  // retail: OP_TYPE
{
    OP_TYPE_SET_PERSONALITY_PARAMS          = 0,
    OP_TYPE_SET_ZONE_BEHAVIOR_PARAMS         = 1,
    OP_TYPE_SET_FLAG_PARAMS                 = 2,
    OP_TYPE_DIRECTIVE_GOTO_OP                = 3,
    OP_TYPE_DIRECTIVE_FOLLOW_OP              = 4,
    OP_TYPE_DIRECTIVE_TRAIL_OP               = 5,
    OP_TYPE_DIRECTIVE_STRAFE_OP              = 6,
    OP_TYPE_DIRECTIVE_FACE_OP                = 7,
    OP_TYPE_DIRECTIVE_RAM_OP                 = 8,
    OP_TYPE_DIRECTIVE_TRACTOR_BEAM_OP         = 9,
    OP_TYPE_DIRECTIVE_EVADE_OP               = 10,
    OP_TYPE_DIRECTIVE_DRASTIC_EVADE_OP        = 11,
    OP_TYPE_DIRECTIVE_DELAY_OP               = 12,
    OP_TYPE_DIRECTIVE_DOCK_OP                = 13,
    OP_TYPE_DIRECTIVE_LAUNCH_OP              = 14,
    OP_TYPE_DIRECTIVE_INSTANT_TRADELANE_OP    = 15,
    OP_TYPE_DIRECTIVE_FORMATION_OP           = 16,
    OP_TYPE_DIRECTIVE_GUIDE_OP               = 17,
    OP_TYPE_DIRECTIVE_WAIT_FOR_SHIP           = 18,
    OP_TYPE_DIRECTIVE_WAIT_FOR_PLAYER_MANEUVER_OP = 19,
    OP_TYPE_DIRECTIVE_IDLE_OP                = 20,
    OP_TYPE_DIRECTIVE_CANCEL_OP              = 21,
};

// The answers of SubmitState and SubmitDirective.
// - OP_R_TYPE_SUCCESS: SubmitState has set the personality
// - OP_R_TYPE_ACCEPTED: the directive or its priority was set
// - OP_R_TYPE_DIRECTIVE_BUSY: the object already has a directive
// - OP_R_TYPE_NO_DIRECTIVE: there is no directive to change
// - OP_R_TYPE_BAD_ID: the id is 0. SubmitState also returns it for an unknown object and after every
//   state except the personality
// - OP_R_TYPE_INVALID: wrong values, or an object that cannot follow the directive
enum OpRtype  // retail: OP_RTYPE
{
    OP_R_TYPE_SUCCESS = 0,
    OP_R_TYPE_ACCEPTED = 1,
    OP_R_TYPE_DIRECTIVE_BUSY = 2,
    OP_R_TYPE_NO_DIRECTIVE = 3,
    OP_R_TYPE_BAD_ID = 4,
    OP_R_TYPE_INVALID = 5,
};

enum ScanResponse
{
    SCAN_RESP_NONE = 0,
    SCAN_RESP_FRIENDLY = 1,
    SCAN_RESP_HOSTILE = 2,
    SCAN_RESP_NEUTRAL = 3,
};

enum DirectivePriority
{
    DIR_PRI_NONE = 0,
    DIR_PRI_LOW = 1,
    DIR_PRI_NORMAL = 2,
    DIR_PRI_HIGH = 3,
    DIR_PRI_CRITICAL = 4,
};

class CBaseOp;
struct CContentCallback;
struct CDirectiveCallback;

}} // namespace pub::AI
