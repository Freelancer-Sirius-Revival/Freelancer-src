#pragma once

// The text of a character file, read and written through the server.

#include "Global.hpp"

namespace CharacterText
{
	// The decoded text of the player's file, with "\n" line ends.
	cpp::result<std::string, Error> Read(const std::variant<uint, std::wstring>& player);
	cpp::result<void, Error> Write(const std::variant<uint, std::wstring>& player, const std::string& text);

	// The keys and values of all sections with this name, in the order of the file. A value goes to
	// the end of its line.
	std::vector<std::pair<std::string, std::string>> GetSection(const std::string& text, std::string_view section);

	// The first value of the key, or an empty string. Section and key ignore the case.
	std::string GetValue(const std::string& text, std::string_view section, std::string_view key);

	// Replaces the first line of the key, or adds it at the start of the section.
	void SetValue(std::string& text, std::string_view section, std::string_view key, const std::string& value);

	// Without control characters.
	std::string OneLine(std::string value);
} // namespace CharacterText
