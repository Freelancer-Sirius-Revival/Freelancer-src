// Retail: Common.dll, enum StrafeDir.

#pragma once

enum StrafeDir
{
    STRAFE_NONE = 0,
    STRAFE_LEFT = 1,
    STRAFE_RIGHT = 2,
    STRAFE_UP = 3,
    STRAFE_DOWN = 4,

    // Two strafe keys at once, see [Controls] diagonal_strafe in decomp_extended.ini. Freelancer
    // 1.1 does not have these.
    STRAFE_LEFT_UP = 5,
    STRAFE_RIGHT_UP = 6,
    STRAFE_LEFT_DOWN = 7,
    STRAFE_RIGHT_DOWN = 8
};
