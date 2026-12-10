// The version of the port. It is shown after the game's version in the main menu. The game's
// own version (the product version of the exe) is what servers announce and clients compare
// and stays as it is.

#pragma once

namespace PortVersion
{
    constexpr unsigned int MAJOR = 1;
    constexpr unsigned int MINOR = 0;

    // The text appended to the menu's version line, with MAJOR and MINOR as its arguments.
    constexpr wchar_t MENU_SUFFIX_FORMAT[] = L" PORT %u.%u";
} // namespace PortVersion
