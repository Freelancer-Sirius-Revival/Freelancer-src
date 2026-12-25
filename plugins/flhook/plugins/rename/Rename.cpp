/**
 * @date Feb 2010
 * @author Cannon, ported by Raikkonen
 * @defgroup Rename Rename
 * @brief
 * The plugin allows players to rename their characters, move them between accounts and
 * create password-protected player tags.
 *
 * @paragraph cmds Player Commands
 * maketag <tag> <master password> <description> - registers a tag and creates master password used to manage password used for renames using the tag
 * droptag <tag> <master password> - deregisters the player tag
 * tagpass <tag> <master password> <rename password> - sets the password used to apply the tag
 * rename <name> [password] - renames the character to the specified name, requires password if includes a protected tag
 * movecode <code> - registers a move code for this character
 * movechar <name> <code> - moves the selected character onto the account of currently logged-in character.
 *
 * @paragraph adminCmds Admin Commands
 * setaccmovecode <charname> <code> - sets the move code of all characters of the account
 * showtags - lists the tags with their passwords
 * addtag <tag> <password> <description> - registers a tag
 * droptag <tag> - deregisters a tag
 *
 * @paragraph configuration Configuration
 * @code
 * {
 *     "asciiCharNameOnly": false,
 *     "enableMoveChar": true,
 *     "enableRename": true,
 *     "enableTagProtection": false,
 *     "makeTagCost": 2500000,
 *     "moveCost": 0,
 *     "renameCost": 0,
 *     "renameTimeLimit": 0
 * }
 * @endcode
 *
 * @paragraph ipc IPC Interfaces Exposed
 * This plugin does not expose any functionality.
 */

#include "Rename.h"
#include "Features/Mail.hpp"

namespace Plugins::Rename
{
	const auto global = std::make_unique<Global>();

	// Whether asciiCharNameOnly refuses the name.
	bool HasOtherLetters(const std::wstring& name)
	{
		return std::ranges::any_of(name, [](const wchar_t ch) { return (ch & 0xFF80) != 0; });
	}

	void LoadSettings()
	{
		global->tagList = Serializer::JsonToObject<TagList>();
		global->config = std::make_unique<Config>(Serializer::JsonToObject<Config>());
	}

	void SaveSettings()
	{
		Serializer::SaveToJson(global->tagList);
	}

	// Bug fix: the refusals did not set the return code, so the server created the character all the same.
	void CreateNewCharacter(SCreateCharacterInfo const& si, ClientId& client)
	{
		const std::wstring charName(si.Name, wcsnlen(si.Name, std::size(si.Name)));
		const auto refuse = [&client] {
			g_Server.CharacterInfoReq(client, true);
			global->returnCode = ReturnCode::SkipFunctionCall;
		};

		if (global->config->enableTagProtection)
		{
			// If this ship name starts with a restricted tag then the ship may only be created using rename and the faction password
			if (const auto& tag = global->tagList.FindTagOfName(charName); tag != global->tagList.tags.end() && !tag->renamePassword.empty())
			{
				refuse();
				return;
			}

			// If this ship name is too short, reject the request
			if (charName.size() < MinCharacterNameLength + 1)
			{
				refuse();
				return;
			}
		}

		if (global->config->asciiCharNameOnly && HasOtherLetters(charName))
			refuse();
	}

	void DeleteCharacter(CHARACTER_ID const& charId, ClientId& client)
	{
		const CAccount* acc = Hk::Client::GetAccountByClientID(client);
		if (!acc)
			return;

		const std::string renameIniDir = CoreGlobals::c()->accPath + wstos(Hk::Client::GetAccountDirName(acc)) + "\\rename.ini";
		if (!std::filesystem::exists(renameIniDir))
			return;

		for (const auto& character : acc->Characters)
		{
			const auto file = Hk::Client::GetCharFileName(std::wstring(character.c_str()));
			if (file.has_value() && _stricmp((wstos(file.value()) + ".fl").c_str(), charId.Buffer) == 0)
				IniDelete(renameIniDir, "General", wstos(character.c_str()));
		}
	}

	// Update the tag list when a character is selected update the tag list to
	// indicate that this tag is in use. If a tag is not used after 60 days, remove
	// it.
	void CharacterSelect_AFTER([[maybe_unused]] const std::string& charFilename, ClientId& client)
	{
		if (!global->config->enableTagProtection)
			return;

		const auto charName = Hk::Client::GetCharacterNameByID(client);
		if (charName.has_error())
			return;
		if (const auto& tag = global->tagList.FindTagOfName(charName.value()); tag != global->tagList.tags.end() && !tag->renamePassword.empty())
		{
			tag->lastAccess = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		}
	}

