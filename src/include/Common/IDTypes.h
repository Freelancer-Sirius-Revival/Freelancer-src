// The types of the IDs. Files, packets, log lines and the plugin interface carry an ID as a plain
// number. The code converts it there with a cast: (StarSystemID)number, (unsigned int)systemID.
//
// Decomp-only: no retail counterpart.

#pragma once

// A star system: CreateID of its nickname.
enum class StarSystemID : unsigned int
{
};

// No star system, also for an object that leads to none.
constexpr StarSystemID NO_SYSTEM_ID = (StarSystemID)0;
