// Which unread sections and keys of a file INIReader::WarnUnknownNames reports.
//
// Decomp-only: no retail counterpart.

#pragma once

// The value of [Log] warn_unknown_ini_names.
bool UnknownNameWarningsEnabled();

// True for a section or key that a file may have although its reader did not ask for it. key is
// null for a section.
bool IsExpectedUnreadName(char const* section, char const* key);
