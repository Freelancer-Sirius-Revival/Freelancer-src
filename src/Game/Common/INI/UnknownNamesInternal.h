// The setting for INIReader::WarnUnknownNames and the search in its table.
//
// Decomp-only: no retail counterpart.

#pragma once

#include <string>

struct UnreadName;

// The value of [Log] warn_unknown_ini_names.
bool UnknownNameWarningsEnabled();

// True for a name in the table and for a name without a letter or digit. key is null for a section.
bool IsExpectedUnreadName(UnreadName const* names, unsigned int count, char const* section,
                          char const* key);

// False when the function got the same text before. Some files are read several times.
bool IsFirstUnknownName(std::string const& place);
