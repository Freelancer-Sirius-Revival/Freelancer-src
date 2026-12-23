#include "DecompApi.hpp"

#include "Common/RenderDisplayList.h"

#include <Windows.h>

#include <cstring>
#include <fstream>
#include <vector>

namespace DecompApi
{
	const DecompPluginHost* g_Host = nullptr;

	namespace
	{
		// Depth of SubmitChatPastFlhook calls; nested chat calls are allowed.
		int s_PastFlhookDepth = 0;

		// The case-insensitive comparison of two ASCII names.
		bool SameName(const char* lhs, const char* rhs)
		{
			return _stricmp(lhs, rhs) == 0;
		}
	} // namespace

	const DecompServerApi& Server()
	{
		return *g_Host->Server;
	}

	bool GetConnection(unsigned int client, DecompConnectionInfo& info)
	{
		info = {sizeof(info)};
		return Server().GetConnection(client, &info) != 0;
	}

	bool SetSetting(const char* section, const char* key, const std::string& value)
	{
		return g_Host->SetSetting(section, key, value.c_str()) != 0;
	}

	void Log(const std::string& text)
	{
		if (g_Host != nullptr)
		{
			g_Host->Log(g_Host->Plugin, DECOMP_LOG_NOTICE, text.c_str());
		}
	}

	unsigned int RdlFromXml(const std::wstring& xml, void* out, unsigned int capacity)
	{
		unsigned int size = 0;
		if (g_Host == nullptr || !g_Host->RdlFromXml(xml.c_str(), out, capacity, &size))
		{
			return 0;
		}
		return size;
	}

	std::wstring RdlToText(const void* rdl, unsigned int size)
	{
		// A text record holds at most its byte count in characters.
		std::wstring text(size + 1, L'\0');
		CBinaryRDLReader reader;
		unsigned int unused = 0;
		reader.ExtractTextFromBuffer(text.data(), (unsigned int)text.size(), unused, static_cast<const char*>(rdl), size);
		text.resize(wcslen(text.c_str()));
		return text;
	}

	void SubmitChat(unsigned int sender, unsigned int target, const void* rdl, unsigned int size, int systemID)
	{
		Server().SubmitChat(sender, target, rdl, size, systemID);
	}

	void SubmitChatPastFlhook(unsigned int sender, unsigned int target, const void* rdl, unsigned int size, int systemID)
	{
		++s_PastFlhookDepth;
		Server().SubmitChat(sender, target, rdl, size, systemID);
		--s_PastFlhookDepth;
	}

	bool IsSubmittingPastFlhook()
	{
		return s_PastFlhookDepth > 0;
	}

	bool IsServerChatCommand(const wchar_t* text)
	{
		return Server().Size > offsetof(DecompServerApi, IsChatCommand) && Server().IsChatCommand(text) != 0;
	}

	bool ImportsFlhookDll(const std::wstring& path)
	{
		// Read the import directory from the file, without loading it.
		std::ifstream file(path, std::ios::binary);
		if (!file)
		{
			return false;
		}
		std::vector<char> image((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		if (image.size() < sizeof(IMAGE_DOS_HEADER))
		{
			return false;
		}
		const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.data());
		if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || (size_t)dos->e_lfanew + sizeof(IMAGE_NT_HEADERS32) > image.size())
		{
			return false;
		}
		const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image.data() + dos->e_lfanew);
		if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
		{
			return false;
		}
		const IMAGE_DATA_DIRECTORY& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
		if (directory.VirtualAddress == 0)
		{
			return false;
		}

		// Maps an address of the loaded image to an offset in the file.
		const auto* sections = IMAGE_FIRST_SECTION(nt);
		const unsigned int sectionCount = nt->FileHeader.NumberOfSections;
		auto toOffset = [&](DWORD address) -> size_t {
			for (unsigned int index = 0; index < sectionCount; ++index)
			{
				const IMAGE_SECTION_HEADER& section = sections[index];
				if (address >= section.VirtualAddress && address < section.VirtualAddress + section.SizeOfRawData)
				{
					return (size_t)(address - section.VirtualAddress + section.PointerToRawData);
				}
			}
			return (size_t)-1;
		};

		size_t offset = toOffset(directory.VirtualAddress);
		while (offset != (size_t)-1 && offset + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= image.size())
		{
			const auto* descriptor = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(image.data() + offset);
			if (descriptor->Name == 0)
			{
				break;
			}
			const size_t nameOffset = toOffset(descriptor->Name);
			if (nameOffset != (size_t)-1 && nameOffset < image.size())
			{
				const char* name = image.data() + nameOffset;
				const size_t room = image.size() - nameOffset;
				if (strnlen(name, room) < room && SameName(name, "FLHook.dll"))
				{
					return true;
				}
			}
			offset += sizeof(IMAGE_IMPORT_DESCRIPTOR);
		}
		return false;
	}
} // namespace DecompApi