	void UserCmd_MakeTag(ClientId& client, const std::wstring& param)
	{
		if (!global->config->enableTagProtection)
		{
			PrintUserCmdText(client, L"Command disabled");
			return;
		}

		const std::wstring usage = L"Usage: /maketag <tag> <master password> <description>";
		// Indicate an error if the command does not appear to be formatted
		// correctly and stop processing but tell FLHook that we processed the command.
		if (param.empty())
		{
			PrintUserCmdText(client, L"ERR Invalid parameters");
			PrintUserCmdText(client, usage);
			return;
		}

		if (auto base = Hk::Player::GetCurrentBase(client); base.has_error())
		{
			PrintUserCmdText(client, L"ERR Not in base");
			return;
		}

		std::wstring tag = GetParam(param, ' ', 0);
		std::wstring pass = GetParam(param, ' ', 1);
		std::wstring description = GetParamToEnd(param, ' ', 2);

		if (tag.size() < MinCharacterNameLength)
		{
			PrintUserCmdText(client, L"ERR Tag too short");
			PrintUserCmdText(client, usage);
			return;
		}

		if (pass.empty())
		{
			PrintUserCmdText(client, L"ERR Password not set");
			PrintUserCmdText(client, usage);
			return;
		}

		if (description.empty())
		{
			PrintUserCmdText(client, L"ERR Description not set");
			PrintUserCmdText(client, usage);
			return;
		}

		// If this tag is in use then reject the request.
		for (const auto& i : global->tagList.tags)
		{
			if (tag.find(i.tag) == 0 || i.tag.find(tag) == 0)
			{
				PrintUserCmdText(client, L"ERR Tag already exists or conflicts with existing tag");
				return;
			}
		}

		// Save character and exit if kicked on save.
		const auto charName = Hk::Client::GetCharacterNameByID(client);
		const auto saved = Hk::Player::SaveChar(charName.value());
		if (Hk::Client::GetClientIdFromCharName(charName.value()).has_error())
			return;
		if (saved.has_error())
		{
			PrintUserCmdText(client, L"ERR " + Hk::Err::ErrGetText(saved.error()));
			return;
		}

		const uint cost = global->config->makeTagCost;
		const auto cash = Hk::Player::GetCash(client);
		if (cost > 0 && (cash.has_error() || cash.value() < cost))
		{
			PrintUserCmdText(client, L"ERR Insufficient credits");
			return;
		}

		if (cost > 0)
		{
			if (const auto charged = Hk::Player::RemoveCash(client, cost); charged.has_error())
			{
				PrintUserCmdText(client, L"ERR " + Hk::Err::ErrGetText(charged.error()));
				return;
			}
		}

		TagData data;

		data.masterPassword = pass;
		data.renamePassword = L"";
		data.lastAccess = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		data.description = description;
		data.tag = tag;
		global->tagList.tags.emplace_back(data);

		PrintUserCmdText(client, std::format(L"Created faction tag {} with master password {}", tag, pass));
		AddLog(LogType::Normal,
		    LogLevel::Info,
		    wstos(std::format(L"Tag {} created by {} ({})", tag.c_str(), charName.value().c_str(), Hk::Client::GetAccountIdByClientID(client).c_str())));
		SaveSettings();
		Hk::Player::SaveChar(charName.value());
	}

	void UserCmd_DropTag(ClientId& client, const std::wstring& param)
	{
		if (!global->config->enableTagProtection)
		{
			PrintUserCmdText(client, L"Command disabled");
			return;
		}

		// Indicate an error if the command does not appear to be formatted
		// correctly and stop processing but tell FLHook that we processed the
		// command.
		if (param.empty())
		{
			PrintUserCmdText(client, L"ERR Invalid parameters");
			PrintUserCmdText(client, L"Usage: /droptag <tag> <master password>");
			return;
		}

		std::wstring charname = (const wchar_t*)Players.GetActiveCharacterName(client);
		std::wstring tag = GetParam(param, ' ', 0);
		std::wstring pass = GetParam(param, ' ', 1);

		// If this tag is in use then reject the request.
		if (const auto& data = global->tagList.FindTag(tag); data != global->tagList.tags.end() && pass == data->masterPassword)
		{
			const auto [first, last] = std::ranges::remove_if(global->tagList.tags, [&tag](const TagData& tg) { return tg.tag == tag; });
			global->tagList.tags.erase(first, last);
			SaveSettings();
			PrintUserCmdText(client, L"OK Tag dropped");
			AddLog(LogType::Normal,
			    LogLevel::Info,
			    wstos(std::format(L"Tag {} dropped by {} ({})", tag.c_str(), charname.c_str(), Hk::Client::GetAccountIdByClientID(client).c_str())));
			return;
		}

		PrintUserCmdText(client, L"ERR tag or master password are invalid");
	}

