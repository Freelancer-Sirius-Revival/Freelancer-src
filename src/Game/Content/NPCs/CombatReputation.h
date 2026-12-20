// Damage, kills and nearby conflicts affect individual attitudes and faction reputation.
// Retail: Content.dll.

#pragma once

class CContentSpaceObj;
struct ObjectDamagedMessage;

// Repeated hits can warn the player, then provoke the victim and its formation.
void __cdecl HandleDamageReputation(ObjectDamagedMessage const* event);
void __cdecl OnDamageReputation(ObjectDamagedMessage const* event);

// Apply the victim faction's destruction penalty and its allies' empathy changes.
// killerID is the killer or the player who dealt the most damage.
void __cdecl ApplyKillReputation(CContentSpaceObj const* ship, unsigned int const* killerID);

// On each heartbeat, inspect conflicts between nearby allies and their opponents.
// The scan skips mission objects in single player and trade lane traffic in both modes.
void __cdecl UpdateNpcReputations(float heartbeatPeriod);
void __cdecl OnHeartbeatReputation(float heartbeatPeriod);
