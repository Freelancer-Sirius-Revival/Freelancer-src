#include "Global.hpp"
#include "DecompApi.hpp"

ClientArray<CLIENT_INFO> ClientInfo;

/**************************************************************************************************************
clear the clientinfo
**************************************************************************************************************/

void ClearClientInfo(ClientId client)
{
	auto* info = &ClientInfo[client];

	info->dieMsg = DIEMSG_ALL;
	info->ship = NO_OBJECT_ID;
	info->shipOld = NO_OBJECT_ID;
	info->tmSpawnTime = 0;
	info->lstMoneyFix.clear();
	info->iTradePartner = NO_CLIENT_ID;
	info->iBaseEnterTime = 0;
	info->iCharMenuEnterTime = 0;
	info->bCruiseActivated = false;
	info->tmKickTime = 0;
	info->iLastExitedBaseId = NO_BASE_ID;
	info->bDisconnected = false;
	info->bCharSelected = false;
	info->tmF1Time = 0;
	info->tmF1TimeDisconnect = 0;

	DamageList dmg;
	info->dmgLast = dmg;
	info->dieMsgSize = CS_DEFAULT;
	info->chatSize = CS_DEFAULT;
	info->chatStyle = CST_DEFAULT;

	info->lstIgnore.clear();
	info->wscHostname = L"";
	info->bEngineKilled = false;
	info->bThrusterActivated = false;
	info->bTradelane = false;
	info->iGroupId = NO_PLAYER_GROUP_ID;

	info->bSpawnProtected = false;

	// Reset the dmg list if this client was the inflictor
	for (auto& i : ClientInfo)
	{
		if (i.dmgLast.InflictorOwner == client)
			i.dmgLast = dmg;
	}

	Hk::Ini::CharacterClearClientInfo(client);

	CallPluginsAfter(HookedCall::FLHook__ClearClientInfo, client);
}

/**************************************************************************************************************
load settings from flhookhuser.ini
**************************************************************************************************************/

void LoadUserSettings(ClientId client)
{
	auto* info = &ClientInfo[client];

	CAccount const* acc = Players.FindAccountFromClientID(client);
	std::wstring dir = Hk::Client::GetAccountDirName(acc);
	std::string scUserFile = CoreGlobals::c()->accPath + wstos(dir) + "\\flhookuser.ini";

	// read diemsg settings
	info->dieMsg = (DIEMSGTYPE)IniGetI(scUserFile, "settings", "DieMsg", DIEMSG_ALL);
	info->dieMsgSize = (CHATSIZE)IniGetI(scUserFile, "settings", "DieMsgSize", CS_DEFAULT);

	// read chatstyle settings
	info->chatSize = (CHATSIZE)IniGetI(scUserFile, "settings", "ChatSize", CS_DEFAULT);
	info->chatStyle = (CHATSTYLE)IniGetI(scUserFile, "settings", "ChatStyle", CST_DEFAULT);

	// read ignorelist
	info->lstIgnore.clear();
	for (int i = 1;; i++)
	{
		std::wstring wscIgnore = IniGetWS(scUserFile, "IgnoreList", std::to_string(i), L"");
		if (!wscIgnore.length())
			break;

		IGNORE_INFO ii;
		ii.character = GetParam(wscIgnore, ' ', 0);
		ii.wscFlags = GetParam(wscIgnore, ' ', 1);
		info->lstIgnore.push_back(ii);
	}
}

/**************************************************************************************************************
load settings from flhookhuser.ini (specific to character)
**************************************************************************************************************/

void LoadUserCharSettings(ClientId client)
{
	CallPluginsAfter(HookedCall::FLHook__LoadCharacterSettings, client);
}

/**************************************************************************************************************
install the callback hooks
**************************************************************************************************************/

bool InitHookExports()
{
	StartResolver();


	// init variables
	char szDataPath[MAX_PATH];
	GetUserDataPath(szDataPath);
	CoreGlobals::i()->accPath = std::string(szDataPath) + "\\Accts\\MultiPlayer\\";

	// Load DLLs for strings
	Hk::Message::LoadStringDLLs();

	// clear ClientInfo
	for (uint i = 0; i < ClientInfo.size(); i++)
	{
		const auto client = (GameClientID)i;
		ClientInfo[client].iConnects = 0; // only set to 0 on start
		ClearClientInfo(client);
	}

	return true;
}


/**************************************************************************************************************
uninstall the callback hooks
**************************************************************************************************************/

void UnloadHookExports()
{
	// reset npc spawn setting
	Hk::Admin::ChangeNPCSpawn(false);

	StopResolver();

	// plugins
	PluginManager::i()->unloadAll();
}

/**************************************************************************************************************
settings were rehashed
sometimes adjustments need to be made after a rehash
**************************************************************************************************************/

void HookRehashed()
{
	// Decomp port: the two settings the server has keys for take FLHook's values while FLHook runs,
	// the encryption only when FLHook.json has the key.
	if (const auto& disableEncryption = FLHookConfig::i()->general.disableCharfileEncryption)
		DecompApi::g_Host->SetSetting("Saves", "encrypt_saves", *disableEncryption ? "false" : "true");
	const uint maxGroupSize = FLHookConfig::i()->general.maxGroupSize > 0 ? FLHookConfig::i()->general.maxGroupSize & 0xFF : 8;
	DecompApi::g_Host->SetSetting("Group", "max_members", std::to_string(maxGroupSize).c_str());

}