	// Make tag password
	void UserCmd_SetTagPass(ClientId& client, const std::wstring& param)
	{
		if (global->config->enableTagProtection)
		{
			// Indicate an error if the command does not appear to be formatted
			// correctly and stop processing but tell FLHook that we processed the command.
			if (param.empty())
			{
				PrintUserCmdText(client, L"ERR Invalid parameters");
				PrintUserCmdText(client, L"Usage: /tagpass <tag> <master password> <rename password>");
				return;
			}

			const std::wstring tag = GetParam(param, ' ', 0);
			const std::wstring masterPassword = GetParam(param, ' ', 1);
			const std::wstring renamePassword = GetParam(param, ' ', 2);

			// If this tag is in use then reject the request.
			if (const auto& data = global->tagList.FindTag(tag); data != global->tagList.tags.end() && masterPassword == data->masterPassword)
			{
				data->renamePassword = renamePassword;
				SaveSettings();
				PrintUserCmdText(client, std::format(L"OK Created rename password {} for tag {}", renamePassword, tag));
				return;
			}
			PrintUserCmdText(client, L"ERR tag or master password are invalid");
		}
		else
		{
			PrintUserCmdText(client, L"Command disabled");
		}
	}

	std::string RenameIni(const CAccount* acc)
	{
		return CoreGlobals::c()->accPath + wstos(Hk::Client::GetAccountDirName(acc)) + "\\rename.ini";
	}

	// Decomp port: whether a character who is not in the game can pay. Between the command and the kick the player
	// can still spend his credits.
	void CheckCash(const std::wstring& charName, uint cost)
	{
		if (!cost)
			return;
		const auto cash = Hk::Player::GetCash(charName);
		if (cash.has_error())
			throw std::runtime_error(wstos(Hk::Err::ErrGetText(cash.error())));
		if (cash.value() < cost)
			throw std::runtime_error("insufficient credits");
	}

	void TakeCash(const std::wstring& charName, uint cost)
	{
		if (!cost)
			return;
		if (const auto charged = Hk::Player::RemoveCash(charName, cost); charged.has_error())
			AddLog(LogType::Normal,
			    LogLevel::Err,
			    wstos(std::format(L"{} did not pay {} credits ({})", charName, cost, Hk::Err::ErrGetText(charged.error()))));
	}

	// Decomp port: the server moves the character. The price is taken after it, so a failure costs nothing.
	void DoRename(const Rename& o)
	{
		const auto acc = Hk::Client::GetAccountByCharName(o.charName);
		if (acc.has_error())
			throw std::runtime_error("no acc");
		CheckCash(o.charName, o.cost);

		if (const auto renamed = Hk::Player::Rename(o.charName, o.newCharName, false); renamed.has_error())
			throw std::runtime_error(wstos(Hk::Err::ErrGetText(renamed.error())));
		TakeCash(o.newCharName, o.cost);

		// Update any mail references this character had before
		MailManager::i()->UpdateCharacterName(wstos(o.charName), wstos(o.newCharName));

		// The rename worked. Log it and save the rename time.
		IniDelete(RenameIni(acc.value()), "General", wstos(o.charName));
		IniWrite(RenameIni(acc.value()), "General", wstos(o.newCharName), std::to_string(Hk::Time::GetUnixSeconds()));
		AddLog(LogType::Normal,
		    LogLevel::Info,
		    wstos(std::format(L"User rename {} to {} ({})", o.charName, o.newCharName, acc.value()->Name.c_str())));
	}

