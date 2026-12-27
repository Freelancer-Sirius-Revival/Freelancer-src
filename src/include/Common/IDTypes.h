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

// A player's connection to the server: the server counts from 1. The server calls it session, and the
// content calls it player.
enum class GameClientID : unsigned int
{
};

// No player, also for an object that no player flies.
constexpr GameClientID NO_CLIENT_ID = (GameClientID)0;

// An object in space: CreateID of the nickname of a solar, or a number that FLIDMaker gives a new
// object.
enum class WorldObjectID : unsigned int
{
};

// No object.
constexpr WorldObjectID NO_OBJECT_ID = (WorldObjectID)0;

// A base: CreateID of its nickname.
enum class UniverseBaseID : unsigned int
{
};

// No base, also for a player in space.
constexpr UniverseBaseID NO_BASE_ID = (UniverseBaseID)0;

// A room of a base: MakeLocationID of the base and the nickname of the room.
enum class BaseRoomID : unsigned int
{
};

// No room.
constexpr BaseRoomID NO_ROOM_ID = (BaseRoomID)0;

// An archetype of a ship, a solar or equipment: CreateID of its nickname.
enum class GameArchetypeID : unsigned int
{
};

// No archetype.
constexpr GameArchetypeID NO_ARCHETYPE_ID = (GameArchetypeID)0;

// A good that bases trade: CreateID of its nickname. Good2Arch and Arch2Good convert it to and from
// an archetype.
enum class TradeGoodID : unsigned int
{
};

// No good.
constexpr TradeGoodID NO_GOOD_ID = (TradeGoodID)0;

// A faction: MakeID of its nickname. The value for no faction is NO_AFFILIATION in
// Common/Reputation.h.
enum class ReputationGroupID : unsigned int
{
};

// A group of players: the server counts from 1.
enum class PlayerGroupID : unsigned int
{
};

// No group, also for a player alone.
constexpr PlayerGroupID NO_PLAYER_GROUP_ID = (PlayerGroupID)0;

// A controller of Content.dll: a number that FLIDMaker gives it. The ID of a story or random mission
// is that of its controller, also on the client.
enum class ContentControllerID : unsigned int
{
};

// No controller. For a player or a group: no mission.
constexpr ContentControllerID NO_CONTROLLER_ID = (ContentControllerID)0;

// A zone of a star system: CreateID of its nickname.
enum class SpaceZoneID : unsigned int
{
};

// No zone.
constexpr SpaceZoneID NO_ZONE_ID = (SpaceZoneID)0;

// A voice: CreateID of the nickname of a [Voice] section.
enum class VoiceProfileID : unsigned int
{
};

// No voice. A message without one takes the voice of its sender.
constexpr VoiceProfileID NO_VOICE_ID = (VoiceProfileID)0;

// A line that a voice speaks: CreateID of the msg of a [Sound] section. Every voice can have a line
// with this name.
enum class VoiceLineID : unsigned int
{
};

// No line.
constexpr VoiceLineID NO_LINE_ID = (VoiceLineID)0;

// A formation of ships in space: a running number from AllocateFormationID in Content. A
// [Formation] of formations.ini has another ID, CreateID of its nickname.
enum class ShipFormationID : unsigned int
{
};

// No formation.
constexpr ShipFormationID NO_FORMATION_ID = (ShipFormationID)0xffffffff;
