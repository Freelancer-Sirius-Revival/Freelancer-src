// The setting for INIReader::WarnUnknownNames and the search in its table.
//
// Decomp-only: no retail counterpart.

#include "UnknownNamesInternal.h"

#include "Common/DecompExtended.h"
#include "Common/INIReader.h"
#include "DACOM/CallDacomStricmp.h"

#include <ctype.h>

#include <set>
#include <string>

namespace
{
    bool s_WarnUnknownNames = true;

    const DecompExtended::Key UNKNOWN_NAME_KEYS[] = {
        DecompExtended::Bool("Log", "warn_unknown_ini_names", &s_WarnUnknownNames, true,
                           DecompExtended::SIDE_BOTH,
                           "Warning is logged when a game data file has a section or key that "
                           "the game does not know, usually a typing error in a mod. It names "
                           "the file and the line. false: such lines are skipped without a "
                           "message, as in the original."),
    };

    DecompExtended::Registration s_UnknownNameKeysRegistration(UNKNOWN_NAME_KEYS);

    // The names that the log has already.
    std::set<std::string> s_LoggedNames;

    // A line of dashes between two parts of a file is no key.
    bool HasLetterOrDigit(const char* name)
    {
        for (const char* cursor = name; *cursor != '\0'; cursor += 1)
        {
            if (isalnum((unsigned char)*cursor))
                return true;
        }
        return false;
    }

    // For the many names that a server skips: most rows differ in the first letter.
    bool IsSameName(const char* left, const char* right)
    {
        return tolower((unsigned char)left[0]) == tolower((unsigned char)right[0]) &&
               CallDacomStricmp(left, right) == 0;
    }
} // namespace

bool UnknownNameWarningsEnabled()
{
    return s_WarnUnknownNames;
}

bool IsExpectedUnreadName(const UnreadName* names, unsigned int count, const char* section,
                          const char* key)
{
    if (!HasLetterOrDigit(key != nullptr ? key : section))
        return true;

    for (unsigned int index = 0; index < count; index += 1)
    {
        const UnreadName& row = names[index];
        const bool isKeyRow = row.Key != WHOLE_SECTION;
        if (isKeyRow != (key != nullptr) || (isKeyRow && !IsSameName(row.Key, key)))
            continue;
        if (row.Section == EVERY_SECTION || IsSameName(row.Section, section))
            return true;
    }
    return false;
}

bool IsFirstUnknownName(const std::string& place)
{
    return s_LoggedNames.insert(place).second;
}