	void DoMove(const Move& o)
	{
		const auto acc = Hk::Client::GetAccountByCharName(o.destinationCharName);
		const auto oldAcc = Hk::Client::GetAccountByCharName(o.movingCharName);
		if (acc.has_error() || oldAcc.has_error())
			throw std::runtime_error("no acc");
		CheckCash(o.destinationCharName, o.cost);

		const std::string codeFile = GetUserFilePath(o.movingCharName, "-movechar.ini");
		if (const auto moved = Hk::Player::MoveToAccount(o.movingCharName, acc.value()); moved.has_error())
			throw std::runtime_error(wstos(Hk::Err::ErrGetText(moved.error())));
		TakeCash(o.destinationCharName, o.cost);

		// Delete the move code
		::DeleteFileA(codeFile.c_str());

		if (const std::string oldCharRenameLimit = IniGetS(RenameIni(oldAcc.value()), "General", wstos(o.movingCharName), "");
		    !oldCharRenameLimit.empty())
		{
			IniWrite(RenameIni(acc.value()), "General", wstos(o.movingCharName), oldCharRenameLimit);
			IniDelete(RenameIni(oldAcc.value()), "General", wstos(o.movingCharName));
		}

		// The move worked. Log it.
		AddLog(LogType::Normal,
		    LogLevel::Info,
		    wstos(std::format(L"Character {} moved from {} to {}", o.movingCharName, oldAcc.value()->Name.c_str(), acc.value()->Name.c_str())));
	}

	void RenameTimer()
	{
		const auto isOnline = [](const std::wstring& charName) { return Hk::Client::GetClientIdFromCharName(charName).has_value(); };

		// Check for pending renames and execute them. We do this on a timer so that
		// the player is definitely not online when we do the rename.
		// Bug fix: a player who was still in the game held up the requests of the others.
		for (auto pending = global->pendingRenames.begin(); pending != global->pendingRenames.end();)
		{
			if (isOnline(pending->charName))
			{
				++pending;
				continue;
			}

			const Rename o = *pending;
			pending = global->pendingRenames.erase(pending);
			try
			{
				DoRename(o);
			}
			catch (const std::exception& err)
			{
				AddLog(LogType::Normal, LogLevel::Err, std::format("User rename failed ({}) from {} to {}", err.what(), wstos(o.charName), wstos(o.newCharName)));
			}
		}

		for (auto pending = global->pendingMoves.begin(); pending != global->pendingMoves.end();)
		{
			if (isOnline(pending->destinationCharName) || isOnline(pending->movingCharName))
			{
				++pending;
				continue;
			}

			const Move o = *pending;
			pending = global->pendingMoves.erase(pending);
			try
			{
				DoMove(o);
			}
			catch (const std::exception& err)
			{
				AddLog(LogType::Normal,
				    LogLevel::Err,
				    std::format("Character {} move failed ({}) to the account of {}", wstos(o.movingCharName), err.what(), wstos(o.destinationCharName)));
			}
		}
	}

	// Decomp port: whether a rename or a move of the character waits for the player to leave.
	bool IsPending(const std::wstring& charName)
	{
		return std::ranges::any_of(global->pendingRenames, [&](const Rename& o) { return o.charName == charName; }) ||
		    std::ranges::any_of(global->pendingMoves, [&](const Move& o) { return o.destinationCharName == charName || o.movingCharName == charName; });
	}

	const std::vector<Timer> timers = {{RenameTimer, 5}};

