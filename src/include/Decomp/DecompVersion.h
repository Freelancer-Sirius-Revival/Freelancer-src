// The version of the decomp. It is shown after the game's version in the main menu, through the
// text DecompStrings::MENU_VERSION_SUFFIX. The game's own version (the product version of the
// exe) is what servers announce and clients compare and stays as it is.

#pragma once

namespace DecompVersion
{
    constexpr unsigned int MAJOR = 1;
    constexpr unsigned int MINOR = 2;
    constexpr unsigned int PATCH = 1;
} // namespace DecompVersion
