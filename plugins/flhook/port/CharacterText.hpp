#pragma once

// The text of a character file, read and written through the server.

#include <FLHook.hpp>

namespace CharacterText
{
	// The decoded text of the player's file, with "\n" line ends.
	DLL cpp::result<std::string, Error> Read(const std::variant<GameClientID, std::wstring>& player);
	DLL cpp::result<void, Error> Write(const std::variant<GameClientID, std::wstring>& player, const std::string& text);

	// The text of a character file at any path, encoded or not. Empty when it cannot be read.
	DLL std::string ReadFile(const std::filesystem::path& path);

	// The keys and values of all sections with this name, in the order of the file. A value goes to
	// the end of its line.
	DLL std::vector<std::pair<std::string, std::string>> GetSection(const std::string& text, std::string_view section);

	// The first value of the key, or an empty string. Section and key ignore the case.
	DLL std::string GetValue(const std::string& text, std::string_view section, std::string_view key);

	// Replaces the first line of the key, or adds it at the start of the section.
	DLL void SetValue(std::string& text, std::string_view section, std::string_view key, const std::string& value);

	// Without control characters.
	DLL std::string OneLine(std::string value);
} // namespace CharacterText