	void UserCmd_Rename(ClientId& client, const std::wstring& param)
	{
		if (!global->config->enableRename)
		{
			PrintUserCmdText(client, L"Command disabled");
			return;
		}

		// Indicate an error if the command does not appear to be formatted
		// correctly and stop processing but tell FLHook that we processed the
		// command.
		if (param.empty())
		{
			PrintUserCmdText(client, L"ERR Invalid parameters");
			PrintUserCmdText(client, L"Usage: /rename <charname> [password]");
			return;
		}

		if (auto base = Hk::Player::GetCurrentBase(client); base.has_error())
		{
			PrintUserCmdText(client, L"ERR Not in base");
			return;
		}

		// If the new name contains spaces then flag this as an
		// error.
		std::wstring newCharName = Trim(GetParam(param, L' ', 0));
		if (newCharName.find(L" ") != -1)
		{
			PrintUserCmdText(client, L"ERR Space characters not allowed in name");
			return;
		}

		if (Hk::Client::GetAccountByCharName(newCharName).has_value())
		{
			PrintUserCmdText(client, L"ERR Name already exists");
			return;
		}

		if (newCharName.length() > 23)
		{
			PrintUserCmdText(client, L"ERR Name too long");
			return;
		}

		if (newCharName.length() < MinCharacterNameLength)
		{
			PrintUserCmdText(client, L"ERR Name too short");
			return;
		}

		if (global->config->asciiCharNameOnly && HasOtherLetters(newCharName))
		{
			PrintUserCmdText(client, L"ERR Only ASCII characters are allowed in a name");
			return;
		}

		if (global->config->enableTagProtection)
		{
			std::wstring password = Trim(GetParam(param, L' ', 1));

			for (const auto& i : global->tagList.tags)
			{
				if (newCharName.find(i.tag) == 0 && !i.renamePassword.empty())
				{
					if (!password.length())
					{
						PrintUserCmdText(client, L"ERR Name starts with an owned tag. Password is required.");
						return;
					}
					else if (password != i.masterPassword && password != i.renamePassword)
					{
						PrintUserCmdText(client, L"ERR Name starts with an owned tag. Password is wrong.");
						return;
					}
					// Password is valid for owned tag.
					break;
				}
			}
		}

		// Get the character name for this connection.
		std::wstring charname = (const wchar_t*)Players.GetActiveCharacterName(client);

		// Bug fix: a second command before the player had left the game was charged too.
		if (IsPending(charname))
		{
			PrintUserCmdText(client, L"ERR A request is already waiting for this character");
			return;
		}

		// Saving the characters forces an anti-cheat checks and fixes
		// up a multitude of other problems.
		const auto saved = Hk::Player::SaveChar(charname);
		if (!Hk::Client::IsValidClientID(client))
			return;
		if (saved.has_error())
		{
			PrintUserCmdText(client, L"ERR " + Hk::Err::ErrGetText(saved.error()));
			return;
		}

		// Read the current number of credits for the player
		// and check that the character has enough cash.
		const auto cash = Hk::Player::GetCash(charname);
		if (cash.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(cash.error()));
			return;
		}
		if (global->config->renameCost > 0 && cash.value() < global->config->renameCost)
		{
			PrintUserCmdText(client, L"ERR Insufficient credits");
			return;
		}

		// Read the last time a rename was done on this character
		const std::string renameFile = RenameIni(Hk::Client::GetAccountByClientID(client));

		// If a rename was done recently by this player then reject the request.
		// I know that time() returns time_t...shouldn't matter for a few years
		// yet.
		if (uint lastRenameTime = IniGetI(renameFile, "General", wstos(charname), 0);
		    (lastRenameTime + 300) < Hk::Time::GetUnixSeconds() && (lastRenameTime + global->config->renameTimeLimit) > Hk::Time::GetUnixSeconds())
		{
			PrintUserCmdText(client, L"ERR Rename time limit");
			return;
		}

		Rename o;
		o.charName = charname;
		o.newCharName = newCharName;
		o.cost = global->config->renameCost;

