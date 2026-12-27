#include "Global.hpp"

// Decomp port: the player and the object that the damage entry in progress hits, for the plugins.
EXPORT GameClientID g_DmgTo = NO_CLIENT_ID;
EXPORT WorldObjectID g_DmgToSpaceId = NO_OBJECT_ID;

namespace
{
	bool GetObjectType(WorldObjectID spaceId, uint& type)
	{
		return pub::SpaceObj::GetType(spaceId, type) == 0;
	}
} // namespace

/**************************************************************************************************************
Called when a torp/missile/mine/wasp hits a ship
true -> the server leaves out the damage
**************************************************************************************************************/

bool IEngineHook::ExplosionHit(const DecompServerDamageArgs& args)
{
	auto* dmgList = static_cast<DamageList*>(args.Damage);
	const WorldObjectID spaceId = (WorldObjectID)args.ObjectID;
	ShipId inflictorShip = dmgList->GetInflictorID();

	auto [rval, skip] = CallPluginsBefore<int>(HookedCall::IEngine__GuidedHit, spaceId, inflictorShip, dmgList);
	if (skip)
		return rval == 1;

	TRY_HOOK
	{
		const ClientId client = (GameClientID)args.ClientID;
		if (client != NO_CLIENT_ID)
		{ // a player was hit
			const auto clientInflictor = Hk::Client::GetClientIdByShip(inflictorShip);
			if (clientInflictor.has_error())
				return false; // hit by npc

			if (!AllowPlayerDamage(clientInflictor.value(), client))
				return true;

			if (FLHookConfig::i()->general.changeCruiseDisruptorBehaviour &&
			    (dmgList->GetCause() == DamageCause::CRUISE_DISRUPTER || dmgList->GetCause() == DamageCause::FUSE) && !ClientInfo[client].bCruiseActivated)
			{
				dmgList->SetCause(DamageCause::DUMMY_DISRUPTER); // change to sth else, so client won't recognize it as a disruptor
			}
		}
	}
	CATCH_HOOK({})

	return false;
}

/**************************************************************************************************************
Called when the hull or a shield of a ship or solar gets damage
true -> the server leaves out the damage
**************************************************************************************************************/

bool IEngineHook::AddDamageEntry_Before(DecompServerDamageArgs& args)
{
	auto* dmgList = static_cast<DamageList*>(args.Damage);
	const ushort subObjId = static_cast<ushort>(args.SubObjectID);
	const auto fate = DamageEntry::SubObjFate::NONE;

	g_DmgTo = (GameClientID)args.ClientID;
	g_DmgToSpaceId = (WorldObjectID)args.ObjectID;

	bool refused = CallPluginsBefore(HookedCall::IEngine__AddDamageEntry, dmgList, subObjId, args.HitPts, fate);

	TRY_HOOK
	{
		// check if we got damaged by a cd with changed behaviour
		if (!refused && dmgList->GetCause() == DamageCause::DUMMY_DISRUPTER)
		{
			// check if player should be protected (f.e. in a docking cut scene)
			bool fromPlayers = false;
			bool protect = false;
			float hitPtsLimit = 0.0f;
			pub::SpaceObj::GetInvincible((WorldObjectID)args.ObjectID, fromPlayers, protect, hitPtsLimit);
			// if so, suppress the damage
			refused = fromPlayers && protect;
		}

		uint type = 0;
		if (!refused && subObjId == 1 && (dmgList->GetCause() == DamageCause::MISSILE_TORPEDO || dmgList->GetCause() == DamageCause::CRUISE_DISRUPTER) &&
		    GetObjectType((WorldObjectID)args.ObjectID, type) && !(type & OBJ_SHIP_MASK))
		{
			const float damage = args.PreviousHitPts - args.HitPts;
			args.HitPts = std::max(args.PreviousHitPts - damage * FLHookConfig::i()->general.torpMissileBaseDamageMultiplier, 0.0f);
		}

		// npcs always do damage; lets see if player should do damage to other player
		if (!refused && dmgList->IsInflictorAPlayer() && args.ClientID)
		{
			const auto dmgFrom = Hk::Client::GetClientIdByShip(dmgList->GetInflictorID());
			refused = dmgFrom.has_error() || !AllowPlayerDamage(dmgFrom.value(), (GameClientID)args.ClientID);
		}
	}
	CATCH_HOOK({})

	if (refused)
	{
		AddLog(LogType::Normal, LogLevel::Debug, std::format("damage refused(client={} object={} part={})", args.ClientID, args.ObjectID, subObjId));
		g_DmgTo = NO_CLIENT_ID;
		g_DmgToSpaceId = NO_OBJECT_ID;
	}
	return refused;
}

void IEngineHook::AddDamageEntry_After(const DecompServerDamageArgs& args)
{
	auto* dmgList = static_cast<DamageList*>(args.Damage);
	const ushort subObjId = static_cast<ushort>(args.SubObjectID);
	const auto fate = DamageEntry::SubObjFate::NONE;

	TRY_HOOK
	{
		// check for base kill (when hull health = 0)
		if (args.HitPts == 0 && subObjId == 1)
		{
			uint type = 0;
			const auto clientKiller = Hk::Client::GetClientIdByShip(dmgList->GetInflictorID());
			if (clientKiller.has_value() && GetObjectType((WorldObjectID)args.ObjectID, type) && type & (OBJ_DOCKING_RING | OBJ_STATION | OBJ_WEAPONS_PLATFORM))
				BaseDestroyed((WorldObjectID)args.ObjectID, clientKiller.value());
		}

		if (args.ClientID && subObjId == 1) // only save hits on the hull (subObjId=1)
		{
			ClientInfo[(GameClientID)args.ClientID].dmgLast = *dmgList;
		}
	}
	CATCH_HOOK({})

	CallPluginsAfter(HookedCall::IEngine__AddDamageEntry, dmgList, subObjId, args.HitPts, fate);

	g_DmgTo = NO_CLIENT_ID;
	g_DmgToSpaceId = NO_OBJECT_ID;
}

/**************************************************************************************************************
Called when ship was damaged
**************************************************************************************************************/

bool AllowPlayerDamage(ClientId client, ClientId clientTarget)
{
	auto [rval, skip] = CallPluginsBefore<bool>(HookedCall::IEngine__AllowPlayerDamage, client, clientTarget);
	if (skip)
		return rval;

	const auto* config = FLHookConfig::c();

	if (clientTarget != NO_CLIENT_ID)
	{
		// anti-dockkill check
		if (ClientInfo[clientTarget].bSpawnProtected)
		{
			if ((Hk::Time::GetUnixMiliseconds() - ClientInfo[clientTarget].tmSpawnTime) <= config->general.antiDockKill)
				return false; // target is protected
			else
				ClientInfo[clientTarget].bSpawnProtected = false;
		}
		if (ClientInfo[client].bSpawnProtected)
		{
			if ((Hk::Time::GetUnixMiliseconds() - ClientInfo[client].tmSpawnTime) <= config->general.antiDockKill)
				return false; // target may not shoot
			else
				ClientInfo[client].bSpawnProtected = false;
		}

		// no-pvp check
		StarSystemID systemId;
		pub::Player::GetSystem(client, systemId);
		if (std::ranges::find(config->general.noPVPSystemsHashed, systemId) != config->general.noPVPSystemsHashed.end())
			return false;
	}

	return true;
}
