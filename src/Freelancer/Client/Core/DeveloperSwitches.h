// The [Developer] section of freelancer.ini: switches for features that Freelancer 1.1 contains but
// never switches on. allow_multiple_instances is read in Main.cpp, missions_cannot_fail in
// Content.dll.
//
// Decomp-only: no retail counterpart.

#pragma once

// The nav map shows its teleport button.
extern bool g_DevNavMapTeleport;

// The nav map draws the outlines of the zones.
extern bool g_DevNavMapZoneOutlines;

// Reads the two switches above, run_when_inactive, menu_layout_frames and the lines `option =
// <name>, <value>`, which set the options of GameOptions.h. Call it after LoadStartupConfig, which
// sets the options to their defaults.
void LoadDeveloperSwitches(const char* iniPath);
