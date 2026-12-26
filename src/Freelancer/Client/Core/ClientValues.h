// The values of the client that a plugin reads and writes by name (GetValue and SetValue of
// Decomp/PluginClient.h). Settings of decomp_extended.ini are not among them.
//
// Decomp-only: no retail counterpart.

#pragma once

// Writes the value as text, cut at capacity. Returns the length of the whole text, or -1 for an
// unknown name.
int ClientValueGet(const char* name, char* buffer, unsigned int capacity);

// Takes a number, or for a switch 1/0, true/false or on/off. False for an unknown name or a wrong
// text.
bool ClientValueSet(const char* name, const char* text);

bool ClientValueExists(const char* name);
