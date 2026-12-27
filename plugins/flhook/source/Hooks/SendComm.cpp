#include <Global.hpp>

// Decomp port: called for each line in which an NPC speaks to or about a player; no text of
// content.dll is patched.
void IEngineHook::CallSign(DecompServerCallSignArgs& args)
{
	const auto& ci = ClientInfo[(GameClientID)args.ClientID];
	const auto* conf = FLHookConfig::c();

	// No formation: the player's numbers are not drawn yet.
	if (!conf->callsign.disableRandomisedFormations && ci.formationTag != 0)
	{
		args.Formation = static_cast<int>(ci.formationTag);
		args.Number = static_cast<int>(ci.formationNumber1);
		args.SecondNumber = static_cast<int>(ci.formationNumber2);
	}

	if (!conf->callsign.disableUsingAffiliationForCallsign)
	{
		// The faction of the player.
		args.Faction[0] = '\0';
	}
}
