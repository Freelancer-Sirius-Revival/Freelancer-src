#pragma once

#include <format>
#include <string>

#include "Common/IDTypes.h"

using uint = unsigned int;
using uchar = unsigned char;
using ushort = unsigned short;
using ulong = unsigned long;
using int64 = long long;
using uint64 = unsigned long long;
using mstime = uint64;

// Common types that can be used to explain what is being used

using ClientId = const GameClientID;
using SystemId = const StarSystemID;
using ShipId = const WorldObjectID;
using EquipId = const uint;
using BaseId = const UniverseBaseID;
using RepId = const ushort;
using GoodId = const TradeGoodID;
using ArchId = const GameArchetypeID;

// Decomp port: no such player. A helper that looks for a player returns it.
constexpr GameClientID UnknownClientId = (GameClientID)0xFFFFFFFF;

// Decomp port: the text of a client id is its number.
template<typename CharT>
struct std::formatter<GameClientID, CharT> : std::formatter<uint, CharT>
{
	template<typename Context>
	auto format(GameClientID client, Context& context) const
	{
		return std::formatter<uint, CharT>::format((uint)client, context);
	}
};

using st6_malloc_t = void* (*)(size_t);
using st6_free_t = void (*)(void*);

using _GetFLName = int(__cdecl*)(char* szBuf, const wchar_t* wszStr);

using BLOWFISH_CTX = struct
{
	unsigned long P[16 + 2];
	unsigned long S[4][256];
};

using BYTE = unsigned char;

using UserCmdProc = void(*)(ClientId& client);
using UserCmdProcWithParam = void(*)(ClientId& client, const std::wstring& param);
