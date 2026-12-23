#pragma once

// The game types FLHook's code sees. FLHook was written against an SDK of the original game's
// DLLs; the port compiles against the decomp's own headers instead. This header includes those
// headers and gives FLHook's names to the decomp's types where only the name differs.

#include "Decomp/Plugin.h"
#include "Decomp/PluginServer.h"

#include "Math/Math3D.h"
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/DamageList.h"
#include "Common/EquipDesc.h"
#include "Common/EquipmentArchetype.h"
#include "Common/GoodList.h"
#include "Common/INIReader.h"
#include "Common/Universe.h"
#include "Server/IServerImpl.h"
#include "Server/IServerTypes.h"
#include "Server/PlayerData.h"
#include "Server/PlayerDB.h"
#include "Server/Pub.h"

#include <list>

// The decomp's account database; FLHook and its plugins name it Players.
inline PlayerDB& Players = g_Players;

// Types FLHook's helper declarations name. The helpers that use them are not part of the port yet.
struct CEqObj;
struct CShip;

// The original's containers. The decomp uses the standard library's.
namespace st6
{
	template<typename T>
	using list = std::list<T>;
}

// The original's names for the equipment archetype, the chat id and the start-up information.
namespace Archetype
{
	using Equipment = CEquipmentArchetype;
}

using CHAT_ID = ChatID;
using SStartupInfo = StartupInfo;
using INI_Reader = INIReader;
using CHARACTER_ID = CharacterID;

// The original's names for the records of a client's calls.
using SLoginInfo = LoginInfo;
using EFLConnection = FLConnection;
using SCreateCharacterInfo = CreateCharacterInfo;
using SGFGoodSellInfo = GFGoodSellInfo;
using SSPObjUpdateInfo = SPObjUpdateInfo;
using SSPMunitionCollisionInfo = SPMunitionCollisionInfo;
using XSetTarget = SetTargetInfo;
using XActivateEquip = ActivateEquipInfo;
using XActivateCruise = ActivateCruiseInfo;
using XActivateThrusters = ActivateThrustersInfo;
using XGoTradelane = GoTradelaneInfo;
using XTractorObjects = TractorObjectsInfo;
using XJettisonCargo = JettisonCargoInfo;
using BestPathInfo = BestPathRequest;

// The original's names for the answer of a dock.
using DOCK_HOST_RESPONSE = DockHostResponse;
constexpr DOCK_HOST_RESPONSE PROCEED_DOCK = DOCK_HOST_RESPONSE_PROCEED;

// The SDK's export marker, which FLHook's classes use.
#define EXPORT __declspec(dllexport)

// FLHook converts the original's unsigned short strings to wchar_t; the decomp's are wchar_t already.
inline const wchar_t* ToWChar(const wchar_t* val)
{
	return val;
}

inline const wchar_t* ToWCharSafe(const wchar_t* val)
{
	return val ? val : L"unknown";
}
