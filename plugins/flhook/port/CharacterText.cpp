#include "Global.hpp"
#include "CharacterText.hpp"
#include "DecompApi.hpp"

namespace
{
	std::string_view Trimmed(std::string_view text)
	{
		const size_t start = text.find_first_not_of(" \t\r");
		if (start == std::string_view::npos)
		{
			return {};
		}
		return text.substr(start, text.find_last_not_of(" \t\r") - start + 1);
	}

	bool SameText(std::string_view lhs, std::string_view rhs)
	{
		return lhs.size() == rhs.size() && _strnicmp(lhs.data(), rhs.data(), lhs.size()) == 0;
	}

	struct Line
	{
		size_t start;
		// Without the line end.
		size_t length;
		// The line is the header of the section.
		bool header;
		std::string_view key;
		std::string_view value;
	};

	// Calls handler for the header and for each "key = value" line of the section, until it returns
	// false.
	template<typename Handler>
	void ForEachLine(const std::string& text, std::string_view section, Handler handler)
	{
		bool inSection = false;
		for (size_t start = 0; start < text.size();)
		{
			const size_t end = std::min(text.find('\n', start), text.size());
			const std::string_view line = Trimmed(std::string_view(text).substr(start, end - start));
			Line found = {start, end - start, false, {}, {}};
			if (!line.empty() && line.front() == '[')
			{
				inSection = SameText(Trimmed(line.substr(1, line.find(']') - 1)), section);
				found.header = true;
				if (inSection && !handler(found))
				{
					return;
				}
			}
			else if (const size_t equals = line.find('='); inSection && equals != std::string_view::npos && line.front() != ';')
			{
				found.key = Trimmed(line.substr(0, equals));
				found.value = Trimmed(line.substr(equals + 1));
				if (!handler(found))
				{
					return;
				}
			}
			start = end + 1;
		}
	}
} // namespace

namespace CharacterText
{
	cpp::result<std::string, Error> Read(const std::variant<GameClientID, std::wstring>& player)
	{
		const auto file = Hk::Client::GetCharFileName(player);
		if (file.has_error())
		{
			return cpp::fail(file.error());
		}

		const std::string name = wstos(file.value());
		const uint size = DecompApi::Server().ReadCharacterFile(name.c_str(), nullptr, 0);
		std::string text(size, '\0');
		if (size == 0 || DecompApi::Server().ReadCharacterFile(name.c_str(), text.data(), size) != size)
		{
			return cpp::fail(Error::CouldNotDecodeCharFile);
		}
		text.pop_back();
		return text;
	}

	cpp::result<void, Error> Write(const std::variant<GameClientID, std::wstring>& player, const std::string& text)
	{
		const auto file = Hk::Client::GetCharFileName(player);
		if (file.has_error())
		{
			return cpp::fail(file.error());
		}

		if (!DecompApi::Server().WriteCharacterFile(wstos(file.value()).c_str(), text.c_str()))
		{
			return cpp::fail(Error::CouldNotEncodeCharFile);
		}
		return {};
	}

	std::string ReadFile(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		std::string text {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};

		constexpr std::string_view encodedMark = "FLS1";
		if (text.starts_with(encodedMark))
		{
			constexpr std::string_view key = "Gene";
			text.erase(0, encodedMark.size());
			for (size_t i = 0; i < text.size(); ++i)
			{
				text[i] ^= static_cast<char>((key[i % key.size()] + i) | 0x80);
			}
		}
		std::erase(text, '\r');
		return text;
	}

	std::vector<std::pair<std::string, std::string>> GetSection(const std::string& text, std::string_view section)
	{
		std::vector<std::pair<std::string, std::string>> values;
		ForEachLine(text, section, [&values](const Line& line) {
			if (!line.header)
			{
				values.emplace_back(line.key, line.value);
			}
			return true;
		});
		return values;
	}

	std::string GetValue(const std::string& text, std::string_view section, std::string_view key)
	{
		std::string value;
		ForEachLine(text, section, [&](const Line& line) {
			if (line.header || !SameText(line.key, key))
			{
				return true;
			}
			value = line.value;
			return false;
		});
		return value;
	}

	void SetValue(std::string& text, std::string_view section, std::string_view key, const std::string& value)
	{
		const std::string newLine = std::format("{} = {}", key, OneLine(value));
		size_t afterHeader = std::string::npos;
		size_t start = std::string::npos;
		size_t length = 0;
		ForEachLine(text, section, [&](const Line& line) {
			if (line.header)
			{
				if (afterHeader == std::string::npos)
				{
					afterHeader = line.start + line.length;
				}
				return true;
			}
			if (!SameText(line.key, key))
			{
				return true;
			}
			start = line.start;
			length = line.length;
			return false;
		});

		if (start != std::string::npos)
		{
			text.replace(start, length, newLine);
		}
		else if (afterHeader != std::string::npos)
		{
			text.insert(afterHeader, "\n" + newLine);
		}
		else
		{
			text += std::format("\n[{}]\n{}\n", section, newLine);
		}
	}

	std::string OneLine(std::string value)
	{
		std::erase_if(value, [](char ch) { return iscntrl((unsigned char)ch) != 0; });
		return value;
	}
} // namespace CharacterText