		if (const auto kicked = Hk::Player::KickReason(o.charName, L"Updating character, please wait 10 seconds before reconnecting"); kicked.has_error())
		{
			PrintUserCmdText(client, L"ERR " + Hk::Err::ErrGetText(kicked.error()));
			return;
		}
		global->pendingRenames.emplace_back(o);
	}

	/** Process a set the move char code command */
	void UserCmd_SetMoveCharCode(ClientId& client, const std::wstring& param)
	{
		if (!global->config->enableMoveChar)
		{
			PrintUserCmdText(client, L"Command disabled");
			return;
		}

		if (param.empty())
		{
			PrintUserCmdText(client, L"ERR Invalid parameters");
			PrintUserCmdText(client, L"Usage: /movecode <code>");
			return;
		}

		std::wstring charname = (const wchar_t*)Players.GetActiveCharacterName(client);
		std::string scFile = GetUserFilePath(charname, "-movechar.ini");
		if (scFile.empty())
		{
			PrintUserCmdText(client, L"ERR Character does not exist");
			return;
		}

		if (std::wstring code = Trim(GetParam(param, L' ', 0)); code == L"none")
		{
			IniWriteW(scFile, "Settings", "Code", L"");
			PrintUserCmdText(client, L"OK Movechar code cleared");
		}
		else
		{
			IniWriteW(scFile, "Settings", "Code", code);
			PrintUserCmdText(client, L"OK Movechar code set to " + code);
		}
		return;
	}

	static bool IsBanned(const std::wstring& charname)
	{
		const auto acc = Hk::Client::GetAccountByCharName(charname);
		if (acc.has_error())
			return true;
		std::wstring dir = Hk::Client::GetAccountDirName(acc.value());

		std::string banfile = CoreGlobals::c()->accPath + wstos(dir) + "\\banned";

		// Prevent ships from banned accounts from being moved.
		FILE* f;
		fopen_s(&f, banfile.c_str(), "r");
		if (f)
		{
			fclose(f);
			return true;
		}
		return false;
	}

	/**
	 Move a character from a remote account into this one.
	*/
	void UserCmd_MoveChar(ClientId& client, const std::wstring& param)
	{
		if (!global->config->enableMoveChar)
		{
			PrintUserCmdText(client, L"Command disabled");
			return;
		}

		// Indicate an error if the command does not appear to be formatted
		// correctly and stop processing but tell FLHook that we processed the
		// command.
		if (param.empty())
		{
			PrintUserCmdText(client, L"ERR Invalid parameters");
			PrintUserCmdText(client, L"Usage: /movechar <charname> <code>");
			return;
		}

		if (auto base = Hk::Player::GetCurrentBase(client); base.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(base.error()));
			return;
		}

		// Get the target account directory.
		std::wstring movingCharName = Trim(GetParam(param, L' ', 0));
		std::string scFile = GetUserFilePath(movingCharName, "-movechar.ini");
		if (scFile.empty())
		{
			PrintUserCmdText(client, L"ERR Character does not exist");
			return;
		}

		// Decomp port: the name in the letters of the character; the player can type others.
		if (const auto movingAcc = Hk::Client::GetAccountByCharName(movingCharName); movingAcc.has_value())
		{
			for (const auto& name : movingAcc.value()->Characters)
			{
				if (name == movingCharName.c_str())
					movingCharName = name.c_str();
			}
		}

		// Check the move char code.
		std::wstring code = Trim(GetParam(param, L' ', 1));
		// Bug fix: without a code any character without a code could be taken.
		if (std::wstring targetCode = IniGetWS(scFile, "Settings", "Code", L""); targetCode.empty() || targetCode != code)
		{
			PrintUserCmdText(client, L"ERR Move character access denied");
			return;
		}

		// Prevent ships from banned accounts from being moved.
		if (IsBanned(movingCharName))
		{
			PrintUserCmdText(client, L"ERR not permitted");
			return;
		}

		std::wstring charname = (const wchar_t*)Players.GetActiveCharacterName(client);

		if (IsPending(charname) || IsPending(movingCharName))
		{
			PrintUserCmdText(client, L"ERR A request is already waiting for this character");
			return;
		}

		// Saving the characters forces an anti-cheat checks and fixes
		// up a multitude of other problems.
		const auto saved = Hk::Player::SaveChar(charname);
		if (!Hk::Client::IsValidClientID(client))
			return;
		if (saved.has_error())
		{
			PrintUserCmdText(client, L"ERR " + Hk::Err::ErrGetText(saved.error()));
			return;
		}
		if (Hk::Client::GetClientIdFromCharName(movingCharName).has_value())
		{
			if (const auto movingSaved = Hk::Player::SaveChar(movingCharName); movingSaved.has_error())
			{
				PrintUserCmdText(client, L"ERR " + Hk::Err::ErrGetText(movingSaved.error()));
				return;
			}
		}

		// Read the current number of credits for the player
		// and check that the character has enough cash.
		const auto cash = Hk::Player::GetCash(charname);
		if (cash.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(cash.error()));
			return;
		}

		if (global->config->moveCost > 0 && cash.value() < global->config->moveCost)
		{
			PrintUserCmdText(client, L"ERR Insufficient credits");
			return;
		}

		// Check there is room in this account.
		CAccount const* acc = Players.FindAccountFromClientID(client);
		if (!acc)
			return;

		if (std::ranges::any_of(acc->Characters, [&](const auto& name) { return name == movingCharName.c_str(); }))
		{
			PrintUserCmdText(client, L"ERR Character is already in this account");
			return;
		}

		if (acc->Characters.size() >= Hk::Player::GetMaxCharacters())
		{
			PrintUserCmdText(client, L"ERR Too many characters in account");
			return;
		}

		// Schedule the move
		Move o;
		o.destinationCharName = charname;
		o.movingCharName = movingCharName;
		o.cost = global->config->moveCost;

		// Kick
		if (const auto kicked = Hk::Player::KickReason(o.destinationCharName, L"Moving character, please wait 10 seconds before reconnecting");
		    kicked.has_error())
		{
			PrintUserCmdText(client, L"ERR " + Hk::Err::ErrGetText(kicked.error()));
			return;
		}
		Hk::Player::KickReason(o.movingCharName, L"Moving character, please wait 10 seconds before reconnecting");
		global->pendingMoves.emplace_back(o);
	}

	/// Set the move char code for all characters in the account
	void AdminCmd_SetAccMoveCode(CCmds* cmds, const std::wstring& charname, const std::wstring& code)
	{
		// Don't indicate an error if moving is disabled.
		if (!global->config->enableMoveChar)
			return;

		if (cmds->rights != RIGHT_SUPERADMIN)
		{
			cmds->Print("ERR No permission");
			return;
		}

		const auto acc = Hk::Client::GetAccountByCharName(charname);

		if (acc.has_error())
		{
			cmds->Print("ERR Charname not found");
			return;
		}

		if (code.length() == 0)
		{
			cmds->Print("ERR Code too small, set to none to clear.");
			return;
		}

		// Bug fix: the search in the folder of all accounts found no character file.
		for (const auto& character : acc.value()->Characters)
		{
			const std::wstring name = character.c_str();
			const std::string moveCodeFile = GetUserFilePath(name, "-movechar.ini");
			if (moveCodeFile.empty())
				continue;

			if (code == L"none")
			{
				IniWriteW(moveCodeFile, "Settings", "Code", L"");
				cmds->Print(std::format("OK Movechar code cleared on {} \n", wstos(name)));
			}
			else
			{
				IniWriteW(moveCodeFile, "Settings", "Code", code);
				cmds->Print(std::format("OK Movechar code set to {} on {} \n", wstos(code), wstos(name)));
			}
		}

		cmds->Print("OK");
	}

	/// Set the move char code for all characters in the account
	void AdminCmd_ShowTags(CCmds* cmds)
	{
		if (cmds->rights != RIGHT_SUPERADMIN)
		{
			cmds->Print("ERR No permission");
			return;
		}

		const auto curr_time = Hk::Time::GetUnixSeconds();
		for (const auto& tag : global->tagList.tags)
		{
			auto last_access = static_cast<int>(tag.lastAccess);
			int days = (curr_time - last_access) / (24 * 3600);
			cmds->Print(wstos(std::format(L"tag={} master_password={} rename_password={} last_access={} days description={}\n",
			    tag.tag,
			    tag.masterPassword,
			    tag.renamePassword,
			    days,
			    tag.description)));
		}
		cmds->Print("OK");
	}

	void AdminCmd_AddTag(CCmds* cmds, const std::wstring& tag, const std::wstring& password, [[maybe_unused]] const std::wstring& description)
	{
		if (cmds->rights != RIGHT_SUPERADMIN)
		{
			cmds->Print("ERR No permission");
			return;
		}

		if (tag.size() < 3)
		{
			cmds->Print("ERR Tag too short");
			return;
		}

		if (password.empty())
		{
			cmds->Print("ERR Password not set");
			return;
		}

		if (description.empty())
		{
			cmds->Print("ERR Description not set");
			return;
		}

		// If this tag is in use then reject the request.
		// Bug fix: the test was the wrong way round.
		if (global->tagList.FindTagPartial(tag) != global->tagList.tags.end())
		{
			cmds->Print("ERR Tag already exists or conflicts with another tag\n");
			return;
		}

		TagData data;
		data.tag = tag;
		data.masterPassword = password;
		data.renamePassword = L"";
		data.lastAccess = Hk::Time::GetUnixSeconds();
		data.description = description;
		cmds->Print(wstos(std::format(L"Created faction tag {} with master password {}", tag, password)));
		global->tagList.tags.emplace_back(data);
		SaveSettings();
	}

	void AdminCmd_DropTag(CCmds* cmds, const std::wstring& tag)
	{
		if (cmds->rights != RIGHT_SUPERADMIN)
		{
			cmds->Print("ERR No permission");
			return;
		}

		if (global->tagList.FindTag(tag) != global->tagList.tags.end())
		{
			auto [first, last] = std::ranges::remove_if(global->tagList.tags, [&tag](const TagData& tg) { return tg.tag == tag; });

			global->tagList.tags.erase(first, last);
			SaveSettings();
			cmds->Print("OK Tag dropped");
			return;
		}

		cmds->Print("ERR tag is invalid");
		return;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	// Client command processing
	const std::vector commands = {{
	    CreateUserCommand(L"/maketag", L"<tag> <master password> <description>", UserCmd_MakeTag,
	        L"Creates a faction tag and prevents others from creating said tag without a password."),
	    CreateUserCommand(L"/droptag", L"<tag> <master password>", UserCmd_DropTag, L"Deletes a faction tag"),
	    CreateUserCommand(L"/tagpass", L"<tag> <master password> <rename password>", UserCmd_SetTagPass,
	        L"Set the passwords. Master is to manage the tag. Rename is the password to give to people who you wish to use the tag with the /rename command."),
	    CreateUserCommand(L"/rename", L"<charname> [password]", UserCmd_Rename, L"Renames the current character"),
	    CreateUserCommand(L"/movechar", L"<charname> <code>", UserCmd_MoveChar, L"Move a character from a remote account into this one"),
	    CreateUserCommand(
	        L"/movecode", L"<code>", UserCmd_SetMoveCharCode, L"Set the password for this account if you wish to move it's characters to another account"),
	}};

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	/** Admin help command callback */
	void CmdHelp(CCmds* cmds)
	{
		if (cmds->rights != RIGHT_SUPERADMIN)
			return;

		cmds->Print("setaccmovecode <player> <code> - Sets the code for /movechar for the characters of an account.");
		cmds->Print("showtags - Lists the name tags with their passwords.");
		cmds->Print("addtag <tag> <password> <description> - Protects a name tag.");
		cmds->Print("droptag <tag> - Removes the protection of a name tag.");
	}

	bool ExecuteCommandString(CCmds* cmds, const std::wstring& cmd)
	{
		if (cmd == L"setaccmovecode")
		{
			global->returnCode = ReturnCode::SkipAll;
			AdminCmd_SetAccMoveCode(cmds, cmds->ArgCharname(1), cmds->ArgStr(2));
			return true;
		}
		if (cmd == L"showtags")
		{
			global->returnCode = ReturnCode::SkipAll;
			AdminCmd_ShowTags(cmds);
			return true;
		}
		if (cmd == L"addtag")
		{
			global->returnCode = ReturnCode::SkipAll;
			AdminCmd_AddTag(cmds, cmds->ArgStr(1), cmds->ArgStr(2), cmds->ArgStrToEnd(3));
			return true;
		}
		if (cmd == L"droptag")
		{
			global->returnCode = ReturnCode::SkipAll;
			AdminCmd_DropTag(cmds, cmds->ArgStr(1));
			return true;
		}
		return false;
	}

	std::vector<TagData>::iterator TagList::FindTag(const std::wstring& tag)
	{
		return std::ranges::find_if(tags, [&tag](const TagData& data) { return data.tag == tag; });
	}

	std::vector<TagData>::iterator TagList::FindTagPartial(const std::wstring& tag)
	{
		return std::ranges::find_if(tags, [&tag](const TagData& data) { return data.tag.starts_with(tag) || tag.starts_with(data.tag); });
	}

	std::vector<TagData>::iterator TagList::FindTagOfName(const std::wstring& charName)
	{
		return std::ranges::find_if(tags, [&charName](const TagData& data) { return charName.starts_with(data.tag); });
	}
} // namespace Plugins::Rename

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

