// How damage, kills and nearby fights change the attitude of single objects and the reputation
// with factions.
// Retail: Content.dll.

#pragma once

class CContentSpaceObj;
enum class WorldObjectID : unsigned int;  // Common/IDTypes.h
struct ObjectDamagedMessage;

// Repeated hits can warn the player, then provoke the victim and its formation.
void __cdecl HandleDamageReputation(ObjectDamagedMessage const* event);
void __cdecl OnDamageReputation(ObjectDamagedMessage const* event);

// The faction of the victim and its allies think less of the killer. For a kill without a killer,
// killerID is the player who did the most damage.
void __cdecl ApplyKillReputation(CContentSpaceObj const* ship, WorldObjectID killerID);

// NPCs near a player turn against the enemies of their friends. Ships in trade lanes are left
// out, in single player also mission ships.
void __cdecl UpdateNpcReputations(float heartbeatPeriod);
void __cdecl OnHeartbeatReputation(float heartbeatPeriod);
