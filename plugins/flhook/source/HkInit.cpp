#include "Global.hpp"
#include "DecompApi.hpp"

#if FLHOOK_PORT_FULL
CDPClientProxy** clientProxyArray;
CDPServer* cdpSrv;
IClientImpl* FakeClient;
IClientImpl* HookClient;
char* OldClient;
_CRCAntiCheat CRCAntiCheat;
char* g_FLServerDataPtr;
_GetShipInspect GetShipInspect;
#endif
std::array<CLIENT_INFO, MaxClientId + 1> ClientInfo;

/**************************************************************************************************************
clear the clientinfo
**************************************************************************************************************/

void ClearClientInfo(ClientId client)
{
	auto* info = &ClientInfo[client];

	info->dieMsg = DIEMSG_ALL;
	info->ship = 0;
	info->shipOld = 0;
	info->tmSpawnTime = 0;
	info->lstMoneyFix.clear();
	info->iTradePartner = 0;
	info->iBaseEnterTime = 0;
	info->iCharMenuEnterTime = 0;
	info->bCruiseActivated = false;
	info->tmKickTime = 0;
	info->iLastExitedBaseId = 0;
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
	info->iGroupId = 0;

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
#if FLHOOK_PORT_FULL
	// init critial sections
	InitializeCriticalSection(&csIPResolve);
	DWORD dwId;
	DWORD dwParam[34]; // else release version crashes, dont ask me why...
	hThreadResolver = CreateThread(0, 0, (LPTHREAD_START_ROUTINE)ThreadResolver, &dwParam, 0, &dwId);

	GetShipInspect = (_GetShipInspect)SRV_ADDR(ADDR_SRV_GETINSPECT);

	// crc anti-cheat
	CRCAntiCheat = (_CRCAntiCheat)((char*)hModServer + ADDR_CRCANTICHEAT);

	// get CDPServer
	pAddress = DALIB_ADDR(ADDR_CDPSERVER);
	ReadProcMem(pAddress, &cdpSrv, 4);

	// read g_FLServerDataPtr(used for serverload calc)
	pAddress = FLSERVER_ADDR(ADDR_DATAPTR);
	ReadProcMem(pAddress, &g_FLServerDataPtr, 4);

	// some setting relate hooks
	HookRehashed();

	// get client proxy array, used to retrieve player pings/ips
	pAddress = (char*)hModRemoteClient + ADDR_CPLIST;
	char* szTemp;
	ReadProcMem(pAddress, &szTemp, 4);
	szTemp += 0x10;
	memcpy(&clientProxyArray, &szTemp, 4);
#endif

	// init variables
	char szDataPath[MAX_PATH];
	GetUserDataPath(szDataPath);
	CoreGlobals::i()->accPath = std::string(szDataPath) + "\\Accts\\MultiPlayer\\";

	// Load DLLs for strings
	Hk::Message::LoadStringDLLs();

	// clear ClientInfo
	for (uint i = 0; i < ClientInfo.size(); i++)
	{
		ClientInfo[i].iConnects = 0; // only set to 0 on start
		ClearClientInfo(i);
	}

	return true;
}

#if FLHOOK_PORT_FULL
void PatchClientImpl()
{
	// install IClientImpl callback
	FakeClient = new IClientImpl;
	HookClient = &Client;

	memcpy(&OldClient, &Client, 4);
	WriteProcMem(&Client, FakeClient, 4);
}
#endif

/**************************************************************************************************************
uninstall the callback hooks
**************************************************************************************************************/

void UnloadHookExports()
{
#if FLHOOK_PORT_FULL
	char* pAddress;

	// reset npc spawn setting
	Hk::Admin::ChangeNPCSpawn(false);

#endif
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

#if FLHOOK_PORT_FULL
	char* pAddress;

	// charfile encyption(doesn't get disabled when unloading FLHook)
	if (FLHookConfig::i()->general.disableCharfileEncryption)
	{
		char szBuf[] = { '\x14', '\xB3' };
		pAddress = SRV_ADDR(ADDR_DISCFENCR);
		WriteProcMem(pAddress, szBuf, 2);
		pAddress = SRV_ADDR(ADDR_DISCFENCR2);
		WriteProcMem(pAddress, szBuf, 2);
	}
	else
	{
		char szBuf[] = { '\xE4', '\xB4' };
		pAddress = SRV_ADDR(ADDR_DISCFENCR);
		WriteProcMem(pAddress, szBuf, 2);
		pAddress = SRV_ADDR(ADDR_DISCFENCR2);
		WriteProcMem(pAddress, szBuf, 2);
	}

	// maximum group size
	if (FLHookConfig::i()->general.maxGroupSize > 0)
	{
		char cNewGroupSize = FLHookConfig::i()->general.maxGroupSize & 0xFF;
		pAddress = SRV_ADDR(ADDR_SRV_MAXGROUPSIZE);
		WriteProcMem(pAddress, &cNewGroupSize, 1);
		pAddress = SRV_ADDR(ADDR_SRV_MAXGROUPSIZE2);
		WriteProcMem(pAddress, &cNewGroupSize, 1);
	}
	else
	{ // default
		char cNewGroupSize = 8;
		pAddress = SRV_ADDR(ADDR_SRV_MAXGROUPSIZE);
		WriteProcMem(pAddress, &cNewGroupSize, 1);
		pAddress = SRV_ADDR(ADDR_SRV_MAXGROUPSIZE2);
		WriteProcMem(pAddress, &cNewGroupSize, 1);
	}
#endif
}
