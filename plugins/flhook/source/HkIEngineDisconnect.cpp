#include "Global.hpp"

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

// Decomp port: the server asks this when the connection of a client is gone (CONNECTION_LOST). It
// keeps the player and its client id for the returned time in milliseconds and then logs the player
// out itself, so FLHook has no timer for it.
uint DisconnectPacketSent(ClientId client)
{
	TRY_HOOK
	{
		WorldObjectID ship = NO_OBJECT_ID;
		pub::Player::GetShip(client, ship);
		if (const uint delay = FLHookConfig::i()->general.disconnectDelay; delay && ship != NO_OBJECT_ID)
		{ // in space
			ClientInfo[client].tmF1TimeDisconnect = Hk::Time::GetUnixMiliseconds() + delay;
			return delay;
		}
	}
	CATCH_HOOK({})

	return 0;
}
