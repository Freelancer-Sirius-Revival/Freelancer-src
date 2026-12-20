// The runtime values of the client that a plugin reads and writes by name (GetValue / SetValue of
// Decomp/PluginClient.h): values that are not settings of decomp_extended.ini.
//
// Decomp-only: no retail counterpart.

#pragma once

// Writes the value's text into buffer (cut at capacity, always zero-terminated). Returns the
// length of the full text, or -1 for an unknown name.
int ClientValueGet(char const* name, char* buffer, unsigned int capacity);

// Sets the value from text: a number, or for a switch 1/0, true/false, on/off. Returns false for
// an unknown name or a text the value does not take.
bool ClientValueSet(char const* name, char const* text);

// A value of this name exists.
bool ClientValueExists(char const* name);
