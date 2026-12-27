#include <Global.hpp>
#include "DecompApi.hpp"

bool g_bMsg;
bool g_bMsgU;
bool g_bMsgS;

namespace Hk::Message
{
	cpp::result<void, Error> Msg(const std::variant<GameClientID, std::wstring>& player, const std::wstring& message)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UnknownClientId)
			return cpp::fail(Error::PlayerNotLoggedIn);

		const std::wstring wscXML = L"<TRA data=\"0x19BD3A00\" mask=\"-1\"/><TEXT>" + XMLText(message) + L"</TEXT>";
		uint iRet;
		char szBuf[1024];
		if (const auto err = FMsgEncodeXML(wscXML, szBuf, sizeof(szBuf), iRet); err.has_error())
			return cpp::fail(err.error());

		// Decomp port: through the server's SubmitChat, whose hooks include FLHook's own.
		DecompApi::SubmitChat(0, (uint)client, szBuf, iRet, -1);
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> MsgS(const std::variant<std::wstring, StarSystemID>& system, const std::wstring& message)
	{
		StarSystemID systemId = NO_SYSTEM_ID;
		if (!system.index())
		{
			std::wstring systemName = std::get<std::wstring>(system);
			pub::GetSystemID(systemId, wstos(systemName).c_str());
		}
		else
		{
			systemId = std::get<StarSystemID>(system);
		}

		// prepare xml
		const std::wstring xml = L"<TRA data=\"0xE6C68400\" mask=\"-1\"/><TEXT>" + XMLText(message) + L"</TEXT>";
		uint ret;
		char buffer[1024];
		if (const auto err = FMsgEncodeXML(xml, buffer, sizeof(buffer), ret); err.has_error())
			return cpp::fail(err.error());

		// for all players in system...

		for (auto player : Hk::Client::getAllPlayersInSystem(systemId))
		{
			DecompApi::SubmitChat(0, (uint)player, buffer, ret, -1);
		}

		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> MsgU(const std::wstring& message)
	{
		const std::wstring xml = L"<TRA font=\"1\" color=\"#FFFFFF\"/><TEXT>" + XMLText(message) + L"</TEXT>";
		uint iRet;
		char szBuf[1024];
		if (const auto err = FMsgEncodeXML(xml, szBuf, sizeof(szBuf), iRet); err.has_error())
			return cpp::fail(err.error());

		DecompApi::SubmitChat(0, 0x00010000, szBuf, iRet, -1);
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> FMsgEncodeXML(const std::wstring& xmlString, char* buffer, uint size, uint& ret)
	{
		std::wstring wscMsg = L"<?xml version=\"1.0\" encoding=\"UTF-16\"?><RDL><PUSH/>";
		wscMsg += xmlString;
		wscMsg += L"<PARA/><POP/></RDL>\x000A\x000A";
		// Decomp port: the server's encoder; it also fails when the result does not fit.
		ret = DecompApi::RdlFromXml(wscMsg, buffer, size);
		if (ret == 0)
			return cpp::fail(Error::WrongXmlSyntax);
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	void FMsgSendChat(ClientId client, char* buffer, uint size)
	{
		// Decomp port: sent as it is, without the server's chat hooks.
		DecompApi::Server().SendChat((uint)client, 0x00010000, buffer, size);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> FMsg(ClientId client, const std::wstring& xmlString)
	{
		char szBuf[0xFFFF];
		uint iRet;
		if (const auto err = FMsgEncodeXML(xmlString, szBuf, sizeof(szBuf), iRet); err.has_error())
			return cpp::fail(err.error());

		FMsgSendChat(client, szBuf, iRet);
		return {};
	}

	cpp::result<void, Error> FMsg(const std::variant<GameClientID, std::wstring>& player, const std::wstring& xmlString)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UnknownClientId)
			return cpp::fail(Error::PlayerNotLoggedIn);

		return FMsg(client, xmlString);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> FMsgS(const std::variant<std::wstring, StarSystemID>& system, const std::wstring& xmlString)
	{
		StarSystemID systemId = NO_SYSTEM_ID;
		if (!system.index())
		{
			std::wstring systemName = std::get<std::wstring>(system);
			pub::GetSystemID(systemId, wstos(systemName).c_str());
		}
		else
		{
			systemId = std::get<StarSystemID>(system);
		}
		// encode xml std::string
		char szBuf[0xFFFF];
		uint iRet;
		if (const auto err = FMsgEncodeXML(xmlString, szBuf, sizeof(szBuf), iRet); err.has_error())
			return cpp::fail(err.error());

		// for all players in system...
		for (auto player : Hk::Client::getAllPlayersInSystem(systemId))
		{
			FMsgSendChat(player, szBuf, iRet);
		}

		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> FMsgU(const std::wstring& xmlString)
	{
		// encode xml std::string
		char szBuf[0xFFFF];
		uint iRet;
		const auto err = FMsgEncodeXML(xmlString, szBuf, sizeof(szBuf), iRet);
		if (err.has_error())
			return cpp::fail(err.error());

		// for all players
		PlayerData* playerDb = nullptr;
		while ((playerDb = Players.TraverseActive(playerDb)))
		{
			ClientId client = playerDb->ClientID;
			FMsgSendChat(client, szBuf, iRet);
		}

		return {};
	}

	bool IsIgnored(ClientId receiver, const std::wstring& sender, bool privateChat)
	{
		if (!FLHookConfig::i()->userCommands.userCmdIgnore)
			return false;

		const std::wstring name = ToLower(sender);
		return std::ranges::any_of(ClientInfo[receiver].lstIgnore, [&](const IGNORE_INFO& ignore) {
			const auto hasFlag = [&ignore](wchar_t flag) { return ignore.wscFlags.find(flag) != std::wstring::npos; };
			if (hasFlag(L'p') && !privateChat)
				return false;
			const std::wstring ignored = ToLower(ignore.character);
			return hasFlag(L'i') ? name.find(ignored) != std::wstring::npos : name == ignored;
		});
	}

	/** Format a chat std::string in accordance with the receiver's preferences and
	send it. Will check that the receiver accepts messages from sender and
	refuses to send if necessary. */
	cpp::result<void, Error> FormatSendChat(GameClientID toClientId, const std::wstring& sender, const std::wstring& text, const std::wstring& textColor)
	{
		if (IsIgnored(toClientId, sender, false))
			return {};

		uchar cFormat;
		// adjust chatsize
		switch (ClientInfo[toClientId].chatSize)
		{
			case CS_SMALL:
				cFormat = 0x90;
				break;
			case CS_BIG:
				cFormat = 0x10;
				break;
			default:
				cFormat = 0x00;
				break;
		}

		// adjust chatstyle
		switch (ClientInfo[toClientId].chatStyle)
		{
			case CST_BOLD:
				cFormat += 0x01;
				break;
			case CST_ITALIC:
				cFormat += 0x02;
				break;
			case CST_UNDERLINE:
				cFormat += 0x04;
				break;
			default:
				cFormat += 0x00;
				break;
		}

		wchar_t wszFormatBuf[8];
		swprintf(wszFormatBuf, _countof(wszFormatBuf), L"%02X", (long)cFormat);
		const std::wstring wscTRADataFormat = wszFormatBuf;
		const std::wstring wscTRADataSenderColor = L"FFFFFF"; // white

		const std::wstring wscXML = L"<TRA data=\"0x" + wscTRADataSenderColor + wscTRADataFormat + L"\" mask=\"-1\"/><TEXT>" + XMLText(sender) +
		    L": </TEXT>" + L"<TRA data=\"0x" + textColor + wscTRADataFormat + L"\" mask=\"-1\"/><TEXT>" + XMLText(text) + L"</TEXT>";

		if (const auto err = FMsg(toClientId, wscXML); err.has_error())
			return cpp::fail(err.error());

		return {};
	}

	/** Send a player to player message */
	cpp::result<void, Error> SendPrivateChat(GameClientID fromClientId, GameClientID toClientId, const std::wstring& text)
	{
		const auto wscSender = Client::GetCharacterNameByID(fromClientId);
		if (wscSender.has_error())
		{
			Console::ConErr(std::format("Unable to send private chat message from client {}", fromClientId));
			return {};
		}

		// Send the message to both the sender and receiver.
		// Decomp port: one entry with the flag p stopped the private messages of everybody.
		if (!IsIgnored(toClientId, wscSender.value(), true))
		{
			const auto err = FormatSendChat(toClientId, wscSender.value(), text, L"19BD3A");
			if (err.has_error())
				return cpp::fail(err.error());
		}

		const auto err = FormatSendChat(fromClientId, wscSender.value(), text, L"19BD3A");
		if (err.has_error())
			return cpp::fail(err.error());

		return {};
	}

	/** Send a player to system message */
	void SendSystemChat(GameClientID fromClientId, const std::wstring& text)
	{
		const std::wstring wscSender = (const wchar_t*)Players.GetActiveCharacterName(fromClientId);

		// Get the player's current system.
		StarSystemID systemId;
		pub::Player::GetSystem(fromClientId, systemId);

		// For all players in system...
		for (auto player : Hk::Client::getAllPlayersInSystem(systemId))
		{
			// Send the message a player in this system.
			FormatSendChat(player, wscSender, text, L"E6C684");
		}
	}

	/** Send a player to local system message */
	void SendLocalSystemChat(GameClientID fromClientId, const std::wstring& text)
	{
		// Don't even try to send an empty message
		if (text.empty())
		{
			return;
		}

		const auto wscSender = Client::GetCharacterNameByID(fromClientId);
		if (wscSender.has_error())
		{
			Console::ConErr(std::format("Unable to send local system chat message from client {}", fromClientId));
			return;
		}

		// Get the player's current system and location in the system.
		StarSystemID systemId;
		pub::Player::GetSystem(fromClientId, systemId);

		WorldObjectID iFromShip;
		pub::Player::GetShip(fromClientId, iFromShip);

		Vector vFromShipLoc;
		Matrix mFromShipDir;
		pub::SpaceObj::GetLocation(iFromShip, vFromShipLoc, mFromShipDir);

		// For all players in system...
		for (auto player : Hk::Client::getAllPlayersInSystem(systemId))
		{
			WorldObjectID ship;
			pub::Player::GetShip(player, ship);

			Vector vShipLoc;
			Matrix mShipDir;
			pub::SpaceObj::GetLocation(ship, vShipLoc, mShipDir);

			// Cheat in the distance calculation. Ignore the y-axis
			// Is player within scanner range (15K) of the sending char.
			if (static_cast<float>(sqrt(pow(vShipLoc.x - vFromShipLoc.x, 2) + pow(vShipLoc.z - vFromShipLoc.z, 2))) > 14999.0f)
				continue;

			// Send the message a player in this system.
			FormatSendChat(player, wscSender.value(), text, L"FF8F40");
		}
	}

	/** Send a player to group message */
	void SendGroupChat(GameClientID fromClientId, const std::wstring& text)
	{
		auto wscSender = (const wchar_t*)Players.GetActiveCharacterName(fromClientId);
		// Format and send the message a player in this group.
		auto lstMembers = Hk::Player::GetGroupMembers(wscSender);
		if (lstMembers.has_error())
		{
			return;
		}

		for (const auto& gm : lstMembers.value())
		{
			FormatSendChat(gm.client, wscSender, text, L"FF7BFF");
		}
	}

	std::vector<HINSTANCE> vDLLs;

	void UnloadStringDLLs()
	{
		for (uint i = 0; i < vDLLs.size(); i++)
			FreeLibrary(vDLLs[i]);
		vDLLs.clear();
	}

	void LoadStringDLLs()
	{
		UnloadStringDLLs();

		HINSTANCE hDLL = LoadLibraryEx("resources.dll", nullptr,
		    LOAD_LIBRARY_AS_DATAFILE); // typically resources.dll
		if (hDLL)
			vDLLs.push_back(hDLL);

		INI_Reader ini;
		if (ini.Open("freelancer.ini", false))
		{
			while (ini.ReadHeader())
			{
				if (ini.IsHeader("Resources"))
				{
					while (ini.ReadValue())
					{
						if (ini.IsValue("DLL"))
						{
							hDLL = LoadLibraryEx(ini.GetValueString(0), nullptr, LOAD_LIBRARY_AS_DATAFILE);
							if (hDLL)
								vDLLs.push_back(hDLL);
						}
					}
				}
			}
			ini.Close();
		}
	}

	std::wstring GetWStringFromIdS(uint iIdS)
	{
		// Decomp port: an id of a DLL that is not loaded gives no text.
		if (wchar_t wszBuf[1024]; (iIdS >> 16) < vDLLs.size() && LoadStringW(vDLLs[iIdS >> 16], iIdS & 0xFFFF, wszBuf, 1024))
			return wszBuf;
		return L"";
	}

	std::wstring FormatMsg(MessageColor color, MessageFormat format, const std::wstring& msg)
	{
		const uint bgrColor = Math::RgbToBgr(static_cast<uint>(color));
		const std::wstring tra = Math::UintToHexString(bgrColor, 6, true) + Math::UintToHexString(static_cast<uint>(format), 2);

		return L"<TRA data=\"" + tra + L"\" mask=\"-1\"/><TEXT>" + XMLText(msg) + L"</TEXT>";
	}
} // namespace Hk::Message