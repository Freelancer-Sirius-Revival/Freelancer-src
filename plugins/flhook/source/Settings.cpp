#include "Global.hpp"
#include <refl.hpp>

///////////////////////////////////////////////////////////////////////////////////////////////////////////////
// setting variables

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

std::string FLHookConfig::File()
{
	return "FLHook.json";
}

void LoadSettings()
{
	auto config = Serializer::JsonToObject<FLHookConfig>();

	if (!config.socket.encryptionKey.empty())
	{
		// Bug fix: every rehash leaked the old context. Open connections keep theirs until they end.
		config.socket.bfCTX = std::shared_ptr<BLOWFISH_CTX>(new BLOWFISH_CTX,
		    [](BLOWFISH_CTX* ctx) {
			    SecureZeroMemory(ctx, sizeof(BLOWFISH_CTX));
			    delete ctx;
		    });
		Blowfish_Init(config.socket.bfCTX.get(),
		    reinterpret_cast<unsigned char*>(config.socket.encryptionKey.data()),
		    static_cast<int>(config.socket.encryptionKey.length()));
	}

	// NoPVP
	config.general.noPVPSystemsHashed.clear();
	for (const auto& system : config.general.noPVPSystems)
	{
		// Bug fix: the server has not read its systems yet, so GetSystemID found none before a rehash.
		config.general.noPVPSystemsHashed.emplace_back((StarSystemID)CreateID(system.c_str()));
	}

	// No Beam Bases
	config.general.noBeamBasesHashed.clear();
	for (auto base : config.general.noBeamBases)
	{
		// Decomp port: FLHook's own list has some nicknames in square brackets.
		std::erase_if(base, [](char ch) { return ch == '[' || ch == ']'; });
		config.general.noBeamBasesHashed.emplace_back((UniverseBaseID)CreateID(base.c_str()));
	}

	auto ptr = std::make_unique<FLHookConfig>(config);
	FLHookConfig::i(&ptr);
}

#ifndef CORE_REFL
	#define CORE_REFL
REFL_AUTO(type(FLHookConfig::General), field(antiDockKill), field(antiF1), field(changeCruiseDisruptorBehaviour), field(debugMode), field(consoleWindow),
    field(disableCharfileEncryption), field(disconnectDelay), field(disableNPCSpawns), field(localTime), field(maxGroupSize), field(persistGroup),
    field(reservedSlots), field(torpMissileBaseDamageMultiplier), field(logPerformanceTimers), field(chatSuppressList), field(noPVPSystems),
    field(antiBaseIdle), field(antiCharMenuIdle), field(noBeamBases), field(tempBansEnabled));
REFL_AUTO(type(FLHookConfig::Plugins), field(loadAllPlugins), field(plugins));
REFL_AUTO(type(FLHookConfig::Socket), field(activated), field(bindAddress), field(port), field(wPort), field(ePort), field(eWPort), field(encryptionKey), field(passRightsMap));
REFL_AUTO(type(FLHookConfig::Message), field(defaultLocalChat), field(echoCommands), field(suppressInvalidCommands), field(dieMsg), field(dockingMessages));
REFL_AUTO(type(FLHookConfig::MsgStyle), field(msgEchoStyle), field(deathMsgStyle), field(deathMsgStyleSys), field(kickMsgPeriod), field(kickMsg),
    field(userCmdStyle), field(adminCmdStyle), field(deathMsgTextAdminKill), field(deathMsgTextPlayerKill), field(deathMsgTextSelfKill), field(deathMsgTextNPC),
    field(deathMsgTextSuicide));
REFL_AUTO(type(FLHookConfig::UserCommands), field(userCmdSetDieMsg), field(userCmdSetDieMsgSize), field(userCmdSetChatFont), field(userCmdIgnore),
    field(userCmdHelp), field(userCmdMaxIgnoreList), field(defaultLocalChat));
REFL_AUTO(type(FLHookConfig::Bans), field(banAccountOnMatch), field(banWildcardsAndIPs));
REFL_AUTO(type(FLHookConfig::Callsign), field(allowedFormations), field(disableRandomisedFormations), field(disableUsingAffiliationForCallsign));
REFL_AUTO(type(FLHookConfig), field(general), field(plugins), field(socket), field(messages), field(userCommands), field(bans), field(callsign));
#endif