using namespace Plugins::Rename;
REFL_AUTO(type(TagData), field(tag), field(masterPassword), field(renamePassword), field(lastAccess), field(description));
REFL_AUTO(type(TagList), field(tags));
REFL_AUTO(type(Config), field(enableRename), field(enableMoveChar), field(moveCost), field(renameCost), field(renameTimeLimit), field(enableTagProtection),
    field(asciiCharNameOnly), field(makeTagCost));

DefaultDllMainSettings(LoadSettings);

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("Rename");
	pi->shortName("rename");
	pi->mayUnload(true);
	pi->commands(&commands);
	pi->timers(&timers);
	pi->returnCode(&global->returnCode);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
	pi->emplaceHook(HookedCall::IServerImpl__CharacterSelect, &CharacterSelect_AFTER, HookStep::After);
	pi->emplaceHook(HookedCall::IServerImpl__CreateNewCharacter, &CreateNewCharacter);
	pi->emplaceHook(HookedCall::IServerImpl__DestroyCharacter, &DeleteCharacter);
	pi->emplaceHook(HookedCall::FLHook__LoadSettings, &LoadSettings, HookStep::After);
	pi->emplaceHook(HookedCall::FLHook__AdminCommand__Help, &CmdHelp, HookStep::After);
	pi->emplaceHook(HookedCall::FLHook__AdminCommand__Process, &ExecuteCommandString);
}
