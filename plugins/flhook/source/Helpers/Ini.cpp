#include "Global.hpp"
#include "CharacterText.hpp"
#include "DecompApi.hpp"

namespace Hk::Ini
{
	struct FLHOOK_PLAYER_DATA
	{
		std::string charfilename;
		std::map<std::wstring, std::wstring> lines;
	};

	std::map<GameClientID, FLHOOK_PLAYER_DATA> clients;

	std::string GetCharfilename(const std::wstring& charname)
	{
		char filename[MAX_PATH] = "";
		DecompApi::Server().GetCharacterFileName(charname.c_str(), filename, sizeof(filename));
		return filename;
	}

	// Decomp port: the settings of the character the client plays. They are read from the file at
	// the first use and again when the client plays another character. Null without a character.
	static FLHOOK_PLAYER_DATA* GetClientData(ClientId client)
	{
		if (!Hk::Client::IsValidClientID(client))
			return nullptr;

		const std::string filename = Players[client].SelectedCharacter.Buffer;
		if (filename.empty())
			return nullptr;

		if (const auto found = clients.find(client); found != clients.end() && found->second.charfilename == filename)
			return &found->second;

		clients.erase(client);
		const auto text = CharacterText::Read(client);
		if (text.has_error())
		{
			AddLog(LogType::Normal, LogLevel::Err, std::format("The settings in {} cannot be read", filename));
			return nullptr;
		}

		FLHOOK_PLAYER_DATA& data = clients[client];
		data.charfilename = filename;
		for (const auto& [key, value] : CharacterText::GetSection(text.value(), "flhook"))
			data.lines[stows(key)] = stows(value);
		return &data;
	}

	// Decomp port: adds the flhook section while the server saves a character.
	void CharacterSave(const DecompServerCharacterSaveArgs& args)
	{
		const FLHOOK_PLAYER_DATA* data = GetClientData((GameClientID)args.ClientID);
		if (!data)
			return;

		args.WriteLine(args.File, "");
		args.WriteLine(args.File, "[flhook]");
		for (const auto& [key, value] : data->lines)
		{
			// Bug fix: a line break in a value added lines to the character file.
			std::string name = CharacterText::OneLine(wstos(key));
			name.erase(0, name.find_first_not_of(' '));
			if (name.empty() || name.find('=') != std::string::npos || name[0] == '[' || name[0] == ';')
				continue;

			const std::string line = std::format("{} = {}", name, CharacterText::OneLine(wstos(value)));
			if (!args.WriteLine(args.File, line.substr(0, DECOMP_SAVE_LINE_CHARS).c_str()))
				AddLog(LogType::Normal, LogLevel::Err, std::format("The setting {} was not saved", name));
		}
	}

	void CharacterClearClientInfo(ClientId client) { clients.erase(client); }

	void CharacterSelect([[maybe_unused]] CHARACTER_ID const charId, ClientId client)
	{
		clients.erase(client);
		GetClientData(client);
	}

	void CharacterInit() { clients.clear(); }

	void CharacterShutdown() { clients.clear(); }

	cpp::result<std::wstring, Error> GetFromPlayerFile(const std::variant<GameClientID, std::wstring>& player, const std::wstring& wscKey)
	{
		const auto text = CharacterText::Read(player);
		if (text.has_error())
			return cpp::fail(text.error());

		return stows(CharacterText::GetValue(text.value(), "Player", wstos(wscKey)));
	}

	cpp::result<void, Error> WriteToPlayerFile(const std::variant<GameClientID, std::wstring>& player, const std::wstring& wscKey, const std::wstring& wscValue)
	{
		auto text = CharacterText::Read(player);
		if (text.has_error())
			return cpp::fail(text.error());

		CharacterText::SetValue(text.value(), "Player", wstos(wscKey), wstos(wscValue));
		return CharacterText::Write(player, text.value());
	}

	std::wstring GetCharacterIniString(ClientId client, const std::wstring& name)
	{
		const FLHOOK_PLAYER_DATA* data = GetClientData(client);
		if (!data)
			return L"";

		const auto line = data->lines.find(name);
		return line != data->lines.end() ? line->second : L"";
	}

	void SetCharacterIni(ClientId client, const std::wstring& name, std::wstring value) 
	{ 
		if (FLHOOK_PLAYER_DATA* data = GetClientData(client))
			data->lines[name] = std::move(value);
	}

	bool GetCharacterIniBool(ClientId client, const std::wstring& name)
	{
		const auto val = GetCharacterIniString(client, name);
		return val == L"true" || val == L"1";
	}

	int GetCharacterIniInt(ClientId client, const std::wstring& name)
	{
		const auto val = GetCharacterIniString(client, name);
		return wcstol(val.c_str(), nullptr, 10);
	}

	uint GetCharacterIniUint(ClientId client, const std::wstring& name)
	{
		const auto val = GetCharacterIniString(client, name);
		return wcstoul(val.c_str(), nullptr, 10);
	}

	float GetCharacterIniFloat(ClientId client, const std::wstring& name)
	{
		const auto val = GetCharacterIniString(client, name);
		return wcstof(val.c_str(), nullptr);
	}

	double GetCharacterIniDouble(ClientId client, const std::wstring& name)
	{
		const auto val = GetCharacterIniString(client, name);
		return wcstod(val.c_str(), nullptr);
	}

	int64 GetCharacterIniInt64(ClientId client, const std::wstring& name)
	{
		const auto val = GetCharacterIniString(client, name);
		return wcstoll(val.c_str(), nullptr, 10);
	}
} // namespace Hk::Ini